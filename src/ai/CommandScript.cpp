#include "ai/CommandScript.h"

#include "project/FactoryContent.h"
#include "project/Presets.h"

namespace sonarium::CommandScript {

using juce::String;
using juce::var;

/** The one item of this name. Otherwise explains what there is. */
template <typename List>
static const auto* findNamed(const List& items, const String& kind, const String& name, String& problem) {
    const typename List::value_type* found = nullptr;
    juce::StringArray names;
    int count = 0;
    for (const auto& item : items) {
        names.addIfNotAlreadyThere(item.name);
        if (item.name == name) {
            found = &item;
            ++count;
        }
    }
    if (count > 1) {
        problem = String(count) + " " + kind + "s are called '" + name + "'; use the id";
        return static_cast<decltype(found)>(nullptr);
    }
    if (found == nullptr) {
        const int more = names.size() - 40;
        names.removeRange(40, names.size());
        problem = "There is no " + kind + " called '" + name + "'" + (names.isEmpty() ? String() : ". There is: " + names.joinIntoString(", ") + (more > 0 ? "..." : ""));
    }
    return found;
}

/** Finds "channel:Kick" and the like. */
static var lookUp(const Project& project, const String& reference, String& problem) {
    const auto kind = reference.upToFirstOccurrenceOf(":", false, false);
    const auto name = reference.fromFirstOccurrenceOf(":", false, false);
    const auto idOf = [&](const auto& items, const char* title) -> var {
        const auto* item = findNamed(items, title, name, problem);
        return item != nullptr ? var(item->id) : var();
    };
    if (kind == "channel") {
        if (name.endsWith(".device")) {
            const auto* channel = findNamed(project.channels, kind, name.dropLastCharacters(7), problem);
            return channel != nullptr ? var(channel->instrument.id) : var();
        }
        return idOf(project.channels, "channel");
    }
    if (kind == "mixer") {
        const auto suffix = name.fromLastOccurrenceOf(".effect", false, false);
        if (const int number = name.contains(".effect") ? suffix.getIntValue() : 0; number > 0) {
            const auto* track = findNamed(project.mixer, "mixer track", name.upToLastOccurrenceOf(".effect", false, false), problem);
            if (track != nullptr && number <= (int) track->effects.size())
                return track->effects[(size_t) number - 1].id;
            if (track != nullptr)
                problem = track->name + " has " + String((int) track->effects.size()) + " effects";
            return {};
        }
        return idOf(project.mixer, "mixer track");
    }
    if (kind == "pattern") return idOf(project.patterns, "pattern");
    if (kind == "track") return idOf(project.tracks, "playlist track");
    if (kind == "sample") return idOf(project.samples, "sample");
    if (kind == "automation") return idOf(project.automations, "automation");
    if (kind == "marker") return idOf(project.markers, "marker");
    if (kind == "vocal") return idOf(project.vocals, "vocal track");
    if (kind == "preset") {
        std::vector<Presets::Preset> all;
        for (const auto& type : deviceTypes())
            for (auto& preset : Presets::list(type.id))
                all.push_back(std::move(preset));
        const auto* preset = findNamed(all, kind, name, problem);
        return preset != nullptr ? preset->params.clone() : var();
    }
    problem = "Unknown name '$" + reference + "'";
    return {};
}

/** Replaces "$name" strings anywhere inside `value`. Returns a new value; the script is not changed. */
static var substitute(const var& value, const juce::DynamicObject& names, const Project& project, String& problem) {
    if (const auto* list = value.getArray()) {
        juce::Array<var> result;
        for (const auto& item : *list)
            result.add(substitute(item, names, project, problem));
        return result;
    }
    if (const auto* object = value.getDynamicObject()) {
        auto* result = new juce::DynamicObject();
        const var holder(result);
        for (const auto& property : object->getProperties())
            result->setProperty(property.name, substitute(property.value, names, project, problem));
        return holder;
    }
    if (value.isString() && value.toString().startsWithChar('$') && problem.isEmpty()) {
        const auto name = value.toString().substring(1);
        if (names.hasProperty(name))
            return names.getProperty(name);
        return lookUp(project, name, problem);
    }
    return value;
}

/** Audio files may be named relative to the script, so that a song can be moved as a folder. */
static void resolveFiles(const var& args, const juce::File& folder) {
    auto* object = args.getDynamicObject();
    if (object == nullptr || folder == juce::File())
        return;
    for (const auto* name : { "sample", "path" })
        if (const auto path = object->getProperty(name); path.isString() && path.toString().isNotEmpty()
            && ! path.toString().startsWith(FactoryContent::prefix) && ! juce::File::isAbsolutePath(path.toString()))
            object->setProperty(name, folder.getChildFile(path.toString()).getFullPathName());
}

namespace {
struct Entry { String command, alias; var args; };
}

static juce::Result readEntry(const var& source, Entry& entry) {
    const auto malformed = juce::Result::fail(R"(Write { "command": name, "args": {...}, "as": name } or [name, {...}, name])");
    if (const auto* list = source.getArray()) {
        if (list->isEmpty() || list->size() > 3 || ! (*list)[0].isString() || (list->size() == 3 && ! (*list)[2].isString()))
            return malformed;
        entry = { (*list)[0].toString(), list->size() == 3 ? (*list)[2].toString() : String(), list->size() > 1 ? (*list)[1] : var() };
        return juce::Result::ok();
    }
    const auto* object = source.getDynamicObject();
    if (object == nullptr || ! source["command"].isString())
        return malformed;
    for (const auto& property : object->getProperties())
        if (const auto name = property.name.toString(); name != "command" && name != "args" && name != "as")
            return juce::Result::fail("Unknown field '" + name + "' beside 'command', 'args' and 'as'");
    entry = { source["command"].toString(), source["as"].toString(), source["args"] };
    return juce::Result::ok();
}

Outcome run(ProjectStore& store, const var& script, const String& undoLabel, const Runner& runner, const juce::File& folder) {
    Outcome outcome;
    const auto* commands = script.isArray() ? script.getArray() : script["commands"].getArray();
    if (commands == nullptr) {
        outcome.status = juce::Result::fail("A script is a list of commands");
        return outcome;
    }

    auto* names = new juce::DynamicObject();
    outcome.names = var(names);
    const auto& project = store.project();
    names->setProperty("master", project.master().id);
    names->setProperty("pattern", project.patterns.front().id);
    for (size_t i = 0; i < project.tracks.size(); ++i)
        names->setProperty("track" + String((int) i + 1), project.tracks[i].id);

    CommandDispatcher dispatcher(store);
    store.beginTransaction(undoLabel);
    for (const auto& source : *commands) {
        Entry entry;
        CommandResult result;
        result.status = readEntry(source, entry);
        if (result.ok()) {
            String problem;
            const auto args = substitute(entry.args, *names, store.project(), problem);
            resolveFiles(args, folder);
            result = problem.isNotEmpty() ? CommandResult { juce::Result::fail(problem), {} }
                   : runner != nullptr    ? runner(entry.command, args) : dispatcher.run(entry.command, args);
        }
        if (! result.ok()) {
            store.rollbackTransaction();
            outcome.status = juce::Result::fail("Command " + String(outcome.executed + 1) + " (" + entry.command + (entry.alias.isNotEmpty() ? " as " + entry.alias : String()) + "): " + result.error());
            return outcome;
        }
        if (entry.alias.isNotEmpty() && result.output.getDynamicObject() != nullptr) {
            names->setProperty(entry.alias, result.output["id"]);
            for (const auto& property : result.output.getDynamicObject()->getProperties())
                names->setProperty(entry.alias + "." + property.name, property.value);
        }
        ++outcome.executed;
    }
    store.commitTransaction();
    return outcome;
}

} // namespace sonarium::CommandScript
