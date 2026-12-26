#pragma once

#include "commands/Schema.h"
#include "core/ProjectStore.h"

namespace sonarium {

/** A named, validated change to a project. The UI, the CLI and agents all go through these. */
struct Command {
    using Handler = std::function<juce::Result(Project&, const Args&, juce::var& output)>;

    juce::String name;        // "channel.add"
    juce::String label;       // shown in the undo menu: "Add channel"
    juce::String description; // for agents and documentation
    std::vector<Param> params;
    Handler run;
};

class CommandRegistry {
public:
    /** The built-in commands. */
    static const CommandRegistry& instance();

    const Command* find(const juce::String& name) const;
    const std::vector<Command>& all() const { return commands; }

    /** Every command and device type as machine-readable JSON. */
    juce::var describe() const;

    void add(Command command) { commands.push_back(std::move(command)); }

private:
    std::vector<Command> commands;
};

struct CommandResult {
    juce::Result status = juce::Result::ok();
    juce::var output; // for example { "id": 12 }

    bool ok() const { return status.wasOk(); }
    juce::String error() const { return status.getErrorMessage(); }
    Id id() const { return (int) output["id"]; }
};

/** Validates and runs commands against a store. */
class CommandDispatcher {
public:
    explicit CommandDispatcher(ProjectStore& s) : store(s) {}

    CommandResult run(const juce::String& name, const juce::var& args, const juce::String& mergeKey = {});

    ProjectStore& projectStore() { return store; }

private:
    ProjectStore& store;
};

// Registration, one function per domain file.
void registerProjectCommands(CommandRegistry&);
void registerChannelCommands(CommandRegistry&);
void registerPatternCommands(CommandRegistry&);
void registerMixerCommands(CommandRegistry&);
void registerPlaylistCommands(CommandRegistry&);
void registerVocalCommands(CommandRegistry&);

// Helpers shared by the handlers.
namespace edit {
juce::Result missing(const char* kind, Id id);
void sortNotes(NoteList&); // also keeps them inside the longest pattern
void sortClips(Project&);
Id addSample(Project&, const juce::String& path); // returns the existing sample if the path is known
Device makeDevice(Project&, const juce::String& type);
juce::Result applyParams(Device&, const juce::var& params);
Device* findDevice(Project&, Id);
void forgetLostTakes(Project&); // of vocal phrases whose clip or playlist track is gone
void removeAutomationsOf(Project&, const std::vector<Id>& targets); // with their clips and MIDI controllers
void removeAutomationsIf(Project&, const std::function<bool(const Automation&)>&);
/** Whether sound from `output` would come back to it if `track` fed it, through outputs or sends. */
bool createsFeedback(const Project&, Id track, Id output);
/** Puts an effect on a track, unless what it listens to would then depend on it. */
juce::Result insertEffect(Project&, Id track, Device, int index);

/** Moves the item with this id to another position; a position past the end means the end. */
template <typename T>
juce::Result moveTo(std::vector<T>& list, Id id, int index, const char* kind) {
    const auto found = std::find_if(list.begin(), list.end(), [&](const T& x) { return x.id == id; });
    if (found == list.end())
        return missing(kind, id);
    auto moved = std::move(*found);
    list.erase(found);
    list.insert(list.begin() + std::min(index, (int) list.size()), std::move(moved));
    return juce::Result::ok();
}
}

} // namespace sonarium
