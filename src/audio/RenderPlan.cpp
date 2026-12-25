#include "audio/RenderPlan.h"

#include <algorithm>
#include <set>

namespace sonarium {

void PlanBuilder::prepare(double newSampleRate) {
    sampleRate = newSampleRate;
    channelStates.clear();
    effectStates.clear();
    trackStates.clear();
}

std::shared_ptr<const RenderPlan::Sequence> PlanBuilder::sequenceFor(const Cow<NoteList>& notes, float swing) {
    if (const auto found = sequences.find(notes.identity()); found != sequences.end() && found->second.swing == swing) {
        usedSequences.insert(*found);
        return found->second.events;
    }
    auto events = std::make_shared<RenderPlan::Sequence>();
    events->reserve(notes->size());
    for (const auto& n : *notes) {
        // Swing delays every second step by up to half a step.
        const bool offbeat = (n.start / ticksPerStep) % 2 == 1;
        events->push_back({ n.start + (offbeat ? juce::roundToInt(swing * ticksPerStep * 0.5f) : 0), n.length, n.key, n.velocity });
    }
    std::stable_sort(events->begin(), events->end(), [](const auto& a, const auto& b) { return a.tick < b.tick; });
    // The cache keeps `notes` alive, so its address cannot be reused while the entry exists.
    usedSequences.insert_or_assign(notes.identity(), CachedSequence { notes, swing, events });
    return events;
}

std::vector<int> PlanBuilder::processingOrder(const Project& project) {
    std::map<Id, int> indexOf;
    for (size_t i = 0; i < project.mixer.size(); ++i)
        indexOf[project.mixer[i].id] = (int) i;
    // Depth first from the master's point of view: a track is listed after everything it feeds.
    std::vector<int> order;
    std::vector<bool> visited(project.mixer.size(), false);
    const std::function<void(int)> visit = [&](int index) {
        if (visited[(size_t) index])
            return;
        visited[(size_t) index] = true;
        const auto& t = project.mixer[(size_t) index];
        const auto feed = [&](Id id) {
            if (const auto found = indexOf.find(id); found != indexOf.end())
                visit(found->second);
        };
        feed(t.output);
        for (const auto& send : t.sends)
            feed(send.target);
        for (const auto& other : project.mixer)
            if (std::any_of(other.effects.begin(), other.effects.end(), [&](const Device& d) { return d.sidechain == t.id; }))
                feed(other.id);
        order.push_back(index);
    };
    visit(0); // the master
    for (int i = 1; i < (int) project.mixer.size(); ++i)
        visit(i);
    std::reverse(order.begin(), order.end());
    return order;
}

/** Tracks to hear: with solo active, the soloed ones, whatever feeds them and whatever they feed. */
static std::set<Id> audibleTracks(const Project& project) {
    std::set<Id> soloed, audible;
    for (const auto& t : project.mixer)
        if (t.solo)
            soloed.insert(t.id);
    // Everything that `id` feeds, directly or not, including itself
    const auto downstream = [&](Id id) {
        std::set<Id> found;
        std::vector<Id> next { id };
        while (! next.empty()) {
            const auto* t = project.findMixerTrack(next.back());
            next.pop_back();
            if (t == nullptr || ! found.insert(t->id).second)
                continue;
            next.push_back(t->output);
            for (const auto& s : t->sends)
                next.push_back(s.target);
        }
        return found;
    };
    for (const auto& t : project.mixer) {
        const auto reached = downstream(t.id);
        if (soloed.empty() || std::any_of(reached.begin(), reached.end(), [&](Id id) { return soloed.contains(id); }))
            audible.insert(t.id);
        if (t.solo)
            audible.insert(reached.begin(), reached.end());
    }
    for (const auto& t : project.mixer)
        if (t.mute)
            audible.erase(t.id);
    return audible;
}

template <typename Items>
static bool anySolo(const Items& items) {
    return std::any_of(items.begin(), items.end(), [](const auto& x) { return x.solo; });
}

SampleVariant variantFor(const Project& project, const Clip& clip) {
    // Rounded, so that equal settings share one version.
    const double speed = std::round(project.speedOf(clip) * 1.0e6) / 1.0e6;
    const double tape = clip.keepPitch ? 0.0 : 12.0 * std::log2(speed);
    return { speed, clip.pitch + tape, clip.reverse };
}

std::unique_ptr<RenderPlan> PlanBuilder::build(const Project& project, const PlaybackSettings& settings, const SampleSource& samples, PluginProvider* plugins) {
    auto plan = std::make_unique<RenderPlan>();
    std::map<std::pair<Id, juce::String>, int> slots; // volume and panning of channels and tracks
    std::map<Id, int> deviceSlots, trackIndex;
    std::map<Id, std::shared_ptr<ChannelState>> usedChannels;
    std::map<Id, std::shared_ptr<EffectState>> usedEffects;
    std::map<Id, std::shared_ptr<TrackState>> usedTracks;

    const auto addSlots = [&](std::initializer_list<float> values) {
        plan->base.insert(plan->base.end(), values);
        return (int) (plan->base.size() - values.size());
    };
    const auto addDevice = [&](const Device& d) {
        const RenderPlan::Params params { (int) plan->base.size(), (int) d.params.size() };
        plan->base.insert(plan->base.end(), d.params.begin(), d.params.end());
        deviceSlots[d.id] = params.first;
        return params;
    };
    const auto sampleOf = [&](Id id, const SampleVariant& variant = {}) {
        const auto* sample = project.findSample(id);
        return sample != nullptr ? samples(sample->path, variant) : SamplePtr();
    };
    addSlots({ (float) project.bpm }); // RenderPlan::tempoSlot

    // Mixer
    const auto audible = audibleTracks(project);
    for (const int index : processingOrder(project)) {
        const auto& t = project.mixer[(size_t) index];
        auto& state = trackStates[t.id];
        if (state == nullptr)
            state = std::make_shared<TrackState>();
        usedTracks[t.id] = state;
        const int volume = addSlots({ t.volume, t.pan });
        slots[{ t.id, volumeSpec().id }] = volume;
        slots[{ t.id, panSpec().id }] = volume + 1;
        RenderPlan::TrackNode node { t.id, state, volume, audible.contains(t.id), -1, {}, {}, {}, {} };
        for (const auto& e : t.effects) {
            auto& effect = effectStates[e.id];
            if (effect == nullptr) {
                effect = std::make_shared<EffectState>();
                effect->effect = ! e.isPlugin() ? createEffect(e.type) : plugins != nullptr ? plugins->createPluginEffect(e, sampleRate) : nullptr;
                if (effect->effect != nullptr)
                    effect->effect->prepare(sampleRate);
            }
            usedEffects[e.id] = effect;
            node.effects.push_back({ effect, addDevice(e), e.enabled && effect->effect != nullptr, {}, e.id, -1, {} });
        }
        trackIndex[t.id] = (int) plan->tracks.size();
        plan->tracks.push_back(std::move(node));
    }
    const int master = trackIndex[project.master().id];
    const auto trackOrMaster = [&](Id id) { const auto found = trackIndex.find(id); return found != trackIndex.end() ? found->second : master; };
    std::map<std::pair<Id, Id>, std::shared_ptr<float>> usedSends;
    for (auto& node : plan->tracks) {
        const auto& t = *project.findMixerTrack(node.id);
        node.output = node.id == project.master().id ? -1 : trackOrMaster(t.output);
        for (auto& e : node.effects)
            if (const auto source = trackIndex.find(findById(t.effects, e.id)->sidechain); source != trackIndex.end())
                e.sidechain = source->second;
        for (const auto& s : t.sends) {
            auto& last = sendAmounts[{ t.id, s.target }];
            if (last == nullptr)
                last = std::make_shared<float>(0.0f);
            usedSends[{ t.id, s.target }] = last;
            const int amount = addSlots({ s.amount });
            slots[{ t.id, sendParam(s.target) }] = amount;
            node.sends.push_back({ trackOrMaster(s.target), amount, last, {} });
        }
    }
    sendAmounts = std::move(usedSends);

    // Channels
    std::map<Id, int> channelIndex;
    deviceOfChannel.clear();
    const bool channelSolo = anySolo(project.channels);
    for (const auto& c : project.channels) {
        auto& state = channelStates[c.instrument.id];
        if (state == nullptr) {
            state = std::make_shared<ChannelState>();
            state->instrument = ! c.instrument.isPlugin() ? createInstrument(c.instrument.type)
                              : plugins != nullptr ? plugins->createPluginInstrument(c.instrument, sampleRate) : nullptr;
            if (state->instrument != nullptr)
                state->instrument->prepare(sampleRate);
        }
        usedChannels[c.instrument.id] = state;
        deviceOfChannel[c.id] = c.instrument.id;
        const int volume = addSlots({ c.volume, c.pan, c.pitch });
        slots[{ c.id, volumeSpec().id }] = volume;
        slots[{ c.id, panSpec().id }] = volume + 1;
        slots[{ c.id, pitchSpec().id }] = volume + 2;
        channelIndex[c.id] = (int) plan->channels.size();
        plan->channels.push_back({ c.id, state, volume, addDevice(c.instrument), ! c.mute && (! channelSolo || c.solo),
                                   trackOrMaster(c.mixerTrack), sampleOf(c.sample), {}, {}, {} });
        for (const auto& other : project.channels)
            if (c.cutGroup != 0 && other.cutGroup == c.cutGroup)
                plan->channels.back().cuts.push_back((int) (&other - project.channels.data()));
    }

    // Patterns
    std::map<Id, int> patternIndex;
    for (const auto& p : project.patterns) {
        patternIndex[p.id] = (int) plan->patterns.size();
        RenderPlan::PatternNode node;
        node.length = p.lengthInTicks(project.beatsPerBar);
        for (const auto& [channel, notes] : p.notes)
            if (const auto found = channelIndex.find(channel); found != channelIndex.end())
                node.parts.push_back({ found->second, sequenceFor(notes, project.swing) });
        plan->patterns.push_back(std::move(node));
    }

    // Playlist
    const bool trackSolo = anySolo(project.tracks);
    // By what they control, so that of two curves for one parameter the one that started last applies
    std::map<std::pair<Id, juce::String>, std::vector<RenderPlan::AutomationClip>> automationClips;
    for (const auto& clip : *project.clips) {
        const auto* t = project.findTrack(clip.track);
        if (clip.mute || t == nullptr || t->mute || (trackSolo && ! t->solo))
            continue;
        if (clip.kind == ClipKind::pattern) {
            if (const auto found = patternIndex.find(clip.source); found != patternIndex.end())
                plan->patternClips.push_back({ clip.start, clip.end(), clip.offset, found->second });
        } else if (clip.kind == ClipKind::audio) {
            if (auto sample = sampleOf(clip.source, variantFor(project, clip)); sample != nullptr)
                plan->audioClips.push_back({ clip.id, clip.start, clip.end(), clip.audioOffset / project.speedOf(clip), clip.gain, trackOrMaster(t->mixerTrack), clip.fadeIn, clip.fadeOut, std::move(sample) });
        } else if (const auto* automation = project.findAutomation(clip.source)) {
            automationClips[{ automation->target, automation->param }].push_back({ clip.start, clip.end(), clip.offset, *automation });
        }
    }
    const auto addPluginParam = [&](Id device, const juce::String& param) {
        const auto attach = [&](const ExternalParameters* processor, std::vector<RenderPlan::PluginParam>& to) {
            const int index = processor != nullptr ? processor->parameterIndex(param) : -1;
            if (index < 0)
                return -1;
            to.push_back({ addSlots({ RenderPlan::notAutomated }), index });
            return to.back().slot;
        };
        for (size_t i = 0; i < project.channels.size(); ++i)
            if (project.channels[i].instrument.id == device)
                return attach(plan->channels[i].state->instrument.get(), plan->channels[i].pluginParams);
        for (auto& t : plan->tracks)
            for (size_t i = 0; i < t.effects.size(); ++i)
                if (project.findMixerTrack(t.id)->effects[i].id == device)
                    return attach(t.effects[i].state->effect.get(), t.effects[i].pluginParams);
        return -1;
    };
    for (auto& [parameter, clips] : automationClips) {
        if (settings.manual.contains(parameter))
            continue;
        const auto& a = clips.front().curve;
        const auto* spec = project.findParam(a.target, a.param);
        int slot = -1;
        if (a.target == 0)
            slot = RenderPlan::tempoSlot;
        else if (const auto found = slots.find({ a.target, a.param }); found != slots.end())
            slot = found->second;
        else if (a.param.startsWith(pluginParamPrefix))
            slot = addPluginParam(a.target, a.param.substring(pluginParamPrefix.length()));
        else if (const auto device = deviceSlots.find(a.target); device != deviceSlots.end())
            slot = device->second + findDeviceType(project.findDevice(a.target)->type)->indexOf(a.param);
        if (spec != nullptr && slot >= 0)
            plan->automation.push_back({ slot, spec, std::move(clips) });
    }

    compensateLatency(*plan);
    plan->live = plan->base;
    plan->songMode = settings.songMode;
    plan->metronome = settings.metronome;
    plan->beatsPerBar = project.beatsPerBar;
    if (const auto found = patternIndex.find(settings.pattern); found != patternIndex.end())
        plan->pattern = found->second;
    if (! settings.songMode) {
        plan->loopEnd = plan->patterns[(size_t) plan->pattern].length;
    } else if (project.loopEnabled) {
        plan->loopStart = project.loopStart;
        plan->loopEnd = project.loopEnd;
    } else {
        plan->loopEnd = std::max(project.songLength(), project.ticksPerBar());
    }
    plan->preview = settings.preview;
    plan->previewSerial = settings.previewSerial;

    channelStates = std::move(usedChannels);
    effectStates = std::move(usedEffects);
    trackStates = std::move(usedTracks);
    sequences = std::move(usedSequences);
    usedSequences.clear();
    return plan;
}

DelayPtr PlanBuilder::delayFor(Id from, Id to, int samples) {
    if (samples <= 0)
        return {};
    auto& line = delays[{ from, to }];
    if (line == nullptr || line->ring.getNumSamples() != samples)
        line = std::make_shared<DelayLine>(samples); // the audio thread may still use the old one
    usedDelays[{ from, to }] = line;
    return line;
}

/** Where sounds meet, the earlier ones wait for the latest. */
void PlanBuilder::compensateLatency(RenderPlan& plan) {
    std::vector<int> arrival(plan.tracks.size(), 0); // per track, at its input
    const auto latencyOfChannel = [](const RenderPlan::ChannelNode& c) { return c.state->instrument != nullptr ? c.state->instrument->latency() : 0; };
    for (const auto& c : plan.channels)
        arrival[(size_t) c.track] = std::max(arrival[(size_t) c.track], latencyOfChannel(c));

    std::vector<int> departure(plan.tracks.size(), 0);
    for (size_t i = 0; i < plan.tracks.size(); ++i) { // sources come before their targets
        const auto& t = plan.tracks[i];
        for (const auto& e : t.effects) // a compressor has to wait for what it listens to
            if (e.enabled && e.sidechain >= 0)
                arrival[i] = std::max(arrival[i], departure[(size_t) e.sidechain]);
        departure[i] = arrival[i];
        for (const auto& e : t.effects)
            if (e.enabled)
                departure[i] += e.state->effect->latency();
        const auto reach = [&](int target) { arrival[(size_t) target] = std::max(arrival[(size_t) target], departure[i]); };
        if (t.output >= 0)
            reach(t.output);
        for (const auto& s : t.sends)
            reach(s.target);
    }

    const auto wait = [&](Id from, int target, int since) { return delayFor(from, plan.tracks[(size_t) target].id, arrival[(size_t) target] - since); };
    for (auto& c : plan.channels)
        c.delay = wait(c.id, c.track, latencyOfChannel(c));
    for (const auto& clip : plan.audioClips)
        plan.tracks[(size_t) clip.track].clipDelay = wait(0, clip.track, 0);
    latencies.clear();
    for (size_t i = 0; i < plan.tracks.size(); ++i) {
        auto& t = plan.tracks[i];
        latencies[t.id] = departure[i];
        for (int now = arrival[i]; auto& e : t.effects)
            if (e.enabled) {
                if (e.sidechain >= 0)
                    e.sidechainDelay = delayFor(e.id, t.id, now - departure[(size_t) e.sidechain]);
                now += e.state->effect->latency();
            }
        if (t.output >= 0)
            t.outputDelay = wait(t.id, t.output, departure[i]);
        for (auto& s : t.sends)
            // Negative, because a track may feed the same target through its output and a send
            s.delay = delayFor(-t.id, plan.tracks[(size_t) s.target].id, arrival[(size_t) s.target] - departure[i]);
    }
    plan.latency = departure.back();
    delays = std::move(usedDelays);
    usedDelays.clear();
}

ChannelState* PlanBuilder::channelState(Id channel) const {
    const auto device = deviceOfChannel.find(channel);
    const auto found = device != deviceOfChannel.end() ? channelStates.find(device->second) : channelStates.end();
    return found != channelStates.end() ? found->second.get() : nullptr;
}

EffectState* PlanBuilder::effectState(Id device) const {
    const auto found = effectStates.find(device);
    return found != effectStates.end() ? found->second.get() : nullptr;
}

TrackState* PlanBuilder::trackState(Id track) const {
    const auto found = trackStates.find(track);
    return found != trackStates.end() ? found->second.get() : nullptr;
}

} // namespace sonarium
