#include "commands/Commands.h"
#include "commands/Notation.h"
#include "vocals/Phonemes.h"
#include "vocals/VocalEngine.h"

#include <algorithm>
#include <map>
#include <set>

namespace sonarium {

using juce::String;
using juce::StringArray;

/** A phrase that may be changed, with its track. */
static std::pair<VocalTrack*, VocalPhrase*> findPhrase(Project& p, Id id) {
    for (auto& v : p.vocals)
        if (findById(*v.phrases, id) != nullptr)
            return { &v, findById(v.phrases.edit(), id) };
    return { nullptr, nullptr };
}

static void sortPhrases(VocalTrack& v) {
    auto& list = v.phrases.edit();
    std::sort(list.begin(), list.end(), [](const VocalPhrase& a, const VocalPhrase& b) { return std::tie(a.start, a.id) < std::tie(b.start, b.id); });
}

static void removeClips(Project& p, const std::set<Id>& ids) {
    if (! ids.empty())
        std::erase_if(p.clips.edit(), [&](const Clip& c) { return ids.contains(c.id); });
}

/** "Pha-raoh's le-ga-cy, gold" as syllables without notes. */
static std::vector<Syllable> readText(const String& text) {
    std::vector<Syllable> result;
    for (const auto& word : StringArray::fromTokens(text, " \t\r\n", {})) {
        auto parts = StringArray::fromTokens(word, "-", {});
        parts.removeEmptyStrings();
        bool joined = false;
        for (const auto& part : parts)
            if (Phonemes::plain(part).isNotEmpty() || part.containsAnyOf("0123456789")) { // a dash between words is no syllable
                Syllable s;
                s.text = part;
                s.joined = joined;
                result.push_back(s);
                joined = true;
            }
    }
    return result;
}

/** Divides the words that are written without hyphens, by the dictionary. */
static std::vector<Syllable> divideWords(const std::vector<Syllable>& source) {
    std::vector<Syllable> result;
    for (size_t i = 0; i < source.size(); ++i) {
        const bool hyphenated = source[i].joined || (i + 1 < source.size() && source[i + 1].joined);
        const int count = hyphenated ? 1 : Phonemes::countVowels(Phonemes::lookUp(source[i].text));
        if (count < 2) {
            result.push_back(source[i]);
            continue;
        }
        const auto parts = Phonemes::splitSpelling(source[i].text, count);
        for (int k = 0; k < parts.size(); ++k) {
            Syllable s;
            s.text = parts[k];
            s.joined = k > 0;
            s.phonemes = k == 0 ? source[i].phonemes : String();
            result.push_back(s);
        }
    }
    return result;
}

/** One key at a time: of notes that start together the highest one counts, as in a lead sheet. */
static NoteList melodyOf(NoteList notes) {
    std::stable_sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) { return a.start != b.start ? a.start < b.start : a.key > b.key; });
    NoteList result;
    for (auto& n : notes) {
        if (! result.empty() && result.back().start == n.start)
            continue;
        if (! result.empty())
            result.back().length = std::min(result.back().length, n.start - result.back().start);
        result.push_back(n);
    }
    return result;
}

/** Changes the number of notes within the same time: divides the longest ones, or joins the shortest one with the note before it. */
static void fitNotes(NoteList& notes, size_t count) {
    const auto shorter = [](const Note& a, const Note& b) { return a.length < b.length; };
    while (notes.size() < count) {
        const auto longest = std::max_element(notes.begin(), notes.end(), shorter);
        if (longest->length < 2)
            return;
        auto second = *longest;
        second.length /= 2;
        longest->length -= second.length;
        second.start = longest->end();
        notes.insert(longest + 1, second);
    }
    while (notes.size() > std::max<size_t>(1, count)) {
        auto shortest = std::min_element(notes.begin() + 1, notes.end(), shorter);
        (shortest - 1)->length = shortest->end() - (shortest - 1)->start;
        notes.erase(shortest);
    }
}

