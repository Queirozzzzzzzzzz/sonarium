#include "commands/NoteTools.h"

#include <algorithm>
#include <limits>

namespace sonarium {

namespace {

bool byStartAndKey(const Note& a, const Note& b) { return a.start != b.start ? a.start < b.start : a.key < b.key; }

/** Every note ends where the next one starts. */
void legato(NoteList& notes) {
    for (auto& n : notes) {
        const auto next = std::find_if(notes.begin(), notes.end(), [&](const Note& other) { return other.start > n.start; });
        if (next != notes.end())
            n.length = next->start - n.start;
    }
}

void reverse(NoteList& notes) {
    int first = std::numeric_limits<int>::max(), last = 0;
    for (const auto& n : notes) {
        first = std::min(first, n.start);
        last = std::max(last, n.end());
    }
    for (auto& n : notes)
        n.start = first + last - n.end();
}

/** Starts the notes of a chord one after the other, from the lowest. */
void strum(NoteList& notes, float amount) {
    const int apart = std::max(1, (int) (amount * 48.0f));
    int first = -1, index = 0;
    for (auto& n : notes) {
        index = n.start == first ? index + 1 : 0;
        first = n.start;
        const int late = std::min(index * apart, n.length - 1);
        n.start += late;
        n.length -= late;
    }
}

/** Cuts notes into pieces of one grid step; with `chords`, the notes of a chord take turns. */
void chop(NoteList& notes, int grid, bool chords) {
    constexpr size_t most = 8192;
    NoteList result;
    for (size_t from = 0; from < notes.size();) {
        size_t to = from + 1;
        while (chords && to < notes.size() && notes[to].start == notes[from].start)
            ++to;
        if (chords && to == from + 1) { // a single note stays as it is
            result.push_back(notes[from]);
            from = to;
            continue;
        }
        int end = 0;
        for (size_t i = from; i < to; ++i)
            end = std::max(end, notes[i].end());
        std::vector<bool> used(to - from, false);
        size_t turn = 0;
        for (int at = notes[from].start; at < end && result.size() < most; at += grid, ++turn) {
            const size_t which = turn % (to - from);
            auto piece = notes[from + which];
            if (used[which])
                piece.id = 0; // the first piece keeps the id
            used[which] = true;
            piece.start = at;
            piece.length = std::min(grid, end - at);
            result.push_back(piece);
        }
        from = to;
    }
    notes = std::move(result);
}

} // namespace

const juce::StringArray& NoteTools::actions() {
    static const juce::StringArray list { "legato", "reverse", "strum", "chop", "arpeggiate", "humanizeTiming", "humanizeVelocity" };
    return list;
}

juce::Result NoteTools::apply(const juce::String& action, NoteList& notes, const Options& options) {
    std::sort(notes.begin(), notes.end(), byStartAndKey);
    juce::Random random(options.seed);
    const auto vary = [&] { return (random.nextFloat() * 2.0f - 1.0f) * options.amount; };
    if (action == "legato") legato(notes);
    else if (action == "reverse") reverse(notes);
    else if (action == "strum") strum(notes, options.amount);
    else if (action == "chop") chop(notes, options.grid, false);
    else if (action == "arpeggiate") chop(notes, options.grid, true);
    else if (action == "humanizeTiming") { for (auto& n : notes) n.start = std::max(0, n.start + (int) (vary() * 48.0f)); }
    else if (action == "humanizeVelocity") { for (auto& n : notes) n.velocity = std::clamp(n.velocity + vary() * 0.4f, 0.01f, 1.0f); }
    else return juce::Result::fail("Unknown action '" + action + "'");
    return juce::Result::ok();
}

} // namespace sonarium
