#include "commands/Commands.h"
#include "commands/NoteTools.h"

#include <algorithm>
#include <set>

namespace sonarium {


static Pattern* findPattern(Project& p, const Args& a) { return findById(p.patterns, a.id("pattern")); }

/** Finds the note list named by "pattern" and "channel" and applies `change`, keeping it sorted. */
static juce::Result editNotes(Project& p, const Args& a, const std::function<juce::Result(NoteList&)>& change) {
    auto* pattern = findPattern(p, a);
    if (pattern == nullptr)
        return edit::missing("pattern", a.id("pattern"));
    const auto channel = a.id("channel");
    if (p.findChannel(channel) == nullptr)
        return edit::missing("channel", channel);
    auto notes = pattern->notesFor(channel);
    if (const auto result = change(notes); result.failed())
        return result;
    edit::sortNotes(notes);
    if (notes.empty())
        pattern->notes.erase(channel);
    else if (notes != pattern->notesFor(channel))
        pattern->notes[channel] = std::move(notes);
    return juce::Result::ok();
}

static void readNote(const Args& a, Note& n) {
    a.update("start", n.start);
    a.update("length", n.length);
    a.update("key", n.key);
    a.update("velocity", n.velocity);
}

static std::set<Id> idSet(const Args& a, const char* name) {
    const auto ids = a.ids(name);
    return { ids.begin(), ids.end() };
}

void registerPatternCommands(CommandRegistry& r) {
    const auto pattern = idParam("pattern", "Pattern id.").asRequired();
    const auto channel = idParam("channel", "Channel id.").asRequired();
    const auto name = stringParam("name", "Name.");
    const auto steps = integerParam("steps", "Length in 1/16 steps. Longer notes extend the loop.", 1, maxPatternSteps);
    const auto start = integerParam("start", "Start in ticks from the pattern start.", 0, maxPatternTicks);
    const auto length = integerParam("length", "Length in ticks.", 1, maxPatternTicks);
    const auto key = integerParam("key", "MIDI key; 60 is C5.", 0, 127);
    const auto velocity = numberParam("velocity", "Loudness.", 0, 1);

    r.add({ "pattern.add", "Add pattern", "Adds an empty pattern.", { name, colourParam(), steps },
        [](Project& p, const Args& a, juce::var& out) {
            Pattern x;
            x.id = p.newId();
            x.name = a.text("name", "Pattern " + juce::String((int) p.patterns.size() + 1));
            x.colour = paletteColour((int) p.patterns.size());
            a.updateColour(x.colour);
            x.steps = a.integer("steps", p.beatsPerBar * stepsPerBeat);
            out = makeArgs({ { "id", x.id } });
            p.patterns.push_back(std::move(x));
            return juce::Result::ok();
        } });

    r.add({ "pattern.set", "Change pattern", "Renames, recolours or resizes a pattern.", { pattern, name, colourParam(), steps },
        [](Project& p, const Args& a, juce::var&) {
            auto* x = findPattern(p, a);
            if (x == nullptr)
                return edit::missing("pattern", a.id("pattern"));
            a.update("name", x->name);
            a.updateColour(x->colour);
            a.update("steps", x->steps);
            return juce::Result::ok();
        } });

    r.add({ "pattern.duplicate", "Duplicate pattern", "Copies a pattern with its notes.", { pattern, name },
        [](Project& p, const Args& a, juce::var& out) {
            const auto id = a.id("pattern");
            const auto found = std::find_if(p.patterns.begin(), p.patterns.end(), [&](const Pattern& x) { return x.id == id; });
            if (found == p.patterns.end())
                return edit::missing("pattern", id);
            auto copy = *found;
            copy.id = p.newId();
            copy.name = a.text("name", found->name + " copy");
            copy.colour = paletteColour((int) p.patterns.size());
            for (auto& [c, notes] : copy.notes)
                for (auto& n : notes.edit())
                    n.id = p.newId();
            out = makeArgs({ { "id", copy.id } });
            p.patterns.insert(found + 1, std::move(copy));
            return juce::Result::ok();
        } });

    r.add({ "pattern.move", "Move pattern", "Moves a pattern to another position in the list.", {
        pattern, integerParam("index", "New position from 0.", 0, 100000).asRequired() },
        [](Project& p, const Args& a, juce::var&) { return edit::moveTo(p.patterns, a.id("pattern"), a.integer("index"), "pattern"); } });

    r.add({ "pattern.remove", "Delete pattern", "Deletes a pattern and its playlist clips.", { pattern },
        [](Project& p, const Args& a, juce::var&) {
            const auto id = a.id("pattern");
            if (p.findPattern(id) == nullptr)
                return edit::missing("pattern", id);
            if (p.patterns.size() == 1)
                return juce::Result::fail("A project needs at least one pattern");
            std::erase_if(p.patterns, [&](const Pattern& x) { return x.id == id; });
            std::erase_if(p.clips.edit(), [&](const Clip& c) { return c.kind == ClipKind::pattern && c.source == id; });
            return juce::Result::ok();
        } });

    r.add({ "notes.add", "Add notes", "Adds notes to a channel in a pattern and returns their ids.", { pattern, channel,
        listParam("notes", "Notes to add.", { start.asRequired(), length, key.asRequired(), velocity }).asRequired() },
        [](Project& p, const Args& a, juce::var& out) {
            std::vector<Id> ids;
            const auto result = editNotes(p, a, [&](NoteList& notes) {
                for (const auto& item : a.list("notes")) {
                    Note n;
                    n.id = p.newId();
                    readNote(Args(item), n);
                    ids.push_back(n.id);
                    notes.push_back(n);
                }
                return juce::Result::ok();
            });
            out = makeArgs({ { "ids", makeIdList(ids) } });
            return result;
        } });

    r.add({ "notes.set", "Edit notes", "Changes existing notes; omitted fields stay as they are.", { pattern, channel,
        listParam("notes", "Notes by id.", { idParam("id", "Note id.").asRequired(), start, length, key, velocity }).asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            return editNotes(p, a, [&](NoteList& notes) {
                std::map<Id, Note*> byId;
                for (auto& n : notes)
                    byId[n.id] = &n;
                for (const auto& item : a.list("notes")) {
                    const Args values(item);
                    const auto found = byId.find(values.id("id"));
                    if (found == byId.end())
                        return edit::missing("note", values.id("id"));
                    readNote(values, *found->second);
                }
                return juce::Result::ok();
            });
        } });

    r.add({ "notes.remove", "Delete notes", "Deletes notes; without ids, all notes of the channel in the pattern.", {
        pattern, channel, listParam("ids", "Note ids.") },
        [](Project& p, const Args& a, juce::var&) {
            return editNotes(p, a, [&](NoteList& notes) {
                const auto ids = idSet(a, "ids");
                std::erase_if(notes, [&](const Note& n) { return ! a.has("ids") || ids.contains(n.id); });
                return juce::Result::ok();
            });
        } });

    r.add({ "notes.quantize", "Quantize notes", "Moves note starts to the nearest grid line.", {
        pattern, channel, listParam("ids", "Notes to change; all when omitted."),
        integerParam("grid", "Grid in ticks.", 1, maxPatternTicks).asRequired(),
        numberParam("strength", "1 snaps fully.", 0, 1), booleanParam("lengths", "Also round the lengths.") },
        [](Project& p, const Args& a, juce::var&) {
            return editNotes(p, a, [&](NoteList& notes) {
                const auto ids = idSet(a, "ids");
                const int grid = a.integer("grid");
                const auto snap = [&](int value) {
                    return value + juce::roundToInt((float) ((value + grid / 2) / grid * grid - value) * a.number("strength", 1.0f));
                };
                for (auto& n : notes)
                    if (! a.has("ids") || ids.contains(n.id)) {
                        n.start = snap(n.start);
                        if (a.flag("lengths"))
                            n.length = std::max(std::min(grid, n.length), snap(n.length));
                    }
                return juce::Result::ok();
            });
        } });

    r.add({ "notes.transform", "Transform notes", "Changes notes as a group: joins them (legato), plays them backwards (reverse), "
            "spreads chords (strum, arpeggiate), cuts them into grid steps (chop) or adds small variations (humanizeTiming, "
            "humanizeVelocity). Returns the ids of the notes afterwards.", {
        pattern, channel, stringParam("action", "What to do.").oneOf(NoteTools::actions()).asRequired(),
        listParam("ids", "Notes to change; all when omitted."), integerParam("grid", "Step in ticks, for chop and arpeggiate.", 1, maxPatternTicks),
        numberParam("amount", "Strength of strum and humanize.", 0, 1), integerParam("seed", "Start of the random numbers, for repeatable results.", 0, 1 << 30) },
        [](Project& p, const Args& a, juce::var& out) {
            std::vector<Id> after;
            const auto result = editNotes(p, a, [&](NoteList& notes) {
                const auto ids = idSet(a, "ids");
                NoteList chosen, rest;
                for (const auto& n : notes)
                    (! a.has("ids") || ids.contains(n.id) ? chosen : rest).push_back(n);
                if (chosen.empty())
                    return juce::Result::fail("There are no notes to change");
                NoteTools::Options options;
                a.update("grid", options.grid);
                a.update("amount", options.amount);
                a.update("seed", options.seed);
                if (const auto done = NoteTools::apply(a.text("action"), chosen, options); done.failed())
                    return done;
                for (auto& n : chosen) {
                    if (n.id == 0)
                        n.id = p.newId();
                    after.push_back(n.id);
                    rest.push_back(n);
                }
                notes = std::move(rest);
                return juce::Result::ok();
            });
            out = makeArgs({ { "ids", makeIdList(after) } });
            return result;
        } });

    r.add({ "step.set", "Edit steps", "Switches one step-sequencer step on or off. Steps are ordinary notes.", {
        pattern, channel, integerParam("step", "Step index from 0.", 0, maxPatternSteps - 1).asRequired(),
        booleanParam("on", "Whether the step plays.").asRequired(), key, velocity },
        [](Project& p, const Args& a, juce::var&) {
            return editNotes(p, a, [&](NoteList& notes) {
                const int from = a.integer("step") * ticksPerStep;
                const auto inStep = [&](const Note& n) { return n.start >= from && n.start < from + ticksPerStep; };
                if (! a.flag("on")) {
                    std::erase_if(notes, inStep);
                    return juce::Result::ok();
                }
                if (std::none_of(notes.begin(), notes.end(), inStep)) {
                    Note n;
                    n.id = p.newId();
                    n.start = from;
                    notes.push_back(n);
                }
                for (auto& n : notes)
                    if (inStep(n)) {
                        a.update("key", n.key);
                        a.update("velocity", n.velocity);
                    }
                return juce::Result::ok();
            });
        } });
}

} // namespace sonarium
