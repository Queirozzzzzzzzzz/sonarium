#pragma once

#include "commands/Commands.h"

namespace sonarium {

/** A list of commands applied as one undoable step: the format an AI agent answers with.

        [ { "command": "channel.add", "args": { "instrument": "synth" }, "as": "lead" },
          { "command": "notes.add", "args": { "pattern": "$pattern", "channel": "$lead", "notes": [...] } } ]

    "as" names the id a command returns; "$name" refers to it later. "$name.device" reads another
    field of the result. Predefined names: $master, $pattern (the first), $track1, $track2 and so on. */
namespace CommandScript {

struct Outcome {
    juce::Result status = juce::Result::ok(); // on failure, names the command that failed
    int executed = 0;
    juce::var names; // every name defined by the script
};

/** Applies all commands or none. */
Outcome run(ProjectStore&, const juce::var& script, const juce::String& undoLabel);

} // namespace CommandScript
} // namespace sonarium
