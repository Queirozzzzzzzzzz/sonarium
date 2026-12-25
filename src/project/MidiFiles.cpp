#include "project/MidiFiles.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace sonarium::MidiFiles {

juce::Result read(const juce::File& file, Content& content) {
    juce::FileInputStream stream(file);
    juce::MidiFile midi;
    if (! stream.openedOk() || ! midi.readFrom(stream))
        return juce::Result::fail("Could not read " + file.getFileName() + " as a MIDI file");
    if (midi.getTimeFormat() <= 0)
        return juce::Result::fail("MIDI files with SMPTE timing are not supported");
    const double scale = (double) ticksPerBeat / midi.getTimeFormat();

    for (int t = 0; t < midi.getNumTracks(); ++t) {
        auto sequence = *midi.getTrack(t);
        sequence.updateMatchedPairs();
        std::map<int, Track> byChannel; // type 0 files keep all channels in one track
        juce::String trackName;
        for (const auto* event : sequence) {
            const auto& m = event->message;
            if (m.isTempoMetaEvent() && content.bpm == 0.0)
                content.bpm = 60.0 / m.getTempoSecondsPerQuarterNote();
            else if (m.isTrackNameEvent())
                trackName = m.getTextFromTextMetaEvent();
            else if (m.isNoteOn()) {
                if (m.getTimeStamp() * scale > 1.0e8) { // damaged: more than ten hours
                    content.complete = false;
                    continue;
                }
                const double end = event->noteOffObject != nullptr ? event->noteOffObject->message.getTimeStamp()
                                                                   : m.getTimeStamp() + midi.getTimeFormat() / 4.0;
                Note n;
                n.start = juce::roundToInt(m.getTimeStamp() * scale);
                n.length = std::max(1, juce::roundToInt(std::min(end * scale, 1.1e8)) - n.start);
                n.key = m.getNoteNumber();
                n.velocity = m.getFloatVelocity();
                byChannel[m.getChannel()].notes.push_back(n);
            }
        }
        for (auto& [channel, track] : byChannel) {
            track.name = trackName.isNotEmpty() ? trackName : (channel == 10 ? juce::String("Drums") : "MIDI " + juce::String(channel));
            content.tracks.push_back(std::move(track));
        }
    }
    return content.tracks.empty() ? juce::Result::fail(file.getFileName() + " contains no notes") : juce::Result::ok();
}

static juce::Result write(const Project& project, const juce::File& file, const std::function<NoteList(Id)>& notesOf) {
    juce::MidiFile midi;
    midi.setTicksPerQuarterNote(ticksPerBeat);
    juce::MidiMessageSequence tempo;
    tempo.addEvent(juce::MidiMessage::tempoMetaEvent(juce::roundToInt(60.0e6 / project.bpm)));
    tempo.addEvent(juce::MidiMessage::timeSignatureMetaEvent(project.beatsPerBar, 4));
    midi.addTrack(tempo);

    int midiChannel = 1;
    for (const auto& channel : project.channels) {
        const auto notes = notesOf(channel.id);
        if (notes.empty())
            continue;
        juce::MidiMessageSequence track;
        track.addEvent(juce::MidiMessage::textMetaEvent(3, channel.name));
        for (const auto& n : notes) {
            track.addEvent(juce::MidiMessage::noteOn(midiChannel, n.key, juce::jmax(1.0f / 127.0f, n.velocity)), n.start);
            track.addEvent(juce::MidiMessage::noteOff(midiChannel, n.key), n.end());
        }
        track.sort();
        midi.addTrack(track);
        midiChannel = midiChannel % 16 + 1;
    }
    if (midi.getNumTracks() < 2)
        return juce::Result::fail("There are no notes to export");

    juce::TemporaryFile temporary(file);
    {
        juce::FileOutputStream stream(temporary.getFile());
        if (! stream.openedOk() || ! midi.writeTo(stream))
            return juce::Result::fail("Could not write " + file.getFullPathName());
    }
    return temporary.overwriteTargetFileWithTemporary() ? juce::Result::ok() : juce::Result::fail("Could not write " + file.getFullPathName());
}

juce::Result writePattern(const Project& project, const Pattern& pattern, const juce::File& file) {
    return write(project, file, [&](Id channel) { return pattern.notesFor(channel); });
}

NoteList arrangedNotes(const Project& project, Id channel) {
    NoteList result;
    for (const auto& clip : *project.clips) {
        const auto* track = project.findTrack(clip.track);
        const auto* pattern = clip.kind == ClipKind::pattern ? project.findPattern(clip.source) : nullptr;
        if (pattern == nullptr || clip.mute || track == nullptr || track->mute)
            continue;
        const int loop = pattern->lengthInTicks(project.beatsPerBar);
        for (int base = clip.start - clip.offset % loop; base < clip.end(); base += loop)
            for (auto n : pattern->notesFor(channel)) {
                n.start += base;
                if (n.start < clip.start || n.start >= clip.end())
                    continue;
                n.length = std::min(n.length, clip.end() - n.start);
                result.push_back(n);
            }
    }
    std::sort(result.begin(), result.end(), [](const Note& a, const Note& b) { return std::tie(a.start, a.key) < std::tie(b.start, b.key); });
    return result;
}

juce::Result writeSong(const Project& project, const juce::File& file) {
    return write(project, file, [&](Id channel) { return arrangedNotes(project, channel); });
}

} // namespace sonarium::MidiFiles
