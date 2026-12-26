#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace sonarium {

/** Identifiers of everything in the menus that can have a keyboard shortcut. Shortcuts that users
    change are saved by these numbers: never renumber them. */
namespace app {
enum CommandId {
    newProject = 100, openProject, save, saveAs, saveWithSamples, openDemo, importMidi, exportMidi, exportAudio, quit, newEmptyProject, saveTemplate,
    undo = 200, redo, cut, copy, paste, duplicate, remove, selectAll, quantize,
    playPause = 300, stop, record, toggleMode, metronome, rewind, loop, followPlayback, typingKeyboard, panic, recordNotes, recordAudio, countIn, nextMarker, previousMarker, recordControls,
    addSampler = 400, addSynth, addPattern, addTrack, addMixerTrack, duplicatePattern, nextPattern, previousPattern, removePattern, addAutomation, addVocals,
    showPlaylist = 500, showChannelRack, showPianoRoll, showBrowser, showMixer, aeroMode, darkMode, resetLayout, closePanel, fullScreen, blackMode, showVocals,
    settings = 600, shortcuts, about, scanPlugins, sampleFolders, guide, vocalSettings
};
}

/** Editing actions that the front panel carries out. */
enum class EditAction { cut, copy, paste, duplicate, remove, selectAll, quantize };

} // namespace sonarium
