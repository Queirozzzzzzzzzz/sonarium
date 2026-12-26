#include "core/Model.h"

#include <algorithm>

namespace sonarium {

const NoteList& Pattern::notesFor(Id channel) const {
    static const NoteList none;
    const auto found = notes.find(channel);
    return found == notes.end() ? none : *found->second;
}

int Pattern::lengthInTicks(int beatsPerBar) const {
    int last = 0;
    for (const auto& [channel, list] : notes)
        if (! list->empty())
            last = std::max(last, list->back().start + 1); // sorted by start
    const int base = steps * ticksPerStep, bar = beatsPerBar * ticksPerBeat;
    return last <= base ? base : (last + bar - 1) / bar * bar;
}

juce::String Device::displayName() const {
    if (isPlugin())
        return pluginName;
    if (const auto* t = findDeviceType(type))
        return t->name;
    return type;
}

float Automation::valueAt(double tick) const {
    const auto& p = *points;
    if (p.empty())
        return 0.0f;
    if (tick <= p.front().tick)
        return p.front().value;
    const auto next = std::upper_bound(p.begin(), p.end(), tick, [](double t, const AutomationPoint& point) { return t < point.tick; });
    if (next == p.end())
        return p.back().value;
    const auto& a = *(next - 1);
    const auto& b = *next;
    auto x = (float) ((tick - a.tick) / (double) (b.tick - a.tick));
    if (a.curve != 0.0f)
        x = std::pow(x, std::pow(8.0f, a.curve)); // positive bends start slowly
    return a.value + (b.value - a.value) * x;
}

int Project::songLength() const {
    int end = 0;
    for (const auto& clip : *clips)
        end = std::max(end, clip.end());
    const int bar = ticksPerBar();
    return (end + bar - 1) / bar * bar;
}

const Channel* Project::findChannel(Id id) const { return findById(channels, id); }
const Pattern* Project::findPattern(Id id) const { return findById(patterns, id); }
const Sample* Project::findSample(Id id) const { return findById(samples, id); }
const MixerTrack* Project::findMixerTrack(Id id) const { return findById(mixer, id); }
const PlaylistTrack* Project::findTrack(Id id) const { return findById(tracks, id); }
const Automation* Project::findAutomation(Id id) const { return findById(automations, id); }
double Project::speedOf(const Clip& c) const { return std::clamp(c.tempo > 0.0 ? bpm / c.tempo : c.speed, minClipSpeed, maxClipSpeed); }

const Clip* Project::findClip(Id id) const { return findById(*clips, id); }

const VocalTrack* Project::findVocal(Id id) const { return findById(vocals, id); }

const VocalPhrase* Project::findPhrase(Id id) const {
    for (const auto& v : vocals)
        if (const auto* phrase = findById(*v.phrases, id))
            return phrase;
    return nullptr;
}

juce::String VocalPhrase::text() const {
    juce::String result;
    for (const auto& s : syllables)
        result << (result.isEmpty() ? "" : s.joined ? "-" : " ") << s.text;
    return result;
}

const Device* Project::findDevice(Id id) const {
    for (const auto& channel : channels)
        if (channel.instrument.id == id)
            return &channel.instrument;
    for (const auto& track : mixer)
        if (const auto* effect = findById(track.effects, id))
            return effect;
    return nullptr;
}

const Send* Project::findSend(Id track, const juce::String& param) const {
    if (const auto* t = findMixerTrack(track))
        for (const auto& s : t->sends)
            if (sendParam(s.target) == param)
                return &s;
    return nullptr;
}

const ParamSpec* Project::findParam(Id target, const juce::String& param) const {
    if (target == 0)
        return param == tempoSpec().id ? &tempoSpec() : nullptr;
    if (param == pitchSpec().id && findChannel(target) != nullptr)
        return &pitchSpec();
    if (findChannel(target) != nullptr || findMixerTrack(target) != nullptr)
        return param == volumeSpec().id ? &volumeSpec() : param == panSpec().id ? &panSpec() : findSend(target, param) != nullptr ? &volumeSpec() : nullptr;
    if (const auto* device = findDevice(target)) {
        if (device->isPlugin())
            return param.startsWith(pluginParamPrefix) ? &pluginParamSpec() : nullptr;
        if (const auto* type = findDeviceType(device->type))
            if (const int index = type->indexOf(param); index >= 0)
                return &type->params[(size_t) index];
    }
    return nullptr;
}

float Project::paramValue(Id target, const juce::String& param) const {
    if (target == 0)
        return (float) bpm;
    if (const auto* channel = findChannel(target))
        return param == volumeSpec().id ? channel->volume : param == pitchSpec().id ? channel->pitch : channel->pan;
    if (const auto* send = findSend(target, param))
        return send->amount;
    if (const auto* track = findMixerTrack(target))
        return param == volumeSpec().id ? track->volume : track->pan;
    if (const auto* device = findDevice(target))
        if (const auto* type = findDeviceType(device->type))
            if (const int index = type->indexOf(param); index >= 0)
                return device->params[(size_t) index];
    return 0.0f;
}

const ControllerLink* Project::findController(Id target, const juce::String& param) const {
    for (const auto& c : controllers)
        if (c.target == target && c.param == param)
            return &c;
    return nullptr;
}

juce::String Project::describeTarget(Id target, const juce::String& param) const {
    const auto* spec = findParam(target, param);
    const auto name = spec != nullptr ? spec->name : param;
    if (target == 0)
        return name;
    if (const auto* channel = findChannel(target))
        return channel->name + " - " + name;
    if (const auto* track = findMixerTrack(target)) {
        const auto* send = findSend(target, param);
        return track->name + " - " + (send != nullptr ? "Send to " + findMixerTrack(send->target)->name : name);
    }
    for (const auto& channel : channels)
        if (channel.instrument.id == target)
            return channel.name + " - " + name;
    for (const auto& track : mixer)
        if (const auto* effect = findById(track.effects, target))
            return track.name + " - " + effect->displayName() + " " + name;
    return name;
}

juce::uint32 paletteColour(int index) {
    static const juce::uint32 colours[] = { 0xff3aa7e0, 0xff4fbf6b, 0xfff0a23c, 0xffe0607a, 0xff8f7fe8,
                                            0xff28b8b0, 0xffd9c23a, 0xffe27bc0, 0xff6f9fd8, 0xff9ccc4a };
    return colours[(size_t) (std::abs(index) % 10)];
}

Project createEmptyProject() {
    Project p;
    p.title = "Untitled";
    p.mixer.push_back({ p.newId(), "Master", 0xff4a90c0, 1.0f, 0.0f, false, false, 0, {} });
    Pattern pattern;
    pattern.id = p.newId();
    pattern.name = "Pattern 1";
    pattern.colour = paletteColour(0);
    p.patterns.push_back(pattern);
    for (int i = 0; i < 12; ++i)
        p.tracks.push_back({ p.newId(), "Track " + juce::String(i + 1), paletteColour(i), false, false, p.master().id });
    return p;
}

Project createDefaultProject() {
    auto p = createEmptyProject();
    const Id master = p.master().id;
    for (int i = 0; i < 8; ++i)
        p.mixer.push_back({ p.newId(), "Insert " + juce::String(i + 1), paletteColour(i), 0.8f, 0.0f, false, false, master, {} });

    const auto addChannel = [&](const juce::String& name, const juce::String& type, const juce::String& file, int insert) {
        Channel c;
        c.id = p.newId();
        c.name = name;
        c.colour = paletteColour((int) p.channels.size());
        c.instrument.id = p.newId();
        c.instrument.type = type;
        c.instrument.params = findDeviceType(type)->defaults();
        c.mixerTrack = p.mixer[(size_t) insert].id;
        if (file.isNotEmpty()) {
            p.samples.push_back({ p.newId(), name, "factory:" + file });
            c.sample = p.samples.back().id;
        }
        p.channels.push_back(c);
    };
    addChannel("Kick", "sampler", "Drums/Kick Deep.wav", 1);
    addChannel("Clap", "sampler", "Drums/Clap Bright.wav", 2);
    addChannel("Hat", "sampler", "Drums/Hat Closed.wav", 3);
    addChannel("Snare", "sampler", "Drums/Snare Crisp.wav", 4);
    addChannel("Aqua Synth", "synth", {}, 5);
    return p;
}

} // namespace sonarium