/** Gives notes to syllables, one each. `notes` are in song ticks. With `fit` their number may differ. */
static juce::Result setNotes(VocalPhrase& phrase, std::vector<Syllable> syllables, NoteList notes, bool fit = false) {
    if (syllables.size() != notes.size())
        syllables = divideWords(syllables);
    if (fit && ! notes.empty() && syllables.size() <= (size_t) maxSyllables)
        fitNotes(notes, syllables.size());
    if (syllables.size() != notes.size())
        return juce::Result::fail("'" + VocalPhrase { 0, 0, syllables }.text() + "' has " + String((int) syllables.size()) + " syllables, but there are " + String((int) notes.size())
                                  + " notes. Divide words with hyphens, as in le-ga-cy");
    if (syllables.empty())
        return juce::Result::fail("A phrase needs words");
    if (syllables.size() > (size_t) maxSyllables)
        return juce::Result::fail("A phrase can have " + String(maxSyllables) + " syllables at most");
    if (notes.front().start > maxPhraseStart || notes.back().end() - notes.front().start > maxPatternTicks)
        return juce::Result::fail("The phrase is too long, or after the end of the longest possible song");
    phrase.start = notes.front().start;
    for (size_t i = 0; i < notes.size(); ++i) {
        syllables[i].start = notes[i].start - phrase.start;
        syllables[i].length = std::max(1, notes[i].length);
        syllables[i].key = notes[i].key;
    }
    phrase.syllables = std::move(syllables);
    return juce::Result::ok();
}

/** "pharaoh's = F EH1 R OW0 Z; ra = R AA1" for the words of a phrase. */
static juce::Result pronounce(VocalPhrase& phrase, const String& text) {
    for (const auto& item : StringArray::fromTokens(text, ";\n", {})) {
        if (item.trim().isEmpty())
            continue;
        const auto word = Phonemes::plain(item.upToFirstOccurrenceOf("=", false, false));
        const auto sounds = item.fromFirstOccurrenceOf("=", false, false).trim();
        if (! item.containsChar('=') || (sounds.isNotEmpty() && Phonemes::parse(sounds).isEmpty()))
            return juce::Result::fail("'" + item.trim() + "': write a pronunciation as legacy = L EH1 G AH0 S IY0");
        bool found = false;
        for (const auto& w : Vocals::words(phrase))
            if (Phonemes::plain(w.text) == word) {
                phrase.syllables[(size_t) w.first].phonemes = Phonemes::parse(sounds).joinIntoString(" ");
                found = true;
            }
        if (! found)
            return juce::Result::fail("The word '" + word + "' is not in this phrase");
    }
    return juce::Result::ok();
}

static juce::Result readNotation(const Project& p, const String& text, int start, NoteList& notes) {
    Notation::Writer writer;
    writer.barTicks = p.ticksPerBar();
    if (const auto read = writer.readNotes(text); read.failed())
        return read;
    notes = melodyOf(std::move(writer.notes));
    for (auto& n : notes)
        n.start += start;
    if (! notes.empty() && notes.back().end() > maxTick)
        return juce::Result::fail("That is after the end of the longest possible song");
    return juce::Result::ok();
}

/** What a channel plays on the playlist, in song ticks. */
static NoteList arrangedNotes(const Project& p, Id channel, const std::vector<Notation::BarRange>& bars) {
    NoteList result;
    for (const auto& c : *p.clips) {
        const auto* pattern = c.kind == ClipKind::pattern ? p.findPattern(c.source) : nullptr;
        if (pattern == nullptr || pattern->notesFor(channel).empty())
            continue;
        const int length = pattern->lengthInTicks(p.beatsPerBar);
        for (int at = c.start - c.offset; at < c.end(); at += length)
            for (auto n : pattern->notesFor(channel)) {
                n.start += at;
                n.length = std::min(n.length, c.end() - n.start);
                if (n.start >= c.start && n.start < c.end()
                    && (bars.empty() || std::any_of(bars.begin(), bars.end(), [&](const auto& b) { return n.start >= b.first * p.ticksPerBar() && n.start < (b.first + b.count) * p.ticksPerBar(); })))
                    result.push_back(n);
            }
    }
    return melodyOf(std::move(result));
}

