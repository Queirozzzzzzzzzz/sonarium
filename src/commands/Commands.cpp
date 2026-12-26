#include "commands/Commands.h"

#include <algorithm>
#include <set>

namespace sonarium {

const CommandRegistry& CommandRegistry::instance() {
    static const auto registry = [] {
        CommandRegistry r;
        registerProjectCommands(r);
        registerChannelCommands(r);
        registerPatternCommands(r);
        registerMixerCommands(r);
        registerPlaylistCommands(r);
        registerVocalCommands(r);
        return r;
    }();
    return registry;
}

const Command* CommandRegistry::find(const juce::String& name) const {
    const auto found = std::find_if(commands.begin(), commands.end(), [&](const Command& c) { return c.name == name; });
    return found == commands.end() ? nullptr : &*found;
}

juce::var CommandRegistry::describe() const {
    juce::Array<juce::var> commandList, deviceList;
    for (const auto& c : commands)
        commandList.add(makeArgs({ { "name", c.name }, { "description", c.description }, { "parameters", schemaFor(c.params) } }));

    for (const auto& type : deviceTypes()) {
        juce::Array<juce::var> params;
        for (const auto& p : type.params) {
            auto v = makeArgs({ { "id", p.id }, { "name", p.name }, { "min", p.min }, { "max", p.max }, { "default", p.defaultValue } });
            if (p.unit.isNotEmpty())
                v.getDynamicObject()->setProperty("unit", p.unit);
            if (! p.choices.isEmpty())
                v.getDynamicObject()->setProperty("choices", juce::var(p.choices));
            params.add(v);
        }
        deviceList.add(makeArgs({ { "type", type.id }, { "name", type.name }, { "description", type.description },
                                  { "kind", type.kind == DeviceType::Kind::instrument ? "instrument" : "effect" }, { "params", params } }));
    }
    return makeArgs({ { "version", 1 }, { "ticksPerBeat", ticksPerBeat }, { "ticksPerStep", ticksPerStep },
                      { "commands", commandList }, { "devices", deviceList } });
}

CommandResult CommandDispatcher::run(const juce::String& name, const juce::var& args, const juce::String& mergeKey) {
    CommandResult result;
    const auto* command = CommandRegistry::instance().find(name);
    if (command == nullptr) {
        result.status = juce::Result::fail("Unknown command '" + name + "'");
        return result;
    }
    result.status = validateArgs(command->params, args);
    if (result.ok()) {
        const Args reader(args);
        result.status = store.apply(command->label, mergeKey, [&](Project& p) {
            const auto done = command->run(p, reader, result.output);
            edit::forgetLostTakes(p); // clips and tracks go away in many commands
            return done;
        });
    }
    return result;
}

namespace edit {

juce::Result missing(const char* kind, Id id) {
    return juce::Result::fail("There is no " + juce::String(kind) + " with id " + juce::String(id));
}

void sortNotes(NoteList& notes) {
    for (auto& n : notes) { // edits such as quantizing can go past the end of the longest pattern
        n.start = std::clamp(n.start, 0, maxPatternTicks);
        n.length = std::clamp(n.length, 1, maxPatternTicks);
    }
    std::sort(notes.begin(), notes.end(), [](const Note& a, const Note& b) {
        return std::tie(a.start, a.key, a.id) < std::tie(b.start, b.key, b.id);
    });
}

void sortClips(Project& p) {
    auto& clips = p.clips.edit();
    std::sort(clips.begin(), clips.end(), [](const Clip& a, const Clip& b) { return std::tie(a.start, a.id) < std::tie(b.start, b.id); });
}

Id addSample(Project& p, const juce::String& path) {
    for (const auto& s : p.samples)
        if (s.path.equalsIgnoreCase(path))
            return s.id;
    const auto fileName = path.replaceCharacter('\\', '/').fromLastOccurrenceOf("/", false, false);
    p.samples.push_back({ p.newId(), fileName.contains(".") ? fileName.upToLastOccurrenceOf(".", false, false) : fileName, path });
    return p.samples.back().id;
}

Device makeDevice(Project& p, const juce::String& type) {
    Device d;
    d.id = p.newId();
    d.type = type;
    if (const auto* t = findDeviceType(type))
        d.params = t->defaults();
    return d;
}

juce::Result applyParams(Device& device, const juce::var& params) {
    const auto* object = params.getDynamicObject();
    if (object == nullptr)
        return juce::Result::ok();
    const auto* type = findDeviceType(device.type);
    if (type == nullptr)
        return juce::Result::fail("Plugin parameters are edited in the plugin's own window");
    for (const auto& property : object->getProperties()) {
        const int index = type->indexOf(property.name.toString());
        if (index < 0) {
            juce::StringArray known;
            for (const auto& p : type->params)
                known.add(p.id);
            return juce::Result::fail(type->name + " has no parameter '" + property.name + "'. It has: " + known.joinIntoString(", "));
        }
        const auto& spec = type->params[(size_t) index];
        const auto& value = property.value;
        // Choices may be given by name, which is easier to read in scripts.
        const int choice = value.isString() ? spec.choices.indexOf(value.toString(), true) : -1;
        if (value.isString() ? choice < 0 : ! (value.isInt() || value.isInt64() || value.isDouble()))
            return juce::Result::fail("Invalid value for '" + property.name + "'" + (spec.choices.isEmpty() ? juce::String() : ". Choose from: " + spec.choices.joinIntoString(", ")));
        const auto number = value.isString() ? (float) choice : (float) (double) value;
        if (! std::isfinite(number) || number < spec.min - 1.0e-4f || number > spec.max + 1.0e-4f)
            return juce::Result::fail("'" + property.name + "' must be between " + juce::String(spec.min) + " and " + juce::String(spec.max));
        device.params[(size_t) index] = spec.constrain(number);
    }
    return juce::Result::ok();
}

Device* findDevice(Project& p, Id id) { return const_cast<Device*>(p.findDevice(id)); }

void forgetLostTakes(Project& p) {
    for (auto& v : p.vocals) {
        if (v.track != 0 && p.findTrack(v.track) == nullptr)
            v.track = 0;
        const auto lost = [&](const VocalPhrase& x) {
            const auto* clip = x.clip == 0 ? nullptr : p.findClip(x.clip);
            return x.clip != 0 && (clip == nullptr || clip->kind != ClipKind::audio);
        };
        if (std::any_of(v.phrases->begin(), v.phrases->end(), lost))
            for (auto& x : v.phrases.edit())
                if (lost(x)) {
                    x.clip = x.takeStart = x.takeLength = 0;
                    x.take.clear();
                }
    }
}

void removeAutomationsOf(Project& p, const std::vector<Id>& targets) {
    removeAutomationsIf(p, [&](const Automation& a) { return std::find(targets.begin(), targets.end(), a.target) != targets.end(); });
}

void removeAutomationsIf(Project& p, const std::function<bool(const Automation&)>& condition) {
    std::erase_if(p.controllers, [&](const ControllerLink& link) {
        Automation same;
        same.target = link.target;
        same.param = link.param;
        return condition(same);
    });
    std::vector<Id> removed;
    std::erase_if(p.automations, [&](const Automation& a) {
        if (! condition(a))
            return false;
        removed.push_back(a.id);
        return true;
    });
    if (! removed.empty())
        std::erase_if(p.clips.edit(), [&](const Clip& c) {
            return c.kind == ClipKind::automation && std::find(removed.begin(), removed.end(), c.source) != removed.end();
        });
}

bool createsFeedback(const Project& p, Id track, Id output) {
    std::set<Id> visited;
    std::vector<Id> next { output };
    while (! next.empty()) {
        const auto id = next.back();
        next.pop_back();
        if (id == track)
            return true;
        const auto* t = visited.insert(id).second ? p.findMixerTrack(id) : nullptr;
        if (t == nullptr)
            continue;
        next.push_back(t->output);
        for (const auto& s : t->sends)
            next.push_back(s.target);
        for (const auto& other : p.mixer) // tracks that listen to this one
            if (std::any_of(other.effects.begin(), other.effects.end(), [&](const Device& d) { return d.sidechain == id; }))
                next.push_back(other.id);
    }
    return false;
}

juce::Result insertEffect(Project& p, Id track, Device effect, int index) {
    auto* t = findById(p.mixer, track);
    if (t == nullptr)
        return missing("mixer track", track);
    if ((int) t->effects.size() >= maxEffects)
        return juce::Result::fail("This mixer track already has " + juce::String(maxEffects) + " effects");
    if (effect.sidechain == track)
        effect.sidechain = 0; // it hears its own track anyway
    if (effect.sidechain != 0 && createsFeedback(p, effect.sidechain, track))
        return juce::Result::fail(effect.displayName() + " listens to a track that " + t->name + " feeds");
    t->effects.insert(t->effects.begin() + std::min(index, (int) t->effects.size()), std::move(effect));
    return juce::Result::ok();
}

} // namespace edit
} // namespace sonarium
