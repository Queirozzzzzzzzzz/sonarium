#include "audio/Engine.h"

#include <algorithm>
#include <bitset>

namespace sonarium {

constexpr int liveTagBase = 1 << 24; // live notes are tagged by key, sequenced ones count from 1

Engine::Engine(PlanBuilder::SampleSource source, PluginProvider* provider)
    : sampleSource(std::move(source)), plugins(provider) {
    project = createEmptyProject();
    settings.pattern = project.patterns.front().id;
}

Engine::~Engine() {
    delete pendingPlan.exchange(nullptr);
    delete plan;
    collectGarbage();
}

// ---- Message thread -------------------------------------------------------------------------

void Engine::prepare(double newRate) {
    rate = newRate;
    delete pendingPlan.exchange(nullptr);
    delete plan;
    plan = nullptr;
    collectGarbage();
    builder.prepare(rate);
    for (auto& n : activeNotes) n.used = false;
    for (auto& v : clipVoices) v.used = false;
    previewPosition = -1.0;
    clickSample = -1;
    countLeft = 0;
    refresh();
}

void Engine::setProject(const Project& newProject) {
    project = newProject;
    refresh();
}

void Engine::setPlayback(const PlaybackSettings& newSettings) {
    settings = newSettings;
    refresh();
}

void Engine::refresh() { publish(builder.build(project, settings, sampleSource, plugins)); }

void Engine::publish(std::unique_ptr<RenderPlan> next) {
    collectGarbage();
    delete pendingPlan.exchange(next.release()); // a plan the audio thread never picked up
}

void Engine::collectGarbage() {
    RenderPlan* retired = nullptr;
    while (retiredPlans.pop(retired))
        delete retired;
}

// ---- Audio thread ---------------------------------------------------------------------------

void Engine::adoptPlan() noexcept {
    if (auto* next = pendingPlan.exchange(nullptr)) {
        if (plan != nullptr)
            retiredPlans.push(plan); // emptied before every publish, so there is always room
        plan = next;
    }
}

void Engine::updateTransport() noexcept {
    if (panicRequested.exchange(false)) {
        for (auto& c : plan->channels)
            if (c.state->instrument != nullptr)
                c.state->instrument->stopNotes(true);
        for (auto& t : plan->tracks)
            for (auto& e : t.effects)
                if (e.state->effect != nullptr)
                    e.state->effect->reset();
        previewPosition = -1.0;
    }
    if (const int target = seekRequested.exchange(-1); target >= 0) {
        releaseActiveNotes();
        for (auto& v : clipVoices) v.used = false;
        timeline.locate(target);
    }
    if (const bool shouldPlay = playRequested; ! shouldPlay && countLeft > 0) {
        countLeft = 0;
    } else if (const int beats = shouldPlay && ! playing && countLeft == 0 ? countIn.exchange(0) : 0; beats > 0) {
        countToClick = countedBeats = 0;
        countLeft = beats * samplesPerBeat();
    } else if (shouldPlay != playing && countLeft == 0) {
        playing = shouldPlay;
        if (! playing) {
            releaseActiveNotes();
            for (auto& c : plan->channels)
                if (c.state->instrument != nullptr)
                    c.state->instrument->stopNotes(false);
            for (auto& v : clipVoices) v.used = false;
        }
    }
}

int Engine::samplesPerBeat() const noexcept { return std::max(1, (int) (rate * 60.0 / plan->base[RenderPlan::tempoSlot])); }

void Engine::process(float* const* outputs, int numChannels, int numSamples) noexcept {
    const juce::ScopedNoDenormals noDenormals;
    adoptPlan();
    if (plan == nullptr) {
        for (int c = 0; c < numChannels; ++c)
            juce::FloatVectorOperations::clear(outputs[c], numSamples);
        return;
    }
    numEvents = 0;
    updateTransport();

    for (int done = 0; done < numSamples;) {
        int count = std::min(maxBlockSize, numSamples - done);
        const bool counting = countLeft > 0;
        if (counting) {
            if (countToClick == 0) {
                clickSample = 0;
                clickOffset = plan->latency;
                clickAccent = countedBeats++ % plan->beatsPerBar == 0;
                countToClick = samplesPerBeat();
            }
            count = std::min({ count, countToClick, countLeft });
        }
        if (playing && looping) {
            const int start = plan->loopStart, end = plan->loopEnd;
            if (plan->songMode && timeline.nextTick() > end) {
                // Started behind the loop region: play on freely.
            } else {
                if (timeline.nextTick() > end) // the pattern became shorter
                    timeline.locate(start + (timeline.nextTick() - start) % std::max(1, end - start));
                auto untilEnd = timeline.samplesUntil(end);
                if (untilEnd <= 0) {
                    timeline.wrap(start, end);
                    for (auto& v : clipVoices) v.used = false;
                    untilEnd = std::max((juce::int64) 1, timeline.samplesUntil(end));
                }
                count = (int) std::min((juce::int64) count, untilEnd);
            }
        }
        processChunk(count);
        for (int c = 0; c < numChannels; ++c)
            if (c < 2)
                juce::FloatVectorOperations::copy(outputs[c] + done, mixed.getReadPointer(numChannels == 1 ? 0 : c), count);
            else
                juce::FloatVectorOperations::clear(outputs[c] + done, count);
        if (numChannels == 1) {
            juce::FloatVectorOperations::add(outputs[0] + done, mixed.getReadPointer(1), count);
            juce::FloatVectorOperations::multiply(outputs[0] + done, 0.5f, count);
        }
        if (counting) {
            countToClick -= count;
            countLeft -= count;
            playing = countLeft == 0;
        }
        numEvents = 0;
        done += count;
    }
    if (seekRequested.load() < 0)
        reportedPosition = timeline.position();
}

void Engine::processChunk(int numSamples) noexcept {
    std::copy(plan->base.begin(), plan->base.end(), plan->live.begin());
    const double tick = timeline.position();
    if (playing && plan->songMode)
        applyAutomation(tick);
    const double bpm = plan->live[RenderPlan::tempoSlot];
    reportedTempo = bpm;
    timeline.setSamplesPerTick(rate * 60.0 / (bpm * ticksPerBeat));

    gatherLiveNotes(numSamples);
    advanceActiveNotes(numSamples);
    if (playing) {
        // Offsets are measured before the timeline moves on.
        auto ahead = timeline;
        const bool loops = looping && ! (plan->songMode && timeline.nextTick() > plan->loopEnd);
        gatherSequence(ahead.advance(numSamples, loops ? plan->loopEnd : endTick.load()), numSamples);
        timeline = ahead;
    }
    std::sort(events.begin(), events.begin() + numEvents, [](const ChannelEvent& a, const ChannelEvent& b) {
        return std::tie(a.channel, a.event.offset, a.order, a.event.tag) < std::tie(b.channel, b.event.offset, b.order, b.event.tag);
    });

    for (auto& t : plan->tracks)
        t.state->buffer.clear();
    if (playing && plan->songMode)
        renderAudioClips(tick, numSamples);
    for (auto& t : plan->tracks)
        if (t.clipDelay != nullptr)
            t.clipDelay->process(t.state->buffer, numSamples);
    renderChannels(numSamples);
    renderMixer(numSamples);
    renderPreview(numSamples);
    renderClick(numSamples);
}

void Engine::applyAutomation(double tick) noexcept {
    for (const auto& lane : plan->automation) {
        const RenderPlan::AutomationClip* current = nullptr;
        for (const auto& clip : lane.clips) // sorted by start; after a clip its last value holds
            if (clip.start <= tick)
                current = &clip;
        if (current != nullptr) {
            const double local = std::min(tick, (double) current->end) - current->start + current->offset;
            plan->live[(size_t) lane.slot] = lane.spec->denormalise(current->curve.valueAt(local));
        }
    }
}

void Engine::addEvent(int channel, NoteEvent event) noexcept {
    if (channel < 0 || numEvents >= (int) events.size())
        return;
    if (const auto& node = plan->channels[(size_t) channel]; event.on && node.audible)
        for (const int other : node.cuts) { // just before the note itself
            if (numEvents + 2 >= (int) events.size())
                break;
            const int order = event.tag >= liveTagBase ? 2 + numEvents : 0;
            events[(size_t) numEvents++] = { other, { event.offset, false, event.key, 0.0f, event.tag, true }, order };
        }
    // Of the sequence, ends come before starts. Live notes keep the order in which they were played, as a quick
    // tap starts and ends in the same block and must not end first.
    const int order = event.tag >= liveTagBase ? 2 + numEvents : event.on ? 1 : 0;
    events[(size_t) numEvents++] = { channel, event, order };
}

void Engine::gatherLiveNotes(int numSamples) noexcept {
    std::bitset<128> started;
    int offset = 0;
    const auto handle = [&](LiveNote note) {
        const auto key = (size_t) juce::jlimit(0, 127, note.key);
        if (note.on)
            started[key] = true;
        else if (started[key])
            offset = numSamples - 1; // a tap within one block; without any length it would be silent
        if (note.channel == 0) { // from a keyboard: the end belongs to the channel that began, also after another one was selected
            if (note.on)
                midiKeys[key] = midiChannel;
            note.channel = midiKeys[key];
        }
        addEvent(plan->channelIndex(note.channel), { offset, note.on, note.key, note.velocity, liveTagBase + note.key });
        if (playing)
            recordedNotes.push({ note, timeline.position() });
    };
    LiveNote note;
    while (uiNotes.pop(note)) handle(note);
    while (midiNotes.pop(note)) handle(note);
}

int Engine::offsetOf(int tick, int numSamples) const noexcept {
    return (int) juce::jlimit((juce::int64) 0, (juce::int64) numSamples - 1, timeline.samplesUntil(tick));
}

void Engine::gatherSequence(juce::Range<int> ticks, int numSamples) noexcept {
    if (ticks.isEmpty())
        return;
    if (plan->metronome) {
        const int beat = (ticks.getStart() + ticksPerBeat - 1) / ticksPerBeat;
        if (beat * ticksPerBeat < ticks.getEnd()) {
            clickSample = 0;
            clickOffset = offsetOf(beat * ticksPerBeat, numSamples) + plan->latency;
            clickAccent = beat % plan->beatsPerBar == 0;
        }
    }
    if (! plan->songMode) {
        const auto& pattern = plan->patterns[(size_t) plan->pattern];
        gatherPattern(pattern, ticks, 0, std::numeric_limits<int>::max(), 0, numSamples);
        return;
    }
    for (const auto& clip : plan->patternClips) {
        if (clip.start >= ticks.getEnd())
            break; // sorted by start
        if (clip.end > ticks.getStart())
            gatherPattern(plan->patterns[(size_t) clip.pattern], ticks, clip.start, clip.end, clip.offset, numSamples);
    }
}

void Engine::gatherPattern(const RenderPlan::PatternNode& pattern, juce::Range<int> ticks, int clipStart, int clipEnd, int offset, int numSamples) noexcept {
    const int from = std::max(ticks.getStart(), clipStart), to = std::min(ticks.getEnd(), clipEnd);
    if (from >= to || pattern.length <= 0)
        return;
    // `base` is the song position of tick 0 of the current repetition.
    const int origin = clipStart - offset % pattern.length;
    for (int base = origin + (from - origin) / pattern.length * pattern.length; base < to; base += pattern.length) {
        for (const auto& part : pattern.parts) {
            const auto& list = *part.events;
            auto e = std::lower_bound(list.begin(), list.end(), from - base, [](const RenderPlan::Event& x, int t) { return x.tick < t; });
            for (; e != list.end() && e->tick < std::min(to - base, pattern.length); ++e) {
                const int tick = base + e->tick;
                const int start = offsetOf(tick, numSamples);
                const int length = std::min(e->length, clipEnd - tick);
                const auto samples = std::max((juce::int64) 1, (juce::int64) std::llround(length * rate * 60.0 / (plan->live[RenderPlan::tempoSlot] * ticksPerBeat)));
                const bool endsNow = start + samples < numSamples;
                const auto note = endsNow ? activeNotes.end() : std::find_if(activeNotes.begin(), activeNotes.end(), [](const ActiveNote& n) { return ! n.used; });
                // Without room to remember its end, a note would never stop. Better to leave it out.
                if (numEvents + 2 + (int) plan->channels[(size_t) part.channel].cuts.size() > (int) events.size() || (! endsNow && note == activeNotes.end()))
                    return;
                const int tag = nextTag;
                nextTag = nextTag % (liveTagBase - 1) + 1;
                addEvent(part.channel, { start, true, e->key, e->velocity, tag });
                if (endsNow)
                    addEvent(part.channel, { (int) (start + samples), false, e->key, 0.0f, tag });
                else
                    *note = { plan->channels[(size_t) part.channel].id, e->key, tag, start + samples - numSamples, true };
            }
        }
    }
}

void Engine::advanceActiveNotes(int numSamples) noexcept {
    for (auto& n : activeNotes) {
        if (! n.used)
            continue;
        if (n.samplesLeft < numSamples) {
            addEvent(plan->channelIndex(n.channel), { (int) n.samplesLeft, false, n.key, 0.0f, n.tag });
            n.used = false;
        } else {
            n.samplesLeft -= numSamples;
        }
    }
}

void Engine::releaseActiveNotes() noexcept {
    for (auto& n : activeNotes)
        if (n.used) {
            addEvent(plan->channelIndex(n.channel), { 0, false, n.key, 0.0f, n.tag });
            n.used = false;
        }
}

ProcessContext Engine::contextFor(RenderPlan::Params params, const SampleData* sample) const noexcept {
    return { { plan->live.data() + params.first, (size_t) params.count }, sample, plan->live[RenderPlan::tempoSlot], timeline.position(), playing };
}

void Engine::addWithGain(juce::AudioBuffer<float>& target, const juce::AudioBuffer<float>& source, int numSamples,
                         StereoGain& gain, float volume, float pan, bool audible) noexcept {
    const float left = audible ? volume * std::min(1.0f, 1.0f - pan) : 0.0f;
    const float right = audible ? volume * std::min(1.0f, 1.0f + pan) : 0.0f;
    if (! std::exchange(gain.started, true)) {
        gain.left = left;
        gain.right = right;
    }
    target.addFromWithRamp(0, 0, source.getReadPointer(0), numSamples, gain.left, left);
    target.addFromWithRamp(1, 0, source.getReadPointer(1), numSamples, gain.right, right);
    gain.left = left;
    gain.right = right;
}

void Engine::applyPluginParams(ExternalParameters& processor, const std::vector<RenderPlan::PluginParam>& params) const noexcept {
    for (const auto& p : params)
        if (const float value = plan->live[(size_t) p.slot]; value >= 0.0f)
            processor.setParameter(p.index, value);
}

void Engine::renderChannels(int numSamples) noexcept {
    int next = 0;
    for (size_t i = 0; i < plan->channels.size(); ++i) {
        auto& c = plan->channels[i];
        size_t count = 0;
        for (; next < numEvents && events[(size_t) next].channel == (int) i; ++next)
            channelEvents[count++] = events[(size_t) next].event;
        if (c.state->instrument == nullptr)
            continue;
        applyPluginParams(*c.state->instrument, c.pluginParams);
        scratch.clear();
        auto context = contextFor(c.params, c.sample.get());
        const float pitch = plan->live[(size_t) c.volumeSlot + 2] + (c.id == midiChannel ? midiBend.load() : 0.0f);
        c.state->pitch += (pitch - c.state->pitch) * (1.0f - std::exp(-(float) numSamples / (0.005f * (float) rate)));
        context.pitch = c.state->pitch;
        c.state->instrument->process(scratch, numSamples, { channelEvents.data(), count }, context);
        if (removeInvalid(scratch, numSamples))
            c.state->instrument->stopNotes(true);
        if (c.delay != nullptr)
            c.delay->process(scratch, numSamples);
        const float volume = plan->live[(size_t) c.volumeSlot], pan = plan->live[(size_t) c.volumeSlot + 1];
        if (c.audible)
            c.state->meter.add(scratch.getMagnitude(0, numSamples) * volume);
        addWithGain(plan->tracks[(size_t) c.track].state->buffer, scratch, numSamples, c.state->gain, volume, pan, c.audible);
    }
}

void Engine::renderAudioClips(double tick, int numSamples) noexcept {
    const double samplesPerTick = rate * 60.0 / (plan->live[RenderPlan::tempoSlot] * ticksPerBeat);
    for (auto& v : clipVoices)
        v.touched = false;
    for (const auto& clip : plan->audioClips) {
        const double startSample = (clip.start - tick) * samplesPerTick, endSample = (clip.end - tick) * samplesPerTick;
        if (startSample >= numSamples)
            break; // sorted by start
        if (endSample <= 0.0)
            continue;
        const int from = std::max(0, (int) std::floor(startSample + 1.0e-6)), to = std::min(numSamples, (int) std::floor(endSample + 1.0e-6)); // rounded like notes
        if (from >= to)
            continue;

        ClipVoice* voice = nullptr;
        for (auto& v : clipVoices)
            if (v.used && v.clip == clip.id)
                voice = &v;
        if (voice == nullptr)
            for (auto& v : clipVoices)
                if (! v.used) { voice = &v; break; }
        if (voice == nullptr)
            continue;
        const double step = clip.sample->sampleRate / rate;
        if (! voice->used || voice->start != clip.start || voice->offset != clip.offset || voice->sample != clip.sample.get())
            *voice = { clip.id, clip.offset * clip.sample->sampleRate + std::max(0.0, from - startSample) * step, clip.start, clip.offset, clip.sample.get(), true, true };
        voice->touched = true;

        // Short fades at both ends of the clip prevent clicks.
        const double fade = 0.003 * rate;
        const bool stereo = clip.sample->audio.getNumChannels() > 1, fromFileStart = clip.offset <= 0.0;
        auto& target = plan->tracks[(size_t) clip.track].state->buffer;
        const double fadeIn = clip.fadeIn * samplesPerTick, fadeOut = clip.fadeOut * samplesPerTick;
        for (int i = from; i < to; ++i) {
            const double in = fromFileStart ? 1.0 : (i - startSample) / fade, out = (endSample - i) / fade;
            float gain = clip.gain * (float) juce::jlimit(0.0, 1.0, std::min(in, out));
            // The user's fades keep the loudness even when two clips cross.
            if (fadeIn > 0.0 && i - startSample < fadeIn)
                gain *= (float) std::sin(juce::MathConstants<double>::halfPi * std::max(0.0, i - startSample) / fadeIn);
            if (fadeOut > 0.0 && endSample - i < fadeOut)
                gain *= (float) std::sin(juce::MathConstants<double>::halfPi * std::max(0.0, endSample - i) / fadeOut);
            for (int c = 0; c < 2; ++c)
                target.addSample(c, i, gain * readInterpolated(clip.sample->audio.getReadPointer(stereo ? c : 0), clip.sample->length(), voice->position));
            voice->position += step;
        }
    }
    for (auto& v : clipVoices)
        if (! v.touched)
            v.used = false;
}

void Engine::renderMixer(int numSamples) noexcept {
    mixed.clear();
    for (auto& t : plan->tracks) {
        auto& state = *t.state;
        removeInvalid(state.buffer, numSamples);
        for (auto& e : t.effects)
            if (e.enabled) {
                applyPluginParams(*e.state->effect, e.pluginParams);
                auto context = contextFor(e.params, nullptr);
                if (e.sidechain >= 0) { // that track is finished, as it comes earlier in the plan
                    const auto& source = plan->tracks[(size_t) e.sidechain].state->buffer;
                    for (int c = 0; c < 2; ++c)
                        sidechain.copyFrom(c, 0, source, c, 0, numSamples);
                    if (e.sidechainDelay != nullptr)
                        e.sidechainDelay->process(sidechain, numSamples);
                    context.sidechain = &sidechain;
                }
                e.state->effect->process(state.buffer, numSamples, context);
                if (removeInvalid(state.buffer, numSamples))
                    e.state->effect->reset();
                if (e.state->tap.watched.load(std::memory_order_relaxed))
                    e.state->tap.add(state.buffer, numSamples);
            }

        // The fader, leaving the result in the track's own buffer for meters and stems.
        scratch.clear();
        addWithGain(scratch, state.buffer, numSamples, state.gain, plan->live[(size_t) t.volumeSlot], plan->live[(size_t) t.volumeSlot + 1], t.audible);
        for (int c = 0; c < 2; ++c)
            state.buffer.copyFrom(c, 0, scratch, c, 0, numSamples);
        state.left.add(state.buffer.getMagnitude(0, 0, numSamples));
        state.right.add(state.buffer.getMagnitude(1, 0, numSamples));

        for (auto& s : t.sends) {
            const float amount = plan->live[(size_t) s.amountSlot];
            for (int c = 0; c < 2; ++c)
                scratch.copyFromWithRamp(c, 0, state.buffer.getReadPointer(c), numSamples, *s.lastAmount, amount);
            *s.lastAmount = amount;
            if (s.delay != nullptr)
                s.delay->process(scratch, numSamples);
            for (int c = 0; c < 2; ++c)
                plan->tracks[(size_t) s.target].state->buffer.addFrom(c, 0, scratch, c, 0, numSamples);
        }
        const auto* sent = &state.buffer;
        if (t.outputDelay != nullptr) {
            for (int c = 0; c < 2; ++c)
                scratch.copyFrom(c, 0, state.buffer, c, 0, numSamples);
            t.outputDelay->process(scratch, numSamples);
            sent = &scratch;
        }
        auto& target = t.output >= 0 ? plan->tracks[(size_t) t.output].state->buffer : mixed;
        for (int c = 0; c < 2; ++c)
            target.addFrom(c, 0, *sent, c, 0, numSamples);
    }
}

bool Engine::removeInvalid(juce::AudioBuffer<float>& audio, int numSamples) noexcept {
    if (isFinite(audio, numSamples))
        return false;
    audio.clear();
    faults.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void Engine::renderPreview(int numSamples) noexcept {
    if (plan->previewSerial != previewSerial) {
        previewSerial = plan->previewSerial;
        previewPosition = plan->preview != nullptr ? 0.0 : -1.0;
    }
    if (previewPosition < 0.0 || plan->preview == nullptr)
        return;
    const auto& sample = *plan->preview;
    const bool stereo = sample.audio.getNumChannels() > 1;
    for (int i = 0; i < numSamples && previewPosition >= 0.0; ++i) {
        for (int c = 0; c < 2; ++c)
            mixed.addSample(c, i, 0.7f * readInterpolated(sample.audio.getReadPointer(stereo ? c : 0), sample.length(), previewPosition));
        previewPosition += sample.sampleRate / rate;
        if (previewPosition >= sample.length())
            previewPosition = -1.0;
    }
    removeInvalid(mixed, numSamples);
}

void Engine::renderClick(int numSamples) noexcept {
    if (clickSample < 0)
        return;
    if (clickOffset >= numSamples) { // waiting for slower plugins
        clickOffset -= numSamples;
        return;
    }
    const int length = (int) (0.05 * rate);
    const float frequency = clickAccent ? 1760.0f : 1175.0f;
    for (int i = clickOffset; i < numSamples && clickSample < length; ++i, ++clickSample) {
        const float t = (float) (clickSample / rate);
        const float value = 0.35f * std::sin(juce::MathConstants<float>::twoPi * frequency * t) * std::exp(-t / 0.01f);
        mixed.addSample(0, i, value);
        mixed.addSample(1, i, value);
    }
    clickOffset = 0;
    if (clickSample >= length)
        clickSample = -1;
}

} // namespace sonarium
