#include "commands/Commands.h"

#include <algorithm>

namespace sonarium {

void registerMixerCommands(CommandRegistry& r) {
    juce::StringArray effectTypes;
    for (const auto& t : deviceTypes())
        if (t.kind == DeviceType::Kind::effect)
            effectTypes.add(t.id);
    const auto builtInEffects = effectTypes;
    effectTypes.add("plugin");

    const auto track = idParam("track", "Mixer track id.").asRequired();

    const auto volume = numberParam("volume", "Linear gain.", 0, maxVolume), pan = numberParam("pan", "-1 left to 1 right.", -1, 1);
    const auto output = idParam("output", "Mixer track that receives this one.");
    r.add({ "mixer.add", "Add mixer track", "Adds a mixer track, routed to the master unless told otherwise. Returns its id, and those of its effects as effect1, effect2...", {
        stringParam("name", "Name."), colourParam(), volume, pan, output,
        listParam("effects", "Effects from first to last.", { stringParam("type", "Effect type.").oneOf(builtInEffects).asRequired(), objectParam("params", "Parameter values by id.") }) },
        [](Project& p, const Args& a, juce::var& out) {
            MixerTrack t;
            t.id = p.newId();
            t.name = a.text("name", "Insert " + juce::String((int) p.mixer.size()));
            t.colour = paletteColour((int) p.mixer.size() - 1);
            a.updateColour(t.colour);
            a.update("volume", t.volume);
            a.update("pan", t.pan);
            t.output = a.integer("output", p.master().id);
            if (p.findMixerTrack(t.output) == nullptr)
                return edit::missing("mixer track", t.output);
            const auto id = t.id;
            out = makeArgs({ { "id", id } });
            p.mixer.push_back(std::move(t));
            int number = 0;
            for (const auto& item : a.list("effects")) {
                const Args values(item);
                auto effect = edit::makeDevice(p, values.text("type"));
                if (const auto result = edit::applyParams(effect, values["params"]); result.failed())
                    return result;
                out.getDynamicObject()->setProperty("effect" + juce::String(++number), effect.id);
                if (const auto result = edit::insertEffect(p, id, std::move(effect), maxEffects); result.failed())
                    return result;
            }
            return juce::Result::ok();
        } });

    r.add({ "mixer.set", "Change mixer track", "Changes level, panning, routing or name of a mixer track.", {
        track, stringParam("name", "Name."), colourParam(), volume, pan, booleanParam("mute", "Silence the track."),
        booleanParam("solo", "Silence all other tracks."), output },
        [](Project& p, const Args& a, juce::var&) {
            auto* t = findById(p.mixer, a.id("track"));
            if (t == nullptr)
                return edit::missing("mixer track", a.id("track"));
            a.update("name", t->name);
            a.updateColour(t->colour);
            a.update("volume", t->volume);
            a.update("pan", t->pan);
            a.update("mute", t->mute);
            a.update("solo", t->solo);
            if (a.has("output")) {
                const auto output = a.id("output");
                if (t->id == p.master().id)
                    return juce::Result::fail("The master track always goes to the audio device");
                if (p.findMixerTrack(output) == nullptr)
                    return edit::missing("mixer track", output);
                if (edit::createsFeedback(p, t->id, output))
                    return juce::Result::fail("That routing would feed the track back into itself");
                t->output = output;
            }
            return juce::Result::ok();
        } });

    r.add({ "mixer.send", "Send to another track", "Sends a copy of a mixer track, taken behind its fader, to another track, for example a shared reverb.", {
        track, idParam("target", "Mixer track that receives the copy.").asRequired(),
        numberParam("amount", "Linear gain of the copy.", 0, maxVolume), booleanParam("remove", "Ends the send instead.") },
        [](Project& p, const Args& a, juce::var&) {
            auto* t = findById(p.mixer, a.id("track"));
            const auto target = a.id("target");
            if (t == nullptr)
                return edit::missing("mixer track", a.id("track"));
            const auto found = std::find_if(t->sends.begin(), t->sends.end(), [&](const Send& s) { return s.target == target; });
            if (a.flag("remove")) {
                if (found != t->sends.end())
                    t->sends.erase(found);
                edit::removeAutomationsIf(p, [&](const Automation& x) { return x.target == t->id && x.param == sendParam(target); });
                return juce::Result::ok();
            }
            if (found != t->sends.end()) {
                found->amount = a.number("amount", found->amount);
                return juce::Result::ok();
            }
            if (p.findMixerTrack(target) == nullptr)
                return edit::missing("mixer track", target);
            if (t->id == p.master().id)
                return juce::Result::fail("The master track always goes to the audio device");
            if (edit::createsFeedback(p, t->id, target))
                return juce::Result::fail("That send would feed the track back into itself");
            t->sends.push_back({ target, a.number("amount", 0.5f) });
            return juce::Result::ok();
        } });

    r.add({ "mixer.move", "Move mixer track", "Moves a mixer track to another position. The master stays first.", {
        track, integerParam("index", "New position from 1.", 1, 100000).asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            if (a.id("track") == p.master().id)
                return juce::Result::fail("The master track stays first");
            return edit::moveTo(p.mixer, a.id("track"), a.integer("index"), "mixer track");
        } });

    r.add({ "mixer.remove", "Delete mixer track", "Deletes a mixer track; whatever fed it goes to the master.", { track },
        [](Project& p, const Args& a, juce::var&) {
            const auto id = a.id("track");
            const auto master = p.master().id;
            const auto* t = p.findMixerTrack(id);
            if (t == nullptr)
                return edit::missing("mixer track", id);
            if (id == master)
                return juce::Result::fail("The master track cannot be deleted");
            std::vector<Id> targets { id };
            for (const auto& e : t->effects)
                targets.push_back(e.id);
            edit::removeAutomationsOf(p, targets);
            edit::removeAutomationsIf(p, [&](const Automation& x) { return x.param == sendParam(id); });
            std::erase_if(p.mixer, [&](const MixerTrack& x) { return x.id == id; });
            for (auto& x : p.mixer) {
                if (x.output == id)
                    x.output = master;
                std::erase_if(x.sends, [&](const Send& s) { return s.target == id; });
                for (auto& e : x.effects)
                    if (e.sidechain == id)
                        e.sidechain = 0;
            }
            for (auto& c : p.channels)
                if (c.mixerTrack == id)
                    c.mixerTrack = master;
            for (auto& x : p.tracks)
                if (x.mixerTrack == id)
                    x.mixerTrack = master;
            return juce::Result::ok();
        } });

    r.add({ "effect.add", "Add effect", "Adds an effect to a mixer track.", {
        track, stringParam("type", "Effect type.").oneOf(effectTypes).asRequired(),
        integerParam("index", "Slot position; the end when omitted.", 0, maxEffects - 1),
        objectParam("params", "Parameter values by id."), stringParam("pluginId", "Identifier of a scanned plugin (type plugin)."),
        stringParam("pluginName", "Display name of the plugin."), stringParam("pluginState", "Base64 state of the plugin.") },
        [](Project& p, const Args& a, juce::var& out) {
            auto effect = edit::makeDevice(p, a.text("type"));
            if (effect.isPlugin()) {
                a.update("pluginId", effect.pluginId);
                a.update("pluginName", effect.pluginName);
                a.update("pluginState", effect.pluginState);
            }
            if (const auto result = edit::applyParams(effect, a["params"]); result.failed())
                return result;
            out = makeArgs({ { "id", effect.id } });
            return edit::insertEffect(p, a.id("track"), std::move(effect), a.integer("index", maxEffects));
        } });

    r.add({ "effect.remove", "Remove effect", "Removes an effect and its automation.", { idParam("device", "Effect id.").asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            const auto id = a.id("device");
            for (auto& t : p.mixer)
                if (std::erase_if(t.effects, [&](const Device& d) { return d.id == id; }) > 0) {
                    edit::removeAutomationsOf(p, { id });
                    return juce::Result::ok();
                }
            return edit::missing("effect", id);
        } });

    const auto toTrack = idParam("track", "Mixer track to put it on; the same track when omitted.");
    r.add({ "effect.move", "Move effect", "Changes an effect's position, or moves it to another mixer track with its automation.", {
        idParam("device", "Effect id.").asRequired(), integerParam("index", "New position from 0; the end when omitted.", 0, maxEffects - 1), toTrack },
        [](Project& p, const Args& a, juce::var&) {
            for (auto& t : p.mixer) {
                const auto found = std::find_if(t.effects.begin(), t.effects.end(), [&](const Device& d) { return d.id == a.id("device"); });
                if (found == t.effects.end())
                    continue;
                auto moved = std::move(*found);
                t.effects.erase(found);
                return edit::insertEffect(p, a.integer("track", t.id), std::move(moved), a.integer("index", maxEffects));
            }
            return edit::missing("effect", a.id("device"));
        } });

    r.add({ "effect.duplicate", "Copy effect", "Copies an effect with its settings, to the same or another mixer track.", {
        idParam("device", "Effect id.").asRequired(), integerParam("index", "Position from 0; the end when omitted.", 0, maxEffects - 1), toTrack },
        [](Project& p, const Args& a, juce::var& out) {
            for (const auto& t : p.mixer)
                if (const auto* found = findById(t.effects, a.id("device"))) {
                    auto copy = *found;
                    copy.id = p.newId();
                    out = makeArgs({ { "id", copy.id } });
                    return edit::insertEffect(p, a.integer("track", t.id), std::move(copy), a.integer("index", maxEffects));
                }
            return edit::missing("effect", a.id("device"));
        } });
}

} // namespace sonarium
