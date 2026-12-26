#include "project/ProjectSerializer.h"

#include "commands/Commands.h"
#include "commands/Notation.h"
#include "core/Scales.h"
#include "vocals/VocalEngine.h"

#include <algorithm>
#include <set>

namespace sonarium::ProjectSerializer {

using juce::var;

namespace {

const char* const clipKinds[] = { "pattern", "audio", "automation" };

template <typename T, typename Fn>
var listOf(const std::vector<T>& items, Fn&& convert) {
    juce::Array<var> list;
    for (const auto& item : items)
        list.add(convert(item));
    return list;
}

template <typename T, typename Fn>
void readList(const var& source, std::vector<T>& target, Fn&& convert) {
    if (const auto* list = source.getArray())
        for (const auto& item : *list)
            target.push_back(convert(Args(item)));
}

int tickFrom(const Args& a, const char* name, int fallback = 0) { return juce::jlimit(0, maxTick, a.integer(name, fallback)); }

var deviceToVar(const Device& d) {
    auto v = makeArgs({ { "id", d.id }, { "type", d.type }, { "enabled", d.enabled } });
    auto* object = v.getDynamicObject();
    if (const auto* type = findDeviceType(d.type)) {
        auto* params = new juce::DynamicObject();
        object->setProperty("params", var(params));
        for (size_t i = 0; i < type->params.size(); ++i)
            params->setProperty(type->params[i].id, d.params[i]);
    }
    if (d.sidechain != 0)
        object->setProperty("sidechain", d.sidechain);
    if (d.isPlugin()) {
        object->setProperty("pluginId", d.pluginId);
        object->setProperty("pluginName", d.pluginName);
        object->setProperty("pluginState", d.pluginState);
    }
    return v;
}

Device deviceFromVar(const Args& a) {
    Device d;
    d.id = a.id("id");
    d.type = a.text("type");
    d.enabled = a.flag("enabled", true);
    d.sidechain = a.id("sidechain");
    if (d.isPlugin()) {
        d.pluginId = a.text("pluginId");
        d.pluginName = a.text("pluginName");
        d.pluginState = a.text("pluginState");
    }
    if (const auto* type = findDeviceType(d.type)) {
        d.params = type->defaults(); // parameters added since the file was written keep their default
        for (size_t i = 0; i < type->params.size(); ++i)
            if (const auto& value = a["params"][juce::Identifier(type->params[i].id)]; ! value.isVoid())
                d.params[i] = type->params[i].constrain((float) (double) value);
    }
    return d;
}

var notesToVar(const NoteList& notes) {
    return listOf(notes, [](const Note& n) {
        return makeArgs({ { "id", n.id }, { "start", n.start }, { "length", n.length }, { "key", n.key }, { "velocity", n.velocity } });
    });
}

Note noteFromVar(const Args& a) {
    return { a.id("id"), a.integer("start"), a.integer("length", ticksPerStep),
             juce::jlimit(0, 127, a.integer("key", 60)), juce::jlimit(0.0f, 1.0f, a.number("velocity", 0.8f)) };
}

var patternToVar(const Pattern& p) {
    juce::Array<var> parts;
    for (const auto& [channel, notes] : p.notes)
        parts.add(makeArgs({ { "channel", channel }, { "notes", notesToVar(*notes) } }));
    return makeArgs({ { "id", p.id }, { "name", p.name }, { "colour", colourToText(p.colour) }, { "steps", p.steps }, { "parts", parts } });
}

Pattern patternFromVar(const Args& a) {
    Pattern p;
    p.id = a.id("id");
    p.name = a.text("name");
    p.colour = colourFromText(a.text("colour"), 0xff4a90c0);
    p.steps = juce::jlimit(1, maxPatternSteps, a.integer("steps", 16));
    for (const auto& item : a.list("parts")) {
        const Args part(item);
        NoteList notes;
        readList(part["notes"], notes, noteFromVar);
        edit::sortNotes(notes);
        if (! notes.empty())
            p.notes[part.id("channel")] = std::move(notes);
    }
    return p;
}

var clipToVar(const Clip& c) {
    auto v = makeArgs({ { "id", c.id }, { "kind", clipKinds[(int) c.kind] }, { "track", c.track }, { "source", c.source },
                        { "start", c.start }, { "length", c.length }, { "mute", c.mute } });
    auto* o = v.getDynamicObject();
    if (c.kind == ClipKind::audio) {
        o->setProperty("audioOffset", c.audioOffset);
        o->setProperty("gain", c.gain);
        const Clip plain; // the rest is rare and left out while it has no effect
        if (c.speed != plain.speed) o->setProperty("speed", c.speed);
        if (c.tempo != plain.tempo) o->setProperty("tempo", c.tempo);
        if (! juce::exactlyEqual(c.pitch, plain.pitch)) o->setProperty("pitch", c.pitch);
        if (c.keepPitch != plain.keepPitch) o->setProperty("keepPitch", c.keepPitch);
        if (c.reverse) o->setProperty("reverse", true);
        if (c.fadeIn > 0) o->setProperty("fadeIn", c.fadeIn);
        if (c.fadeOut > 0) o->setProperty("fadeOut", c.fadeOut);
    } else {
        o->setProperty("offset", c.offset);
    }
    return v;
}

Clip clipFromVar(const Args& a) {
    Clip c;
    c.id = a.id("id");
    const auto kind = a.text("kind");
    c.kind = kind == clipKinds[1] ? ClipKind::audio : kind == clipKinds[2] ? ClipKind::automation : ClipKind::pattern;
    c.track = a.id("track");
    c.source = a.id("source");
    c.start = tickFrom(a, "start");
    c.length = std::max(1, tickFrom(a, "length", ticksPerBeat));
    a.update("mute", c.mute);
    if (c.kind != ClipKind::audio) {
        c.offset = tickFrom(a, "offset");
        return c;
    }
    a.update("audioOffset", c.audioOffset);
    a.update("gain", c.gain);
    a.update("speed", c.speed);
    a.update("tempo", c.tempo);
    a.update("pitch", c.pitch);
    a.update("keepPitch", c.keepPitch);
    a.update("reverse", c.reverse);
    c.audioOffset = std::max(0.0, c.audioOffset);
    c.gain = std::clamp(c.gain, 0.0f, 4.0f);
    c.speed = std::clamp(c.speed, minClipSpeed, maxClipSpeed);
    c.tempo = std::clamp(c.tempo, 0.0, 999.0);
    c.pitch = std::clamp(c.pitch, -24.0f, 24.0f);
    c.fadeIn = std::clamp(a.integer("fadeIn"), 0, c.length);
    c.fadeOut = std::clamp(a.integer("fadeOut"), 0, c.length - c.fadeIn);
    return c;
}

Automation automationFromVar(const Args& a) {
    Automation x;
    x.id = a.id("id");
    x.name = a.text("name");
    x.colour = colourFromText(a.text("colour"), 0xff4a90c0);
    x.target = a.id("target");
    x.param = a.text("param");
    std::vector<AutomationPoint> points;
    readList(a["points"], points, [](const Args& p) {
        return AutomationPoint { tickFrom(p, "tick"), juce::jlimit(0.0f, 1.0f, p.number("value")), juce::jlimit(-1.0f, 1.0f, p.number("curve")) };
    });
    std::stable_sort(points.begin(), points.end(), [](const auto& l, const auto& r) { return l.tick < r.tick; });
    x.points = std::move(points);
    return x;
}

var vocalToVar(const VocalTrack& v) {
    return makeArgs({ { "id", v.id }, { "name", v.name }, { "engine", v.engine }, { "voice", v.voice }, { "delivery", deliveryNames()[(int) v.delivery] },
                      { "transpose", v.transpose }, { "track", v.track }, { "phrases", listOf(*v.phrases, [](const VocalPhrase& x) {
        auto phrase = makeArgs({ { "id", x.id }, { "start", x.start }, { "expression", x.expression }, { "seed", x.seed },
                                 { "syllables", listOf(x.syllables, [](const Syllable& s) {
            auto y = makeArgs({ { "text", s.text }, { "start", s.start }, { "length", s.length }, { "key", s.key } });
            if (s.joined) y.getDynamicObject()->setProperty("joined", true);
            if (s.phonemes.isNotEmpty()) y.getDynamicObject()->setProperty("phonemes", s.phonemes);
            return y;
        }) } });
        if (x.clip != 0)
            phrase.getDynamicObject()->setProperty("take", makeArgs({ { "clip", x.clip }, { "made", x.take }, { "start", x.takeStart }, { "length", x.takeLength } }));
        return phrase;
    }) } });
}

VocalTrack vocalFromVar(const Args& a) {
    VocalTrack v;
    v.id = a.id("id");
    v.name = a.text("name");
    v.engine = a.text("engine");
    v.voice = a.text("voice");
    v.delivery = (VocalDelivery) std::max(0, deliveryNames().indexOf(a.text("delivery")));
    v.transpose = std::clamp(a.integer("transpose"), -24, 24);
    v.track = a.id("track");
    std::vector<VocalPhrase> phrases;
    readList(a["phrases"], phrases, [](const Args& x) {
        VocalPhrase phrase;
        phrase.id = x.id("id");
        phrase.start = std::min(tickFrom(x, "start"), maxPhraseStart);
        phrase.expression = std::clamp(x.number("expression", 0.5f), 0.0f, 1.0f);
        phrase.seed = std::max(0, x.integer("seed", 1));
        readList(x["syllables"], phrase.syllables, [](const Args& s) {
            return Syllable { s.text("text"), s.flag("joined"), std::clamp(s.integer("start"), 0, maxPatternTicks), std::clamp(s.integer("length", ticksPerStep), 1, maxPatternTicks),
                              std::clamp(s.integer("key", 60), 0, 127), s.text("phonemes") };
        });
        const Args take(x["take"]);
        phrase.clip = take.id("clip");
        if (phrase.clip != 0) {
            phrase.take = take.text("made");
            phrase.takeStart = std::clamp(take.integer("start"), -maxTick, maxTick);
            phrase.takeLength = tickFrom(take, "length");
        }
        return phrase;
    });
    v.phrases = std::move(phrases);
    return v;
}

/** Upgrades older documents one version at a time: add `if (version < 2) { ... }` and so on.
    Version 1 is the first, so there is nothing to upgrade yet. */
juce::Result migrate(var& document, int version) {
    juce::ignoreUnused(document);
    return version >= 1 ? juce::Result::ok() : juce::Result::fail("Unsupported project version " + juce::String(version));
}

/** Ensures ids are unique and references resolve, whatever the file contained. */
void repair(Project& p) {
    std::set<Id> seen;
    int highest = 0;
    constexpr Id maxId = 1 << 30; // far from overflowing
    const auto notice = [&](Id id) { if (id < maxId) highest = std::max(highest, id); };
    const auto noticeAll = [&](const auto& items) { for (const auto& item : items) notice(item.id); };
    const auto claim = [&](Id id) { return id > 0 && id < maxId && seen.insert(id).second; };
    const auto keepUnique = [&](auto& items) { std::erase_if(items, [&](const auto& item) { return ! claim(item.id); }); };

    std::erase_if(p.channels, [](const Channel& c) { return findDeviceType(c.instrument.type) == nullptr && ! c.instrument.isPlugin(); });
    // Every id counts before the first new one is given out
    noticeAll(p.mixer);
    noticeAll(p.samples);
    noticeAll(p.channels);
    noticeAll(p.patterns);
    noticeAll(p.tracks);
    noticeAll(p.automations);
    noticeAll(*p.clips);
    noticeAll(p.markers);
    noticeAll(p.vocals);
    for (const auto& v : p.vocals)
        noticeAll(*v.phrases);
    for (const auto& c : p.channels)
        notice(c.instrument.id);
    for (const auto& t : p.mixer)
        noticeAll(t.effects);
    for (const auto& pattern : p.patterns)
        for (const auto& [channel, notes] : pattern.notes)
            noticeAll(*notes);
    p.nextId = std::clamp(p.nextId, highest + 1, maxId);

    keepUnique(p.mixer);
    keepUnique(p.samples);
    keepUnique(p.channels);
    keepUnique(p.patterns);
    keepUnique(p.tracks);
    keepUnique(p.automations);
    keepUnique(p.clips.edit());
    keepUnique(p.markers);
    keepUnique(p.vocals);
    for (auto& v : p.vocals) {
        auto& phrases = v.phrases.edit();
        keepUnique(phrases);
        for (auto& x : phrases) { // in order, one at a time, beginning with the first
            auto& list = x.syllables;
            std::stable_sort(list.begin(), list.end(), [](const Syllable& a, const Syllable& b) { return a.start < b.start; });
            list.erase(std::unique(list.begin(), list.end(), [](const Syllable& a, const Syllable& b) { return a.start == b.start; }), list.end());
            if (list.size() > (size_t) maxSyllables)
                list.resize((size_t) maxSyllables);
            const int first = list.empty() ? 0 : list.front().start;
            for (size_t i = 0; i < list.size(); ++i) {
                list[i].start -= first;
                if (i > 0)
                    list[i - 1].length = std::min(list[i - 1].length, list[i].start - list[i - 1].start);
            }
            if (! list.empty())
                list.front().joined = false;
        }
        std::erase_if(phrases, [](const VocalPhrase& x) { return x.syllables.empty(); });
        std::stable_sort(phrases.begin(), phrases.end(), [](const VocalPhrase& a, const VocalPhrase& b) { return a.start < b.start; });
    }
    std::stable_sort(p.markers.begin(), p.markers.end(), [](const Marker& a, const Marker& b) { return a.tick < b.tick; });
    if (p.mixer.empty())
        p.mixer.push_back({ p.newId(), "Master", 0xff4a90c0, 1.0f, 0.0f, false, false, 0, {} });
    if (p.patterns.empty()) {
        p.patterns.emplace_back();
        p.patterns.back().id = p.newId();
        p.patterns.back().name = "Pattern 1";
        p.patterns.back().colour = paletteColour(0);
    }
    if (p.tracks.empty())
        p.tracks.push_back({ p.newId(), "Track 1", paletteColour(0), false, false, 0 });

    std::vector<Id*> reassign;
    for (auto& c : p.channels)
        if (! claim(c.instrument.id))
            reassign.push_back(&c.instrument.id);
    for (auto& t : p.mixer)
        for (auto& e : t.effects)
            if (! claim(e.id))
                reassign.push_back(&e.id);
    for (auto& pattern : p.patterns) {
        std::erase_if(pattern.notes, [&](const auto& entry) { return p.findChannel(entry.first) == nullptr; });
        for (auto& [channel, notes] : pattern.notes)
            if (std::any_of(notes->begin(), notes->end(), [&](const Note& n) { return ! claim(n.id); })) {
                for (auto& n : notes.edit())
                    n.id = 0; // renumbered below
            }
    }
    for (auto* id : reassign)
        *id = p.newId();
    for (auto& pattern : p.patterns)
        for (auto& [channel, notes] : pattern.notes)
            if (notes->front().id == 0)
                for (auto& n : notes.edit())
                    n.id = p.newId();

    const auto master = p.master().id;
    p.mixer.front().output = 0;
    p.mixer.front().sends.clear();
    // Sends are put back one by one, so that a loop can be told apart
    std::vector<std::vector<Send>> sends;
    std::vector<std::pair<Id, Id>> listeners; // effects and the tracks they listen to, likewise
    for (auto& t : p.mixer) {
        sends.push_back(std::exchange(t.sends, {}));
        for (auto& e : t.effects)
            if (const auto source = std::exchange(e.sidechain, 0); source != 0 && e.hasSidechain() && p.findMixerTrack(source) != nullptr)
                listeners.emplace_back(e.id, source);
    }
    for (size_t i = 1; i < p.mixer.size(); ++i) {
        auto& t = p.mixer[i];
        if (p.findMixerTrack(t.output) == nullptr || edit::createsFeedback(p, t.id, t.output))
            t.output = master;
    }
    for (size_t i = 0; i < p.mixer.size(); ++i)
        for (const auto& s : sends[i]) {
            auto& own = p.mixer[i].sends;
            if (p.findMixerTrack(s.target) != nullptr && ! edit::createsFeedback(p, p.mixer[i].id, s.target)
                && std::none_of(own.begin(), own.end(), [&](const Send& x) { return x.target == s.target; }))
                own.push_back(s);
        }
    for (const auto& [effect, source] : listeners)
        for (auto& t : p.mixer)
            if (auto* e = findById(t.effects, effect); e != nullptr && ! edit::createsFeedback(p, source, t.id))
                e->sidechain = source;
    for (auto& c : p.channels) {
        if (p.findMixerTrack(c.mixerTrack) == nullptr)
            c.mixerTrack = master;
        if (p.findSample(c.sample) == nullptr)
            c.sample = 0;
    }
    for (auto& t : p.tracks)
        if (p.findMixerTrack(t.mixerTrack) == nullptr)
            t.mixerTrack = master;
    std::erase_if(p.automations, [&](const Automation& a) { return a.points->empty() || p.findParam(a.target, a.param) == nullptr; });
    std::vector<ControllerLink> links;
    for (auto& link : p.controllers)
        if (p.findParam(link.target, link.param) != nullptr
            && std::none_of(links.begin(), links.end(), [&](const ControllerLink& x) { return x.target == link.target && x.param == link.param; }))
            links.push_back(std::move(link));
    p.controllers = std::move(links);
    std::erase_if(p.clips.edit(), [&](const Clip& c) {
        return p.findTrack(c.track) == nullptr
            || (c.kind == ClipKind::pattern && p.findPattern(c.source) == nullptr)
            || (c.kind == ClipKind::audio && p.findSample(c.source) == nullptr)
            || (c.kind == ClipKind::automation && p.findAutomation(c.source) == nullptr);
    });
    edit::forgetLostTakes(p);
    edit::sortClips(p);
}

} // namespace

var toVar(const Project& p) {
    const auto channels = listOf(p.channels, [](const Channel& c) {
        auto x = makeArgs({ { "id", c.id }, { "name", c.name }, { "colour", colourToText(c.colour) }, { "volume", c.volume }, { "pan", c.pan }, { "pitch", c.pitch },
                          { "mute", c.mute }, { "solo", c.solo }, { "mixerTrack", c.mixerTrack }, { "sample", c.sample },
                          { "instrument", deviceToVar(c.instrument) } });
        if (c.cutGroup != 0)
            x.getDynamicObject()->setProperty("cutGroup", c.cutGroup);
        return x;
    });
    const auto mixer = listOf(p.mixer, [](const MixerTrack& t) {
        return makeArgs({ { "id", t.id }, { "name", t.name }, { "colour", colourToText(t.colour) }, { "volume", t.volume }, { "pan", t.pan },
                          { "mute", t.mute }, { "solo", t.solo }, { "output", t.output },
                          { "sends", listOf(t.sends, [](const Send& s) { return makeArgs({ { "target", s.target }, { "amount", s.amount } }); }) }, { "effects", listOf(t.effects, deviceToVar) } });
    });
    const auto automations = listOf(p.automations, [](const Automation& a) {
        return makeArgs({ { "id", a.id }, { "name", a.name }, { "colour", colourToText(a.colour) }, { "target", a.target }, { "param", a.param },
                          { "points", listOf(*a.points, [](const AutomationPoint& x) {
                              return makeArgs({ { "tick", x.tick }, { "value", x.value }, { "curve", x.curve } });
                          }) } });
    });
    const auto document = makeArgs({
        { "format", "sonarium-project" }, { "version", currentVersion }, { "app", SONARIUM_VERSION },
        { "title", p.title }, { "author", p.author }, { "bpm", p.bpm }, { "beatsPerBar", p.beatsPerBar }, { "ticksPerBeat", ticksPerBeat },
        { "swing", p.swing }, { "loop", makeArgs({ { "enabled", p.loopEnabled }, { "start", p.loopStart }, { "end", p.loopEnd } }) },
        { "nextId", p.nextId },
        { "samples", listOf(p.samples, [](const Sample& s) { return makeArgs({ { "id", s.id }, { "name", s.name }, { "path", s.path } }); }) },
        { "channels", channels }, { "patterns", listOf(p.patterns, patternToVar) }, { "mixer", mixer },
        { "tracks", listOf(p.tracks, [](const PlaylistTrack& t) {
            return makeArgs({ { "id", t.id }, { "name", t.name }, { "colour", colourToText(t.colour) }, { "mute", t.mute }, { "solo", t.solo },
                              { "mixerTrack", t.mixerTrack } });
        }) },
        { "automations", automations }, { "clips", listOf(*p.clips, clipToVar) },
        { "markers", listOf(p.markers, [](const Marker& m) { return makeArgs({ { "id", m.id }, { "tick", m.tick }, { "name", m.name } }); }) } });
    if (p.key != 0 || p.scale.isNotEmpty()) {
        document.getDynamicObject()->setProperty("key", keyName(p.key).dropLastCharacters(1));
        document.getDynamicObject()->setProperty("scale", p.scale);
    }
    if (! p.controllers.empty())
        document.getDynamicObject()->setProperty("controllers", listOf(p.controllers, [](const ControllerLink& c) {
            return makeArgs({ { "channel", c.channel }, { "controller", c.controller }, { "target", c.target }, { "param", c.param } });
        }));
    if (! p.vocals.empty())
        document.getDynamicObject()->setProperty("vocals", listOf(p.vocals, vocalToVar));
    return document;
}

juce::Result fromVar(const var& source, Project& result) {
    if (source["format"].toString() != "sonarium-project")
        return juce::Result::fail("This is not a Sonarium project");
    const int version = source["version"];
    if (version > currentVersion)
        return juce::Result::fail("This project was saved by a newer version of Sonarium");
    auto document = source;
    if (const auto migrated = migrate(document, version); migrated.failed())
        return migrated;

    const Args a(document);
    Project p;
    a.update("title", p.title);
    a.update("author", p.author);
    p.bpm = juce::jlimit(20.0, 400.0, a.real("bpm", 120.0));
    p.beatsPerBar = juce::jlimit(1, 16, a.integer("beatsPerBar", 4));
    p.swing = juce::jlimit(0.0f, 1.0f, a.number("swing"));
    p.key = std::max(0, Notation::pitchClass(a.text("key")));
    if (const auto* scale = findScale(a.text("scale")); scale != nullptr && scale != &scaleTypes().front())
        p.scale = scale->name;
    const Args loop(a["loop"]);
    p.loopStart = tickFrom(loop, "start");
    p.loopEnd = tickFrom(loop, "end");
    p.loopEnabled = loop.flag("enabled") && p.loopEnd - p.loopStart >= ticksPerStep;
    p.nextId = std::max(1, a.integer("nextId", 1));

    readList(a["samples"], p.samples, [](const Args& x) { return Sample { x.id("id"), x.text("name"), x.text("path") }; });
    readList(a["channels"], p.channels, [](const Args& x) {
        Channel c;
        c.id = x.id("id");
        c.name = x.text("name");
        c.colour = colourFromText(x.text("colour"), 0xff4a90c0);
        c.volume = volumeSpec().constrain(x.number("volume", 0.8f));
        c.pan = panSpec().constrain(x.number("pan"));
        c.pitch = pitchSpec().constrain(x.number("pitch"));
        c.mute = x.flag("mute");
        c.solo = x.flag("solo");
        c.cutGroup = std::clamp(x.integer("cutGroup", 0), 0, maxCutGroup);
        c.mixerTrack = x.id("mixerTrack");
        c.sample = x.id("sample");
        c.instrument = deviceFromVar(Args(x["instrument"]));
        return c;
    });
    readList(a["patterns"], p.patterns, patternFromVar);
    readList(a["mixer"], p.mixer, [](const Args& x) {
        MixerTrack t;
        t.id = x.id("id");
        t.name = x.text("name");
        t.colour = colourFromText(x.text("colour"), 0xff4a90c0);
        t.volume = volumeSpec().constrain(x.number("volume", 0.8f));
        t.pan = panSpec().constrain(x.number("pan"));
        t.mute = x.flag("mute");
        t.solo = x.flag("solo");
        t.output = x.id("output");
        readList(x["sends"], t.sends, [](const Args& s) { return Send { s.id("target"), volumeSpec().constrain(s.number("amount", 0.5f)) }; });
        readList(x["effects"], t.effects, deviceFromVar);
        std::erase_if(t.effects, [](const Device& d) { return findDeviceType(d.type) == nullptr && ! d.isPlugin(); });
        if (t.effects.size() > (size_t) maxEffects)
            t.effects.resize((size_t) maxEffects);
        return t;
    });
    readList(a["tracks"], p.tracks, [](const Args& x) {
        PlaylistTrack t { x.id("id"), x.text("name"), 0, x.flag("mute"), x.flag("solo"), x.id("mixerTrack") };
        t.colour = colourFromText(x.text("colour"), 0xff4a90c0);
        return t;
    });
    readList(a["automations"], p.automations, automationFromVar);
    readList(a["clips"], p.clips.edit(), clipFromVar);
    readList(a["markers"], p.markers, [](const Args& x) { return Marker { x.id("id"), tickFrom(x, "tick"), x.text("name") }; });
    readList(a["controllers"], p.controllers, [](const Args& x) {
        return ControllerLink { juce::jlimit(1, 16, x.integer("channel", 1)), juce::jlimit(0, 127, x.integer("controller")), x.id("target"), x.text("param") };
    });
    readList(a["vocals"], p.vocals, vocalFromVar);
    repair(p);
    result = std::move(p);
    return juce::Result::ok();
}

juce::String toJson(const Project& p) {
    return juce::JSON::toString(toVar(p), juce::JSON::FormatOptions().withSpacing(juce::JSON::Spacing::singleLine).withMaxDecimalPlaces(12));
}

juce::Result fromJson(const juce::String& text, Project& result) {
    var document;
    if (const auto parsed = juce::JSON::parse(text, document); parsed.failed())
        return juce::Result::fail("The project file is damaged: " + parsed.getErrorMessage());
    return fromVar(document, result);
}

} // namespace sonarium::ProjectSerializer
