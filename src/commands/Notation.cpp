#include "commands/Notation.h"

#include <algorithm>

namespace sonarium::Notation {

using juce::String;
using juce::StringArray;

static StringArray wordsOf(const String& text) {
    auto words = StringArray::fromTokens(text.replace("|", " | "), " \t\r\n,", {});
    words.removeEmptyStrings();
    return words;
}

/** A plain decimal number without a sign; nothing else, so that typing errors are found. */
static bool readNumber(const String& text, double& value) {
    if (text.isEmpty() || text.length() > 12 || ! text.containsOnly("0123456789.") || text.indexOfChar('.') != text.lastIndexOfChar('.') || ! text.containsAnyOf("0123456789"))
        return false;
    value = text.getDoubleValue();
    return true;
}

const StringArray& pitchNames() {
    static const StringArray names { "C", "C#", "Db", "D", "D#", "Eb", "E", "F", "F#", "Gb", "G", "G#", "Ab", "A", "A#", "Bb", "B" };
    return names;
}

int pitchClass(const String& name) {
    static const int values[] = { 0, 1, 1, 2, 3, 3, 4, 5, 6, 6, 7, 8, 8, 9, 10, 10, 11 };
    const int index = pitchNames().indexOf(name);
    return index < 0 ? -1 : values[index];
}

int keyFromName(const String& name) {
    const int letter = pitchClass(name.substring(0, 1)), shift = name[1] == '#' ? 1 : name[1] == 'b' ? -1 : 0;
    const auto octave = name.substring(shift != 0 ? 2 : 1);
    if (letter < 0 || octave.isEmpty() || octave.length() > 2 || ! octave.containsOnly("0123456789"))
        return -1;
    const int key = letter + shift + 12 * octave.getIntValue(); // Cb5 is the B below C5
    return key >= 0 && key <= 127 ? key : -1;
}

juce::Result Writer::fail(const String& message) const {
    return juce::Result::fail("bar " + String((int) (position / barTicks + 1.0e-6) + 1) + ": " + message);
}

juce::Result Writer::checkBar() const {
    const auto stepsOver = [this](double ticks) {
        const double bars = ticks / barTicks;
        return (bars - std::floor(bars + 1.0e-6)) * barTicks / ticksPerStep;
    };
    const double over = stepsOver(position);
    if (std::abs(over) < 0.01 || std::abs(stepsOver(position - nudge)) < 0.01)
        return juce::Result::ok();
    return fail("the bar line comes after " + String(over, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + " of " + String(barTicks / ticksPerStep) + " steps");
}

juce::Result Writer::readNotes(const String& text) {
    double length = ticksPerStep;
    for (const auto& word : wordsOf(text)) {
        if (word == "|") {
            if (const auto line = checkBar(); line.failed())
                return line;
            continue;
        }
        const auto wrong = [&](const String& why) { return fail("'" + word + "': " + why); };
        auto rest = word;
        const bool slides = rest.endsWithChar('~');
        if (slides)
            rest = rest.dropLastCharacters(1);
        const bool accent = rest.endsWithChar('!');
        if (accent)
            rest = rest.dropLastCharacters(1);
        double loudness = velocity;
        if (rest.containsChar('@') && (! readNumber(rest.fromFirstOccurrenceOf("@", false, false), loudness) || loudness > 1.0))
            return wrong("the velocity after @ must be between 0 and 1");
        rest = rest.upToFirstOccurrenceOf("@", false, false);
        if (rest.containsChar(':')) {
            const auto given = rest.fromFirstOccurrenceOf(":", false, false);
            double steps = 0.0, parts = 1.0;
            if (! readNumber(given.upToFirstOccurrenceOf("/", false, false), steps)
                || (given.containsChar('/') && ! readNumber(given.fromFirstOccurrenceOf("/", false, false), parts))
                || steps <= 0.0 || parts <= 0.0 || steps / parts * ticksPerStep < 1.0 || steps / parts > maxPatternSteps)
                return wrong("the length after : is a number of steps, such as 4, 0.5 or 4/3");
            length = steps / parts * ticksPerStep;
        }
        rest = rest.upToFirstOccurrenceOf(":", false, false);
        if (position + length > maxPatternTicks + 0.5)
            return wrong("a pattern can have " + String(maxPatternSteps) + " steps at most");
        if (rest.isEmpty())
            return wrong("the note is missing");
        if (rest != "r") {
            for (const auto& name : StringArray::fromTokens(rest, "+", {})) {
                Note n;
                n.key = keyFromName(name);
                if (n.key < 0)
                    return wrong("'" + name + "' is not a note. Write D5, F#4 or Bb3; C5 is the middle C; r is a rest");
                n.start = juce::roundToInt(position);
                n.length = std::max(1, juce::roundToInt(position + length) - n.start) + (slides ? ticksPerStep / 4 : 0);
                n.velocity = (float) std::min(1.0, loudness * (accent ? 1.25 : 1.0));
                notes.push_back(n);
            }
        }
        position += length;
    }
    return juce::Result::ok();
}

juce::Result Writer::readSteps(const String& text) {
    for (auto c = text.getCharPointer(); ! c.isEmpty(); ++c) {
        const auto mark = *c;
        if (juce::CharacterFunctions::isWhitespace(mark))
            continue;
        if (mark == '|') {
            if (const auto line = checkBar(); line.failed())
                return line;
            continue;
        }
        const int hits = mark == 'x' || mark == 'X' || mark == 'o' ? 1 : mark >= '2' && mark <= '9' ? (int) (mark - '0') : 0;
        if (hits == 0 && mark != '.' && mark != '-')
            return fail("'" + String::charToString(mark) + "' is not a step. Write x (hit), X (accent), o (soft), 2 to 9 (that many hits in one step) or . (none)");
        if (position + ticksPerStep > maxPatternTicks + 0.5)
            return fail("a pattern can have " + String(maxPatternSteps) + " steps at most");
        for (int i = 0; i < hits; ++i) {
            const double apart = (double) ticksPerStep / hits;
            Note n;
            n.key = key;
            n.start = juce::roundToInt(position + i * apart);
            n.length = std::max(1, juce::roundToInt(hits > 1 ? apart : stepLength));
            n.velocity = std::min(1.0f, velocity * (mark == 'X' ? 1.25f : mark == 'o' ? 0.5f : 1.0f));
            notes.push_back(n);
        }
        position += ticksPerStep;
    }
    return juce::Result::ok();
}

juce::Result readBars(const String& text, std::vector<BarRange>& result) {
    result.clear();
    for (const auto& word : wordsOf(text)) {
        const auto first = word.upToFirstOccurrenceOf("-", false, false), last = word.containsChar('-') ? word.fromFirstOccurrenceOf("-", false, false) : first;
        const auto isBar = [](const String& s) { return s.containsOnly("0123456789") && s.isNotEmpty() && s.length() < 6 && s.getIntValue() > 0; };
        if (! isBar(first) || ! isBar(last) || last.getIntValue() < first.getIntValue())
            return juce::Result::fail("'" + word + "' is not a range of bars. Write for example 1-8 17 21-24; the first bar is 1");
        result.push_back({ first.getIntValue() - 1, last.getIntValue() - first.getIntValue() + 1 });
    }
    return result.empty() ? juce::Result::fail("No bars are given") : juce::Result::ok();
}

juce::Result readCurve(const String& text, std::vector<CurvePoint>& result) {
    result.clear();
    for (const auto& word : wordsOf(text)) {
        const auto signedNumber = [](const String& s, double& value) {
            const bool negative = s.startsWithChar('-');
            const bool ok = readNumber(negative ? s.substring(1) : s, value);
            value = negative ? -value : value;
            return ok;
        };
        const auto after = word.fromFirstOccurrenceOf(":", false, false);
        double bar = 0.0, value = 0.0, bend = 0.0;
        if (! readNumber(word.upToFirstOccurrenceOf(":", false, false), bar) || bar < 1.0 || bar > 60000.0
            || ! signedNumber(after.upToFirstOccurrenceOf("^", false, false), value)
            || (after.containsChar('^') && (! signedNumber(after.fromFirstOccurrenceOf("^", false, false), bend) || std::abs(bend) > 1.0)))
            return juce::Result::fail("'" + word + "' is not a point. Write bar:value or bar:value^bend, for example 9:6000 or 9.5:0.4^-0.5; the first bar is 1");
        if (! result.empty() && bar - 1.0 < result.back().bar)
            return juce::Result::fail("'" + word + "' comes before the point in front of it");
        result.push_back({ bar - 1.0, (float) value, (float) bend });
    }
    return result.empty() ? juce::Result::fail("The curve has no points") : juce::Result::ok();
}

} // namespace sonarium::Notation