static StringArray linesOf(const String& text) {
    auto lines = StringArray::fromLines(text);
    lines.trim();
    lines.removeEmptyStrings();
    return lines;
}

/** The ids of new phrases, and the words nobody knows how to say. */
static juce::var phraseReport(const Project& p, const std::vector<Id>& ids) {
    StringArray unknown;
    for (const auto id : ids)
        if (const auto* phrase = p.findPhrase(id))
            unknown.mergeArray(Vocals::unknownWords(*phrase));
    auto out = makeArgs({ { "ids", makeIdList(ids) } });
    if (! unknown.isEmpty())
        out.getDynamicObject()->setProperty("unknownWords", juce::var(unknown));
    return out;
}

/** Adds phrases in place of those that begin in the same range. */
static std::vector<Id> addPhrases(Project& p, VocalTrack& v, std::vector<VocalPhrase> added, bool keep) {
    std::vector<Id> ids;
    std::set<Id> clips;
    auto& list = v.phrases.edit();
    if (! keep)
        for (const auto& x : added)
            std::erase_if(list, [&](const VocalPhrase& old) {
                if (old.start >= x.end() || old.end() <= x.start)
                    return false;
                clips.insert(old.clip);
                return true;
            });
    for (auto& x : added) {
        x.id = p.newId();
        ids.push_back(x.id);
        list.push_back(std::move(x));
    }
    removeClips(p, clips);
    sortPhrases(v);
    return ids;
}

/** "[01:23.45]" at the start of a line of an .lrc file, in seconds, or -1. */
static double takeTime(String& line) {
    if (! line.startsWithChar('['))
        return -1.0;
    const auto tag = line.substring(1).upToFirstOccurrenceOf("]", false, false);
    line = line.fromFirstOccurrenceOf("]", false, false).trim();
    const auto minutes = tag.upToFirstOccurrenceOf(":", false, false), seconds = tag.fromFirstOccurrenceOf(":", false, false);
    if (minutes.isEmpty() || seconds.isEmpty() || ! minutes.containsOnly("0123456789") || ! seconds.containsOnly("0123456789."))
        return -1.0;
    return minutes.getDoubleValue() * 60.0 + seconds.getDoubleValue();
}

/** Lines without notes: even syllables on one key, each line on a bar of its own or at its time. */
static juce::Result readLyrics(const Project& p, const String& text, int firstBar, int key, std::vector<VocalPhrase>& result) {
    struct Line { int start; std::vector<Syllable> syllables; };
    std::vector<Line> lines;
    const double ticksPerSecond = p.bpm / 60.0 * ticksPerBeat;
    int next = firstBar * p.ticksPerBar();
    for (auto line : linesOf(text)) {
        const bool tagged = line.startsWithChar('[');
        const double time = takeTime(line);
        if (tagged && time < 0.0)
            continue; // [ar:Somebody], or [Chorus] as a heading
        auto syllables = divideWords(readText(line));
        if (syllables.empty())
            continue;
        if (syllables.size() > (size_t) maxSyllables)
            return juce::Result::fail("A line can have " + String(maxSyllables) + " syllables at most");
        const int start = time < 0.0 ? next : juce::roundToInt(std::min((double) maxTick / 2, time * ticksPerSecond) / ticksPerStep) * ticksPerStep;
        const int bar = p.ticksPerBar(), length = (int) syllables.size() * ticksPerBeat / 2;
        next = start / bar * bar + (length + bar - 1) / bar * bar;
        lines.push_back({ start, std::move(syllables) });
    }
    if (lines.empty())
        return juce::Result::fail("There are no words in this text");
    std::stable_sort(lines.begin(), lines.end(), [](const Line& a, const Line& b) { return a.start < b.start; });
    for (size_t i = 0; i < lines.size(); ++i) {
        const int count = (int) lines[i].syllables.size();
        const int room = i + 1 < lines.size() ? lines[i + 1].start - lines[i].start : count * ticksPerBeat;
        const int unit = std::max(1, count * ticksPerBeat / 2 <= room ? ticksPerBeat / 2 : count * ticksPerStep <= room ? ticksPerStep : room / count);
        NoteList notes;
        for (int k = 0; k < count; ++k)
            notes.push_back({ 0, lines[i].start + k * unit, unit, key, 0.8f });
        VocalPhrase phrase;
        if (const auto set = setNotes(phrase, lines[i].syllables, notes); set.failed())
            return set;
        if (phrase.end() > maxTick)
            return juce::Result::fail("That is after the end of the longest possible song");
        result.push_back(std::move(phrase));
    }
    return juce::Result::ok();
}

