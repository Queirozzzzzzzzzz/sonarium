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
    // Tracks farther from the master come first.
    std::vector<std::pair<int, int>> byDepth;
    for (size_t i = 0; i < project.mixer.size(); ++i) {
        int depth = 0;
        for (auto at = (int) i; at != 0 && depth <= (int) project.mixer.size(); ++depth) {
            const auto next = indexOf.find(project.mixer[(size_t) at].output);
            at = next != indexOf.end() ? next->second : 0;
        }
        byDepth.emplace_back(-depth, (int) i);
    }
    std::sort(byDepth.begin(), byDepth.end());
    std::vector<int> order;
    for (const auto& [depth, index] : byDepth)
        order.push_back(index);
    return order;
}

/** Tracks to hear: with solo active, the soloed ones, whatever feeds them and whatever they feed. */
static std::set<Id> audibleTracks(const Project& project) {
    std::set<Id> soloed, audible;
    for (const auto& t : project.mixer)
        if (t.solo)
            soloed.insert(t.id);
    for (const auto& t : project.mixer) {
        std::vector<Id> path;
        bool reachesSolo = false;
        for (const auto* at = &t; at != nullptr && path.size() <= project.mixer.size(); at = project.findMixerTrack(at->output)) {
            path.push_back(at->id);
            reachesSolo |= soloed.contains(at->id);
        }
        if (soloed.empty() || reachesSolo)
            audible.insert(t.id);
        if (t.solo)
            audible.insert(path.begin(), path.end());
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
    const auto sampleOf = [&](Id id) {
        const auto* sample = project.findSample(id);
        return sample != nullptr ? samples(sample->path) : SamplePtr();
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
        RenderPlan::TrackNode node { t.id, state, volume, audible.contains(t.id), -1, {} };
        for (const auto& e : t.effects) {
            auto& effect = effectStates[e.id];
            if (effect == nullptr) {
                effect = std::make_shared<EffectState>();
                effect->effect = ! e.isPlugin() ? createEffect(e.type) : plugins != nullptr ? plugins->createPluginEffect(e, sampleRate) : nullptr;
                if (effect->effect != nullptr)
                    effect->effect->prepare(sampleRate);
            }
            usedEffects[e.id] = effect;
            node.effects.push_back({ effect, addDevice(e), e.enabled && effect->effect != nullptr });
        }
        trackIndex[t.id] = (int) plan->tracks.size();
        plan->tracks.push_back(std::move(node));
    }
    const int master = trackIndex[project.master().id];
    const auto trackOrMaster = [&](Id id) { const auto found = trackIndex.find(id); return found != trackIndex.end() ? found->second : master; };
    for (auto& node : plan->tracks)
        node.output = node.id == project.master().id ? -1 : trackOrMaster(project.findMixerTrack(node.id)->output);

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
        const int volume = addSlots({ c.volume, c.pan });
        slots[{ c.id, volumeSpec().id }] = volume;
        slots[{ c.id, panSpec().id }] = volume + 1;
        channelIndex[c.id] = (int) plan->channels.size();
        plan->channels.push_back({ c.id, state, volume, addDevice(c.instrument), ! c.mute && (! channelSolo || c.solo),
                                   trackOrMaster(c.mixerTrack), sampleOf(c.sample) });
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
    std::map<Id, std::vector<RenderPlan::AutomationClip>> automationClips;
    for (const auto& clip : *project.clips) {
        const auto* t = project.findTrack(clip.track);
        if (clip.mute || t == nullptr || t->mute || (trackSolo && ! t->solo))
            continue;
        if (clip.kind == ClipKind::pattern) {
            if (const auto found = patternIndex.find(clip.source); found != patternIndex.end())
                plan->patternClips.push_back({ clip.start, clip.end(), clip.offset, found->second });
        } else if (clip.kind == ClipKind::audio) {
            if (auto sample = sampleOf(clip.source); sample != nullptr)
                plan->audioClips.push_back({ clip.id, clip.start, clip.end(), clip.audioOffset, clip.gain, trackOrMaster(t->mixerTrack), std::move(sample) });
        } else if (const auto* automation = project.findAutomation(clip.source)) {
            automationClips[automation->id].push_back({ clip.start, clip.end(), clip.offset, *automation });
        }
    }
    for (auto& [id, clips] : automationClips) {
        const auto& a = clips.front().curve;
        const auto* spec = project.findParam(a.target, a.param);
        int slot = -1;
        if (a.target == 0)
            slot = RenderPlan::tempoSlot;
        else if (const auto found = slots.find({ a.target, a.param }); found != slots.end())
            slot = found->second;
        else if (const auto device = deviceSlots.find(a.target); device != deviceSlots.end())
            slot = device->second + findDeviceType(project.findDevice(a.target)->type)->indexOf(a.param);
        if (spec != nullptr && slot >= 0)
            plan->automation.push_back({ slot, spec, std::move(clips) });
    }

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

ChannelState* PlanBuilder::channelState(Id channel) const {
    const auto device = deviceOfChannel.find(channel);
    const auto found = device != deviceOfChannel.end() ? channelStates.find(device->second) : channelStates.end();
    return found != channelStates.end() ? found->second.get() : nullptr;
}

TrackState* PlanBuilder::trackState(Id track) const {
    const auto found = trackStates.find(track);
    return found != trackStates.end() ? found->second.get() : nullptr;
}

} // namespace sonarium
