#include "commands/Commands.h"

#include <algorithm>

namespace sonarium {

static juce::StringArray instrumentTypes() {
    juce::StringArray ids;
    for (const auto& t : deviceTypes())
        if (t.kind == DeviceType::Kind::instrument)
            ids.add(t.id);
    ids.add("plugin");
    return ids;
}

static juce::Result applyChannelArgs(Project& p, Channel& c, const Args& a) {
    a.update("name", c.name);
    a.updateColour(c.colour);
    a.update("volume", c.volume);
    a.update("pan", c.pan);
    a.update("mute", c.mute);
    a.update("solo", c.solo);
    if (a.has("mixerTrack")) {
        if (p.findMixerTrack(a.id("mixerTrack")) == nullptr)
            return edit::missing("mixer track", a.id("mixerTrack"));
        c.mixerTrack = a.id("mixerTrack");
    }
    if (a.has("sample"))
        c.sample = edit::addSample(p, a.text("sample"));
    return a.has("params") ? edit::applyParams(c.instrument, a["params"]) : juce::Result::ok();
}

static void applyPluginArgs(Device& d, const Args& a) {
    if (! d.isPlugin())
        return;
    a.update("pluginId", d.pluginId);
    a.update("pluginName", d.pluginName);
    a.update("pluginState", d.pluginState);
}

void registerChannelCommands(CommandRegistry& r) {
    const auto channel = idParam("channel", "Channel id.").asRequired();
    const auto pluginId = stringParam("pluginId", "Identifier of a scanned plugin (type plugin).");
    const auto pluginName = stringParam("pluginName", "Display name of the plugin.");
    const auto pluginState = stringParam("pluginState", "Base64 state of the plugin.");
    const std::vector<Param> settings {
        stringParam("name", "Name."), colourParam(), numberParam("volume", "Linear gain.", 0, maxVolume),
        numberParam("pan", "-1 left to 1 right.", -1, 1), booleanParam("mute", "Silence the channel."),
        booleanParam("solo", "Silence all other channels."), idParam("mixerTrack", "Mixer track that receives the channel."),
        stringParam("sample", "Audio file for a sampler: absolute path, or factory:<name>."),
        objectParam("params", "Instrument parameters by id.") };

    auto addParams = settings;
    addParams.insert(addParams.begin(), stringParam("instrument", "Instrument type.").oneOf(instrumentTypes()).asRequired());
    addParams.insert(addParams.end(), { pluginId, pluginName, pluginState });
    r.add({ "channel.add", "Add channel", "Adds an instrument channel.", addParams,
        [](Project& p, const Args& a, juce::var& out) {
            Channel c;
            c.id = p.newId();
            c.instrument = edit::makeDevice(p, a.text("instrument"));
            applyPluginArgs(c.instrument, a);
            c.colour = paletteColour((int) p.channels.size());
            c.mixerTrack = p.master().id;
            if (const auto result = applyChannelArgs(p, c, a); result.failed())
                return result;
            if (c.name.isEmpty()) {
                const auto* sample = p.findSample(c.sample);
                c.name = sample != nullptr ? sample->name : c.instrument.displayName();
            }
            out = makeArgs({ { "id", c.id }, { "device", c.instrument.id } });
            p.channels.push_back(std::move(c));
            return juce::Result::ok();
        } });

    auto setParams = settings;
    setParams.insert(setParams.begin(), channel);
    r.add({ "channel.set", "Change channel", "Changes a channel's settings or instrument parameters.", setParams,
        [](Project& p, const Args& a, juce::var&) {
            auto* c = findById(p.channels, a.id("channel"));
            return c == nullptr ? edit::missing("channel", a.id("channel")) : applyChannelArgs(p, *c, a);
        } });

    r.add({ "channel.setInstrument", "Replace instrument", "Replaces a channel's instrument and keeps its notes.", {
        channel, stringParam("instrument", "Instrument type.").oneOf(instrumentTypes()).asRequired(), pluginId, pluginName, pluginState },
        [](Project& p, const Args& a, juce::var& out) {
            auto* c = findById(p.channels, a.id("channel"));
            if (c == nullptr)
                return edit::missing("channel", a.id("channel"));
            edit::removeAutomationsOf(p, { c->instrument.id });
            c->instrument = edit::makeDevice(p, a.text("instrument"));
            applyPluginArgs(c->instrument, a);
            out = makeArgs({ { "device", c->instrument.id } });
            return juce::Result::ok();
        } });

    r.add({ "channel.remove", "Delete channel", "Deletes a channel, its notes and its automation.", { channel },
        [](Project& p, const Args& a, juce::var&) {
            const auto id = a.id("channel");
            const auto* c = p.findChannel(id);
            if (c == nullptr)
                return edit::missing("channel", id);
            edit::removeAutomationsOf(p, { id, c->instrument.id });
            for (auto& pattern : p.patterns)
                pattern.notes.erase(id);
            std::erase_if(p.channels, [&](const Channel& x) { return x.id == id; });
            return juce::Result::ok();
        } });

    r.add({ "channel.duplicate", "Duplicate channel", "Copies a channel, optionally with its notes in every pattern.", {
        channel, booleanParam("withNotes", "Copy the notes as well.") },
        [](Project& p, const Args& a, juce::var& out) {
            const auto id = a.id("channel");
            const auto found = std::find_if(p.channels.begin(), p.channels.end(), [&](const Channel& c) { return c.id == id; });
            if (found == p.channels.end())
                return edit::missing("channel", id);
            auto copy = *found;
            copy.id = p.newId();
            copy.instrument.id = p.newId();
            copy.name << " copy";
            copy.solo = false;
            if (a.flag("withNotes"))
                for (auto& pattern : p.patterns) {
                    auto notes = pattern.notesFor(id);
                    for (auto& n : notes)
                        n.id = p.newId();
                    if (! notes.empty())
                        pattern.notes[copy.id] = std::move(notes);
                }
            out = makeArgs({ { "id", copy.id }, { "device", copy.instrument.id } });
            p.channels.insert(found + 1, std::move(copy));
            return juce::Result::ok();
        } });

    r.add({ "channel.move", "Move channel", "Moves a channel to another position in the rack.", {
        channel, integerParam("index", "New position from 0.", 0, 100000).asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            const auto id = a.id("channel");
            const auto found = std::find_if(p.channels.begin(), p.channels.end(), [&](const Channel& c) { return c.id == id; });
            if (found == p.channels.end())
                return edit::missing("channel", id);
            auto moved = std::move(*found);
            p.channels.erase(found);
            p.channels.insert(p.channels.begin() + std::min(a.integer("index"), (int) p.channels.size()), std::move(moved));
            return juce::Result::ok();
        } });

    r.add({ "device.set", "Change parameter", "Changes parameters of an instrument or effect, or switches it on or off.", {
        idParam("device", "Device id.").asRequired(), objectParam("params", "Parameter values by id."),
        booleanParam("enabled", "Bypasses an effect when false."), pluginState,
        idParam("sidechain", "Compressors: the mixer track whose level it follows, for example a kick that ducks a bass; 0 for its own.") },
        [](Project& p, const Args& a, juce::var&) {
            auto* d = edit::findDevice(p, a.id("device"));
            if (d == nullptr)
                return edit::missing("device", a.id("device"));
            a.update("enabled", d->enabled);
            applyPluginArgs(*d, a);
            if (a.has("sidechain")) {
                const auto source = a.id("sidechain");
                d->sidechain = 0;
                if (source != 0) {
                    if (! d->hasSidechain())
                        return juce::Result::fail("Only compressors can listen to another track");
                    if (p.findMixerTrack(source) == nullptr)
                        return edit::missing("mixer track", source);
                    for (const auto& t : p.mixer)
                        if (findById(t.effects, d->id) != nullptr && edit::createsFeedback(p, source, t.id))
                            return juce::Result::fail("That track depends on this one, so the compressor cannot listen to it");
                    d->sidechain = source;
                }
            }
            return a.has("params") ? edit::applyParams(*d, a["params"]) : juce::Result::ok();
        } });
}

} // namespace sonarium
