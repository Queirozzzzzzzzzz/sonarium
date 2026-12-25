#include "commands/Commands.h"
#include "commands/Notation.h"

#include <algorithm>
#include <set>

namespace sonarium {

static juce::Result checkClip(const Project& p, const Clip& c) {
    if (p.findTrack(c.track) == nullptr)
        return edit::missing("playlist track", c.track);
    switch (c.kind) {
        case ClipKind::pattern: return p.findPattern(c.source) ? juce::Result::ok() : edit::missing("pattern", c.source);
        case ClipKind::audio: return p.findSample(c.source) ? juce::Result::ok() : edit::missing("sample", c.source);
        case ClipKind::automation: return p.findAutomation(c.source) ? juce::Result::ok() : edit::missing("automation", c.source);
    }
    return juce::Result::ok();
}

static void readClip(const Args& a, Clip& c) {
    a.update("track", c.track);
    a.update("start", c.start);
    a.update("length", c.length);
    a.update("mute", c.mute);
    if (c.kind != ClipKind::audio) { // what does not apply to this kind is ignored, so that mixed selections can be copied
        a.update("offset", c.offset);
        return;
    }
    a.update("audioOffset", c.audioOffset);
    a.update("gain", c.gain);
    a.update("speed", c.speed);
    a.update("tempo", c.tempo);
    a.update("pitch", c.pitch);
    a.update("keepPitch", c.keepPitch);
    a.update("reverse", c.reverse);
    a.update("fadeIn", c.fadeIn);
    a.update("fadeOut", c.fadeOut);
    c.fadeIn = std::min(c.fadeIn, c.length);
    c.fadeOut = std::min(c.fadeOut, c.length - c.fadeIn);
}

void registerPlaylistCommands(CommandRegistry& r) {
    const auto track = idParam("track", "Playlist track id.");
    const auto start = integerParam("start", "Start in ticks.", 0, maxTick);
    const auto length = integerParam("length", "Length in ticks. Patterns repeat to fill it.", 1, maxTick);
    const auto offset = integerParam("offset", "Ticks skipped at the start of a pattern or automation.", 0, maxTick);
    const auto audioOffset = numberParam("audioOffset", "Seconds of the audio file skipped at the start; counted from its end when reversed.", 0, 100000);
    const auto gain = numberParam("gain", "Linear gain of an audio clip.", 0, 4);
    const auto mute = booleanParam("mute", "Silence the clip.");
    const std::vector<Param> audio {
        audioOffset, gain,
        numberParam("speed", "How fast an audio file plays; 2 is twice as fast.", minClipSpeed, maxClipSpeed),
        numberParam("tempo", "The audio file's own tempo in BPM. The clip then follows the project tempo instead of `speed`. 0 turns this off.", 0, 999),
        numberParam("pitch", "Transposes an audio file, in semitones.", -24, 24),
        booleanParam("keepPitch", "Whether an audio file keeps its pitch at another speed (default), or changes it as on tape."),
        booleanParam("reverse", "Play an audio file backwards."),
        integerParam("fadeIn", "Fade-in of an audio clip in ticks.", 0, maxTick),
        integerParam("fadeOut", "Fade-out of an audio clip in ticks.", 0, maxTick) };
    const auto withAudio = [&](std::vector<Param> list) { list.insert(list.end(), audio.begin(), audio.end()); return list; };

    r.add({ "track.add", "Add playlist track", "Adds a playlist track.", {
        stringParam("name", "Name."), colourParam(), integerParam("index", "Position from 0; the end when omitted.", 0, 100000) },
        [](Project& p, const Args& a, juce::var& out) {
            PlaylistTrack t;
            t.id = p.newId();
            t.name = a.text("name", "Track " + juce::String((int) p.tracks.size() + 1));
            t.colour = paletteColour((int) p.tracks.size());
            a.updateColour(t.colour);
            t.mixerTrack = p.master().id;
            out = makeArgs({ { "id", t.id } });
            p.tracks.insert(p.tracks.begin() + std::min(a.integer("index", 100000), (int) p.tracks.size()), std::move(t));
            return juce::Result::ok();
        } });

    r.add({ "track.set", "Change playlist track", "Changes a playlist track.", {
        track.asRequired(), stringParam("name", "Name."), colourParam(), booleanParam("mute", "Silence the track."),
        booleanParam("solo", "Silence all other tracks."), idParam("mixerTrack", "Mixer track for the audio clips of this track.") },
        [](Project& p, const Args& a, juce::var&) {
            auto* t = findById(p.tracks, a.id("track"));
            if (t == nullptr)
                return edit::missing("playlist track", a.id("track"));
            if (a.has("mixerTrack") && p.findMixerTrack(a.id("mixerTrack")) == nullptr)
                return edit::missing("mixer track", a.id("mixerTrack"));
            a.update("name", t->name);
            a.updateColour(t->colour);
            a.update("mute", t->mute);
            a.update("solo", t->solo);
            a.update("mixerTrack", t->mixerTrack);
            return juce::Result::ok();
        } });

    r.add({ "track.move", "Move playlist track", "Moves a playlist track with its clips to another position.", {
        track.asRequired(), integerParam("index", "New position from 0.", 0, 100000).asRequired() },
        [](Project& p, const Args& a, juce::var&) { return edit::moveTo(p.tracks, a.id("track"), a.integer("index"), "playlist track"); } });

    r.add({ "track.remove", "Delete playlist track", "Deletes a playlist track and its clips.", { track.asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            const auto id = a.id("track");
            if (p.findTrack(id) == nullptr)
                return edit::missing("playlist track", id);
            if (p.tracks.size() == 1)
                return juce::Result::fail("The playlist needs at least one track");
            std::erase_if(p.tracks, [&](const PlaylistTrack& t) { return t.id == id; });
            std::erase_if(p.clips.edit(), [&](const Clip& c) { return c.track == id; });
            return juce::Result::ok();
        } });

    r.add({ "clips.add", "Add clips", "Places patterns, audio files or automation on the playlist and returns the clip ids.", {
        listParam("clips", "Clips to add.", withAudio({
            stringParam("kind", "What the clip plays.").oneOf({ "pattern", "audio", "automation" }).asRequired(),
            idParam("source", "Pattern, sample or automation id.").asRequired(),
            track.asRequired(), start.asRequired(), length, offset, mute })).asRequired() },
        [](Project& p, const Args& a, juce::var& out) {
            std::vector<Id> ids;
            for (const auto& item : a.list("clips")) {
                const Args values(item);
                Clip c;
                c.id = p.newId();
                const auto kind = values.text("kind");
                c.kind = kind == "audio" ? ClipKind::audio : kind == "automation" ? ClipKind::automation : ClipKind::pattern;
                c.source = values.id("source");
                c.length = p.ticksPerBar();
                if (const auto* pattern = c.kind == ClipKind::pattern ? p.findPattern(c.source) : nullptr)
                    c.length = pattern->lengthInTicks(p.beatsPerBar);
                if (const auto* automation = c.kind == ClipKind::automation ? p.findAutomation(c.source) : nullptr)
                    c.length = std::max(ticksPerStep, automation->points->back().tick);
                readClip(values, c);
                if (const auto result = checkClip(p, c); result.failed())
                    return result;
                ids.push_back(c.id);
                p.clips.edit().push_back(c);
            }
            edit::sortClips(p);
            out = makeArgs({ { "ids", makeIdList(ids) } });
            return juce::Result::ok();
        } });

    r.add({ "clips.place", "Arrange clips", "Places patterns, audio files or automation by bars, a whole arrangement at once. Patterns repeat to fill a range; "
            "a later row does not remove what is there. Returns the clip ids.", {
        listParam("rows", "What plays where.", {
            idParam("source", "Pattern, sample or automation id.").asRequired(), track.asRequired(),
            stringParam("bars", "Bars from 1, both ends included: '1-8 17 21-24'. Each range is one clip.").asRequired(), gain, mute }).asRequired() },
        [](Project& p, const Args& a, juce::var& out) {
            std::vector<Id> ids;
            for (const auto& item : a.list("rows")) {
                const Args row(item);
                std::vector<Notation::BarRange> ranges;
                if (const auto result = Notation::readBars(row.text("bars"), ranges); result.failed())
                    return result;
                for (const auto& range : ranges) {
                    Clip c;
                    c.id = p.newId();
                    c.source = row.id("source");
                    if (p.findPattern(c.source) == nullptr && p.findSample(c.source) == nullptr && p.findAutomation(c.source) == nullptr)
                        return edit::missing("pattern, sample or automation", c.source);
                    c.kind = p.findPattern(c.source) != nullptr ? ClipKind::pattern : p.findSample(c.source) != nullptr ? ClipKind::audio : ClipKind::automation;
                    c.start = range.first * p.ticksPerBar();
                    c.length = range.count * p.ticksPerBar();
                    readClip(row, c);
                    if (c.end() > maxTick)
                        return juce::Result::fail("That is after the end of the longest possible song");
                    if (const auto result = checkClip(p, c); result.failed())
                        return result;
                    ids.push_back(c.id);
                    p.clips.edit().push_back(c);
                }
            }
            edit::sortClips(p);
            out = makeArgs({ { "ids", makeIdList(ids) } });
            return juce::Result::ok();
        } });

    r.add({ "clips.set", "Edit clips", "Moves, resizes or mutes clips and changes how audio clips sound; omitted fields stay as they are and fields for other kinds of clip are ignored.", {
        listParam("clips", "Clips by id.", withAudio({ idParam("id", "Clip id.").asRequired(), track, start, length, offset, mute })).asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            for (const auto& item : a.list("clips")) {
                const Args values(item);
                auto* c = findById(p.clips.edit(), values.id("id"));
                if (c == nullptr)
                    return edit::missing("clip", values.id("id"));
                readClip(values, *c);
                if (const auto result = checkClip(p, *c); result.failed())
                    return result;
            }
            edit::sortClips(p);
            return juce::Result::ok();
        } });

    r.add({ "clips.remove", "Delete clips", "Removes clips from the playlist.", { listParam("ids", "Clip ids.").asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            const auto list = a.ids("ids");
            const std::set<Id> ids(list.begin(), list.end());
            std::erase_if(p.clips.edit(), [&](const Clip& c) { return ids.contains(c.id); });
            return juce::Result::ok();
        } });

    r.add({ "clip.split", "Split clip", "Cuts a clip in two without touching its source.", {
        idParam("clip", "Clip id.").asRequired(), integerParam("at", "Song position in ticks.", 0, maxTick).asRequired() },
        [](Project& p, const Args& a, juce::var& out) {
            auto& clips = p.clips.edit();
            auto* c = findById(clips, a.id("clip"));
            if (c == nullptr)
                return edit::missing("clip", a.id("clip"));
            const int at = a.integer("at");
            if (at <= c->start || at >= c->end())
                return juce::Result::fail("The split position is outside the clip");
            auto right = *c;
            right.id = p.newId();
            const int cut = at - c->start;
            right.start = at;
            right.length -= cut;
            if (c->kind == ClipKind::audio)
                right.audioOffset += cut * 60.0 / (p.bpm * ticksPerBeat) * p.speedOf(*c);
            else
                right.offset = std::min(maxTick, right.offset + cut);
            c->length = cut;
            c->fadeIn = std::min(c->fadeIn, cut); // each half keeps the fade at its outer end
            c->fadeOut = right.fadeIn = 0;
            right.fadeOut = std::min(right.fadeOut, right.length);
            out = makeArgs({ { "id", right.id } });
            clips.push_back(right);
            edit::sortClips(p);
            return juce::Result::ok();
        } });
}

} // namespace sonarium
