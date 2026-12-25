#pragma once

#include "commands/Commands.h"

namespace sonarium {

/** A list of commands applied as one undoable step: the format an AI agent answers with.

        [ { "command": "channel.add", "args": { "instrument": "synth" }, "as": "lead" },
          ["pattern.write", { "parts": [ { "channel": "$lead", "notes": "D5:4 F#5" } ] }, "verse"] ]

    The second form is a shorter way to write the first: name, arguments, "as". "as" names the id a command
    returns; "$name" refers to it later. "$name.device" reads another field of the result. Predefined
    names: $master, $pattern (the first), $track1, $track2 and so on. Whatever is in the project can be
    used by its own name: $channel:Kick, $channel:Kick.device, $mixer:Drums, $mixer:Drums.effect1,
    $pattern:Verse, $track:Lead, $sample:Rain, $automation:Sweep, and $preset:Dew Pluck for "params". */
namespace CommandScript {

struct Outcome {
    juce::Result status = juce::Result::ok(); // on failure, names the command that failed
    int executed = 0;
    juce::var names; // every name defined by the script
};

using Runner = std::function<CommandResult(const juce::String& name, const juce::var& args)>;

/** Applies all commands or none. `runner` replaces a plain dispatcher; audio files with a relative path are
    looked up in `folder` if it is given. */
Outcome run(ProjectStore&, const juce::var& script, const juce::String& undoLabel, const Runner& runner = {}, const juce::File& folder = {});

} // namespace CommandScript
} // namespace sonarium