static juce::Result readTrack(Project& p, const Args& a, VocalTrack& v) {
    a.update("name", v.name);
    a.update("engine", v.engine);
    a.update("transpose", v.transpose);
    if (a.has("delivery"))
        v.delivery = (VocalDelivery) deliveryNames().indexOf(a.text("delivery"));
    const auto* engine = findVocalEngine(v.engine);
    if (engine == nullptr)
        return juce::Result::fail("This version of Sonarium has no vocal engine '" + v.engine + "'");
    if (std::find(engine->deliveries.begin(), engine->deliveries.end(), v.delivery) == engine->deliveries.end()) {
        if (a.has("delivery")) {
            StringArray can;
            for (const auto d : engine->deliveries)
                can.add(deliveryNames()[(int) d]);
            return juce::Result::fail(engine->name + " can do: " + can.joinIntoString(", "));
        }
        v.delivery = engine->deliveries.front();
    }
    a.update("voice", v.voice);
    if (engine->findVoice(v.voice) == nullptr) {
        if (a.has("voice")) {
            StringArray known;
            for (const auto& voice : engine->voices)
                known.add(voice.id);
            return juce::Result::fail("There is no voice '" + v.voice + "'. There is: " + known.joinIntoString(", "));
        }
        v.voice = engine->voices.front().id;
    }
    if (a.has("track")) {
        if (p.findTrack(a.id("track")) == nullptr)
            return edit::missing("playlist track", a.id("track"));
        for (const auto& phrase : *v.phrases)
            if (auto* clip = findById(p.clips.edit(), phrase.clip); clip != nullptr && clip->track == v.track)
                clip->track = a.id("track");
        v.track = a.id("track");
    }
    return juce::Result::ok();
}

