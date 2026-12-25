#include "ai/CommandScript.h"

namespace sonarium::CommandScript {

/** Replaces "$name" strings anywhere inside `value`. Returns a new value; the script is not changed. */
static juce::var substitute(const juce::var& value, const juce::DynamicObject& names, juce::String& unknown) {
    if (const auto* list = value.getArray()) {
        juce::Array<juce::var> result;
        for (const auto& item : *list)
            result.add(substitute(item, names, unknown));
        return result;
    }
    if (const auto* object = value.getDynamicObject()) {
        auto* result = new juce::DynamicObject();
        const juce::var holder(result);
        for (const auto& property : object->getProperties())
            result->setProperty(property.name, substitute(property.value, names, unknown));
        return holder;
    }
    if (value.isString() && value.toString().startsWithChar('$')) {
        const auto name = value.toString().substring(1);
        if (names.hasProperty(name))
            return names.getProperty(name);
        unknown = name;
    }
    return value;
}

Outcome run(ProjectStore& store, const juce::var& script, const juce::String& undoLabel) {
    Outcome outcome;
    const auto* commands = script.isArray() ? script.getArray() : script["commands"].getArray();
    if (commands == nullptr) {
        outcome.status = juce::Result::fail("A script is a list of commands");
        return outcome;
    }

    auto* names = new juce::DynamicObject();
    outcome.names = juce::var(names);
    const auto& project = store.project();
    names->setProperty("master", project.master().id);
    names->setProperty("pattern", project.patterns.front().id);
    for (size_t i = 0; i < project.tracks.size(); ++i)
        names->setProperty("track" + juce::String((int) i + 1), project.tracks[i].id);

    CommandDispatcher dispatcher(store);
    store.beginTransaction(undoLabel);
    for (const auto& entry : *commands) {
        const auto name = entry["command"].toString();
        juce::String unknown;
        const auto args = substitute(entry["args"], *names, unknown);
        const auto result = unknown.isEmpty() ? dispatcher.run(name, args)
                                              : CommandResult { juce::Result::fail("Unknown name '$" + unknown + "'"), {} };
        if (! result.ok()) {
            store.rollbackTransaction();
            outcome.status = juce::Result::fail("Command " + juce::String(outcome.executed + 1) + " (" + name + "): " + result.error());
            return outcome;
        }
        if (const auto alias = entry["as"].toString(); alias.isNotEmpty() && result.output.getDynamicObject() != nullptr) {
            names->setProperty(alias, result.output["id"]);
            for (const auto& property : result.output.getDynamicObject()->getProperties())
                names->setProperty(alias + "." + property.name, property.value);
        }
        ++outcome.executed;
    }
    store.commitTransaction();
    return outcome;
}

} // namespace sonarium::CommandScript
