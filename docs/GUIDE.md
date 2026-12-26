# Guide

## A first song

- **Start.** File > New from template has beats and songs to build on. A new project has a drum kit and a synth. File > Save as template keeps your own setup.
- **Make a beat.** Click steps in the channel rack (F6). Right click removes them. Drag a sound from the browser into the rack to add a channel.
- **Write notes.** Select the synth channel and open the piano roll (F7). Click to add a note, drag it to move it, drag its right edge to change its length, right click to delete it.
- **Make more patterns.** The button at the top shows the pattern you are editing. The plus next to it adds one.
- **Arrange.** Open the playlist (F5), pick a pattern in its list and click where it should play.
- **Listen.** PAT plays the current pattern, SONG plays the playlist. The space bar starts and pauses.
- **Mix.** The number in each channel row chooses its mixer track. Effects go into the slots on the right of the mixer (F9).
- **Finish.** Save with Ctrl+S. Export to WAV, FLAC or MP3 with Ctrl+R.

## Everywhere

- **Knobs and faders:** drag up or down, hold Ctrl for small steps. Double click goes back to the default. Right click to type a value or to create an automation clip.
- **Lights:** click to mute, right click to solo.
- **Scrolling:** the wheel moves up and down, with Shift sideways. Ctrl and the wheel zoom, Alt and the wheel change the height of the rows. Drag with the middle button to move the view.
- **Windows:** drag a title bar to an edge to dock the window there. View > Reset window layout brings everything back.
- **Look:** the View menu has Windows 7 Aero mode, a dark theme, a flat black theme and accent colours.
- **Undo:** Ctrl+Z. Right click the undo button to go back several steps at once.

## Piano roll and playlist

- **Select** by dragging with Ctrl held, or with the select tool. Ctrl and a click add to the selection.
- **Copy** by dragging with Shift held, or with Ctrl+C and Ctrl+V. Ctrl+B repeats the selection right after itself.
- **Delete** with a right click; keep the button down to wipe over several. In the playlist, the small arrow in a clip opens its menu.
- **Fine positions:** hold Alt to ignore the grid.
- **Hi-hats:** right click the closed and the open hat, Cut group > Group 1. Each now ends the other, like a real one.
- **Sliding notes:** switch on Mono in the instrument, turn up Glide and let two notes overlap.
- **Arrow keys** move the selected notes, with Ctrl by an octave.
- **Loop a part of the song:** drag along the ruler with the right button. Click there with the right button to set a marker.
- **Automation:** click a curve to add a point, drag points, right click to remove them. Alt and drag bends the line between two points.

## Recording

- Right click the record button to choose what to record, then press it and play.
- **Notes** from a MIDI keyboard, or from the letter keys after Ctrl+T, go into the current pattern.
- **Audio** goes into the playlist. Choose the input in Options > Settings > Audio and MIDI first.
- **Knob movements** while the song plays become automation clips. So does the pitch wheel of a MIDI keyboard, for the selected channel.
  Recording over an older curve replaces just that part.

## Vocals

- Sonarium can rap, sing and speak lyrics. The voices are installed once with the script install_vocals.ps1; Options > Vocal engines shows what is there.
- **Start:** open the Vocals window (F3), add a vocal track with the plus, press Lyrics and write one line for each phrase. Hyphens divide a word into syllables: le-ga-cy.
- **Rhythm:** begin with even syllables, or let the words take the notes of a channel. Drag a syllable to change its time and pitch, its right edge to change its length. Shift moves the whole phrase.
- **Render** makes the audio of everything that is new or was changed, while you go on working. The takes are audio clips in the playlist, and effects go on their mixer track.
- **New take** renders the selected phrases once more, with a different result. The light of a phrase is green when it is ready and yellow when it was changed since.
- **A word sounds wrong?** Select it and write its sounds, such as L EH1 G AH0 S IY0.

## MIDI devices

- A MIDI device works as soon as it is plugged in. Options > Settings > Audio and MIDI can switch it off.
- Notes play the selected channel. The sustain pedal holds them, the pitch wheel bends them by up to two semitones.
- Right click a knob, choose "Link to a MIDI controller" and move a knob on your device. From then on it moves the one on the screen.

## Sounds and plugins

- **Slicer:** right click a sampler channel that holds a drum loop and choose "Slice this loop".
- **Long notes from a short sound:** set Loop to Forward in the sampler and drag the markers over the waveform.
- **Sidechain:** open a compressor and let it listen to the track with the kick.
- **Your own folders** appear in the browser after Options > Sample folders.
- **VST3 plugins** appear in the browser and in the menus after Options > VST3 plugins > Scan.

## If something is wrong

- **No sound:** look at the device in Options > Settings > Audio and MIDI, and at the lights of the channel and its mixer track.
- **Crackling:** choose a larger buffer in the audio settings.
- **After a crash,** Sonarium offers the recovery copy at the next start.