void registerVocalCommands(CommandRegistry& r) {
    StringArray engines;
    for (const auto& e : vocalEngines())
        engines.add(e.id);
    const auto vocal = idParam("vocal", "Vocal track id.");
    const auto phrase = idParam("phrase", "Phrase id.");
    const std::vector<Param> trackFields {
        stringParam("name", "Name."),
        stringParam("engine", "What makes the sound: soulx sings and raps on the notes, kokoro speaks on the beat.").oneOf(engines),
        stringParam("voice", "Voice, such as am_fenrir. SonariumCli vocals voices lists them."),
        stringParam("delivery", "rap: speech-like pitch around the notes; sung: the notes as written; spoken: natural speech on the beat.").oneOf(deliveryNames()),
        integerParam("transpose", "Semitones, to suit the voice.", -24, 24), idParam("track", "Playlist track for the takes; its mixer track is where effects go.") };
    const auto text = stringParam("text", "Words, divided like 'Pha-raoh's le-ga-cy, gold in my veins': one note for each syllable.");
    const auto notes = stringParam("notes", "Melody and rhythm as in pattern.write: 'A4:3 A4:1 Bb4:2 r:2 | ...', from the start of the phrase's bar.");
    const auto expression = numberParam("expression", "How lively the voice moves; 0.5 is normal.", 0, 1);
    const auto seed = integerParam("seed", "Another number gives another take.", 0, 2147483647);
    const auto pronunciations = stringParam("pronounce", "Words the dictionary does not know or says differently: 'pharaoh's = F EH1 R OW0 Z; ra = R AA1' (ARPAbet; 1 is the stressed vowel).");
    const auto keep = booleanParam("keep", "Keeps phrases that are there at the same time instead of replacing them.");

    r.add({ "vocal.addTrack", "Add vocal track", "Adds a voice with a playlist track for its takes. Returns both ids. Write phrases, then render them with SonariumCli vocals render or in the Vocals panel.", trackFields,
        [](Project& p, const Args& a, juce::var& out) {
            VocalTrack v;
            v.id = p.newId();
            v.name = "Vocals" + (p.vocals.empty() ? String() : " " + String((int) p.vocals.size() + 1));
            v.engine = vocalEngines().front().id;
            if (const auto read = readTrack(p, a, v); read.failed())
                return read;
            if (v.track == 0) {
                p.tracks.push_back({ p.newId(), v.name, paletteColour((int) p.tracks.size()), false, false, p.master().id });
                v.track = p.tracks.back().id;
            }
            out = makeArgs({ { "id", v.id }, { "track", v.track } });
            p.vocals.push_back(std::move(v));
            return juce::Result::ok();
        } });

    auto setFields = trackFields;
    setFields.insert(setFields.begin(), vocal.asRequired());
    r.add({ "vocal.setTrack", "Change vocal track", "Changes the voice, engine or delivery of a vocal track. Its takes stay until they are rendered again.", setFields,
        [](Project& p, const Args& a, juce::var&) {
            auto* v = findById(p.vocals, a.id("vocal"));
            return v == nullptr ? edit::missing("vocal track", a.id("vocal")) : readTrack(p, a, *v);
        } });

    r.add({ "vocal.removeTrack", "Delete vocal track", "Deletes a vocal track with its phrases. The takes stay on the playlist as audio clips if 'keepAudio' is set.", {
        vocal.asRequired(), booleanParam("keepAudio", "Keeps the takes.") },
        [](Project& p, const Args& a, juce::var&) {
            const auto* v = p.findVocal(a.id("vocal"));
            if (v == nullptr)
                return edit::missing("vocal track", a.id("vocal"));
            std::set<Id> clips;
            if (! a.flag("keepAudio"))
                for (const auto& x : *v->phrases)
                    clips.insert(x.clip);
            removeClips(p, clips);
            std::erase_if(p.vocals, [&](const VocalTrack& x) { return x.id == a.id("vocal"); });
            return juce::Result::ok();
        } });

    r.add({ "vocal.write", "Write vocals", "Writes phrases with their words and notes, one note for each syllable. Replaces phrases at the same time. Returns their ids and the words that need a pronunciation.", {
        vocal.asRequired(), listParam("phrases", "One entry per line of lyrics.", {
            numberParam("bar", "Bar where 'notes' begins, the first being 1.", 1, 60000).asRequired(), text.asRequired(), notes.asRequired(), expression, seed, pronunciations }).asRequired(), keep },
        [](Project& p, const Args& a, juce::var& out) {
            auto* v = findById(p.vocals, a.id("vocal"));
            if (v == nullptr)
                return edit::missing("vocal track", a.id("vocal"));
            std::vector<VocalPhrase> added;
            for (const auto& item : a.list("phrases")) {
                const Args row(item);
                VocalPhrase x;
                NoteList melody;
                const double start = std::round((row.real("bar") - 1.0) * p.ticksPerBar());
                if (start > maxPhraseStart)
                    return juce::Result::fail("That is after the end of the longest possible song");
                auto result = readNotation(p, row.text("notes"), (int) start, melody);
                if (result.wasOk())
                    result = setNotes(x, readText(row.text("text")), melody);
                if (result.wasOk())
                    result = pronounce(x, row.text("pronounce"));
                if (result.failed())
                    return juce::Result::fail("Phrase " + String((int) added.size() + 1) + ", " + result.getErrorMessage());
                row.update("expression", x.expression);
                row.update("seed", x.seed);
                added.push_back(std::move(x));
            }
            out = phraseReport(p, addPhrases(p, *v, std::move(added), a.flag("keep")));
            return juce::Result::ok();
        } });

    r.add({ "vocal.fromNotes", "Vocals from notes", "Writes phrases whose rhythm and melody are the notes that a channel plays on the playlist, such as a vocal guide or an imported MIDI melody. "
            "Every syllable takes the next note, so they must match in number.", {
        vocal.asRequired(), idParam("channel", "Channel with the melody.").asRequired(),
        stringParam("text", "Lyrics, one line for each phrase, with words divided by hyphens where they have several notes.").asRequired(),
        stringParam("bars", "Only the notes in these bars, such as '9-16 25-40'."), expression, seed, pronunciations, keep },
        [](Project& p, const Args& a, juce::var& out) {
            auto* v = findById(p.vocals, a.id("vocal"));
            if (v == nullptr)
                return edit::missing("vocal track", a.id("vocal"));
            if (p.findChannel(a.id("channel")) == nullptr)
                return edit::missing("channel", a.id("channel"));
            std::vector<Notation::BarRange> bars;
            if (a.has("bars"))
                if (const auto read = Notation::readBars(a.text("bars"), bars); read.failed())
                    return read;
            const auto melody = arrangedNotes(p, a.id("channel"), bars);
            if (melody.empty())
                return juce::Result::fail("This channel plays nothing on the playlist there");
            std::vector<VocalPhrase> added;
            size_t used = 0;
            StringArray wanted = StringArray::fromTokens(a.text("pronounce"), ";\n", {});
            wanted.removeEmptyStrings();
            std::set<int> pronounced;
            for (const auto& line : linesOf(a.text("text"))) {
                auto syllables = readText(line);
                const auto place = "Line " + String((int) added.size() + 1) + " (" + line + "): ";
                if (used + syllables.size() > melody.size())
                    return juce::Result::fail(place + "needs " + String((int) syllables.size()) + " notes, but only " + String((int) (melody.size() - used)) + " are left");
                VocalPhrase x;
                const auto first = melody.begin() + (std::ptrdiff_t) used;
                used += syllables.size();
                if (const auto set = setNotes(x, syllables, NoteList(first, first + (std::ptrdiff_t) syllables.size())); set.failed())
                    return juce::Result::fail(place + set.getErrorMessage());
                for (int i = 0; i < wanted.size(); ++i)
                    if (pronounce(x, wanted[i]).wasOk())
                        pronounced.insert(i);
                a.update("expression", x.expression);
                a.update("seed", x.seed);
                added.push_back(std::move(x));
            }
            if (used != melody.size())
                return juce::Result::fail("The words end " + String((int) (melody.size() - used)) + " notes before the melody. Divide words with hyphens, or limit 'bars'");
            for (int i = 0; i < wanted.size(); ++i)
                if (! pronounced.contains(i))
                    return pronounce(added.front(), wanted[i]);
            out = phraseReport(p, addPhrases(p, *v, std::move(added), a.flag("keep")));
            return juce::Result::ok();
        } });

    r.add({ "vocal.importLyrics", "Import lyrics", "Adds lines of plain text or of an .lrc file as phrases. Lines with a time start there; others start on bars one after the other. "
            "Syllables are even and on one key until you change them.", {
        vocal.asRequired(), stringParam("text", "The lyrics.").asRequired(), integerParam("bar", "First bar for lines without a time.", 1, 60000),
        integerParam("key", "MIDI key for all syllables; 57 is A4.", 0, 127), keep },
        [](Project& p, const Args& a, juce::var& out) {
            auto* v = findById(p.vocals, a.id("vocal"));
            if (v == nullptr)
                return edit::missing("vocal track", a.id("vocal"));
            std::vector<VocalPhrase> added;
            if (const auto read = readLyrics(p, a.text("text"), a.integer("bar", 1) - 1, a.integer("key", 57), added); read.failed())
                return read;
            out = phraseReport(p, addPhrases(p, *v, std::move(added), a.flag("keep")));
            return juce::Result::ok();
        } });

    r.add({ "vocal.setPhrase", "Change vocal phrase", "Changes the words, melody or expression of a phrase, or moves it with its take. Omitted fields stay as they are.", {
        phrase.asRequired(), text, notes, integerParam("start", "Start in ticks.", 0, maxPhraseStart), expression, seed, pronunciations,
        booleanParam("fit", "Accepts words with more or fewer syllables than notes, by dividing or joining notes.") },
        [](Project& p, const Args& a, juce::var& out) {
            auto [v, x] = findPhrase(p, a.id("phrase"));
            if (x == nullptr)
                return edit::missing("phrase", a.id("phrase"));
            if (a.has("text") || a.has("notes")) {
                NoteList melody;
                if (a.has("notes")) {
                    if (const auto read = readNotation(p, a.text("notes"), x->start / p.ticksPerBar() * p.ticksPerBar(), melody); read.failed())
                        return read;
                } else {
                    for (const auto& s : x->syllables)
                        melody.push_back({ 0, x->start + s.start, s.length, s.key, 0.8f });
                }
                std::map<String, String> known; // pronunciations go with their words
                for (const auto& w : Vocals::words(*x))
                    known[Phonemes::plain(w.text)] = x->syllables[(size_t) w.first].phonemes;
                if (const auto set = setNotes(*x, a.has("text") ? readText(a.text("text")) : x->syllables, melody, a.flag("fit")); set.failed())
                    return set;
                for (const auto& w : Vocals::words(*x))
                    if (const auto found = known.find(Phonemes::plain(w.text)); found != known.end())
                        x->syllables[(size_t) w.first].phonemes = found->second;
            }
            if (const auto said = pronounce(*x, a.text("pronounce")); said.failed())
                return said;
            a.update("expression", x->expression);
            a.update("seed", x->seed);
            if (a.has("start")) {
                const int moved = a.integer("start") - x->start;
                x->start += moved;
                if (auto* clip = findById(p.clips.edit(), x->clip)) {
                    x->takeStart += moved;
                    clip->start = std::clamp(clip->start + moved, 0, maxTick);
                    edit::sortClips(p);
                }
            }
            out = phraseReport(p, { x->id });
            sortPhrases(*v);
            return juce::Result::ok();
        } });

    r.add({ "vocal.setSyllables", "Edit syllables", "Changes single syllables of a phrase; omitted fields stay as they are.", {
        phrase.asRequired(), listParam("syllables", "Syllables by position.", {
            integerParam("index", "Position in the phrase from 0.", 0, maxSyllables - 1).asRequired(), integerParam("start", "Start in ticks from the start of the phrase; may be negative.", -maxPatternTicks, maxPatternTicks),
            integerParam("length", "Length in ticks.", 1, maxPatternTicks), integerParam("key", "MIDI key, 60 is C5.", 0, 127) }).asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            auto [v, x] = findPhrase(p, a.id("phrase"));
            if (x == nullptr)
                return edit::missing("phrase", a.id("phrase"));
            auto& list = x->syllables;
            for (const auto& item : a.list("syllables")) {
                const Args values(item);
                if (values.integer("index") >= (int) list.size())
                    return juce::Result::fail("This phrase has " + String((int) list.size()) + " syllables");
                auto& s = list[(size_t) values.integer("index")];
                values.update("start", s.start);
                values.update("length", s.length);
                values.update("key", s.key);
            }
            for (size_t i = 0; i + 1 < list.size(); ++i) {
                if (list[i + 1].start <= list[i].start)
                    return juce::Result::fail("Syllables must stay in the order of the words");
                list[i].length = std::min(list[i].length, list[i + 1].start - list[i].start);
            }
            const int moved = list.empty() ? 0 : list.front().start; // the phrase starts with its first syllable
            if (x->start + moved < 0 || x->start + moved > maxPhraseStart)
                return juce::Result::fail(moved < 0 ? "That is before the start of the song" : "That is after the end of the longest possible song");
            if (! list.empty() && list.back().end() - moved > maxPatternTicks)
                return juce::Result::fail("The phrase would be too long");
            x->start += moved;
            for (auto& s : list)
                s.start -= moved;
            sortPhrases(*v);
            return juce::Result::ok();
        } });

    r.add({ "vocal.removePhrases", "Delete vocal phrases", "Deletes phrases with their takes.", { listParam("ids", "Phrase ids.").asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            std::set<Id> clips;
            for (const auto id : a.ids("ids")) {
                auto [v, x] = findPhrase(p, id);
                if (x == nullptr)
                    return edit::missing("phrase", id);
                clips.insert(x->clip);
                std::erase_if(v->phrases.edit(), [&](const VocalPhrase& y) { return y.id == id; });
            }
            removeClips(p, clips);
            return juce::Result::ok();
        } });

    r.add({ "vocal.setTake", "Place vocal take", "Puts a rendered audio file on the playlist as the take of a phrase. A take that is there already is replaced and keeps its gain, fades and place.", {
        phrase.asRequired(), stringParam("path", "Absolute path of the audio file.").asRequired(),
        integerParam("lead", "Ticks of the file before the first syllable.", 0, maxPatternTicks), integerParam("length", "Length of the file in ticks.", 1, maxPatternTicks).asRequired(),
        stringParam("made", "What the file was made from; the phrase as it is now when omitted.") },
        [](Project& p, const Args& a, juce::var& out) {
            auto [v, x] = findPhrase(p, a.id("phrase"));
            if (x == nullptr)
                return edit::missing("phrase", a.id("phrase"));
            const auto sample = edit::addSample(p, a.text("path"));
            const int natural = x->start - a.integer("lead"), length = a.integer("length");
            auto* clip = findById(p.clips.edit(), x->clip);
            if (clip != nullptr && clip->kind == ClipKind::audio) {
                clip->source = sample;
                clip->start = std::clamp(clip->start + natural - x->takeStart, 0, maxTick);
                if (clip->length == x->takeLength)
                    clip->length = length;
                clip->fadeIn = std::min(clip->fadeIn, clip->length);
                clip->fadeOut = std::min(clip->fadeOut, clip->length - clip->fadeIn);
            } else {
                if (p.findTrack(v->track) == nullptr) {
                    p.tracks.push_back({ p.newId(), v->name, paletteColour((int) p.tracks.size()), false, false, p.master().id });
                    v->track = p.tracks.back().id;
                }
                Clip c;
                c.id = p.newId();
                c.kind = ClipKind::audio;
                c.track = v->track;
                c.source = sample;
                c.start = std::max(0, natural);
                c.audioOffset = (c.start - natural) * 60.0 / (p.bpm * ticksPerBeat); // the song starts before the lead is over
                c.length = std::max(1, length - (c.start - natural));
                x->clip = c.id;
                p.clips.edit().push_back(c);
            }
            x->takeStart = natural;
            x->takeLength = length;
            x->take = a.text("made", Vocals::fingerprint(p, *v, *x));
            edit::sortClips(p);
            out = makeArgs({ { "clip", x->clip }, { "sample", sample } });
            return juce::Result::ok();
        } });
}

} // namespace sonarium
