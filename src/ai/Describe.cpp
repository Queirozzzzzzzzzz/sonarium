#include "ai/Describe.h"

#include "commands/Commands.h"
#include "core/Scales.h"
#include "project/FactoryContent.h"
#include "project/Presets.h"

namespace sonarium::Describe {

using juce::String;
using juce::StringArray;

static String numberText(double value) { return std::floor(value) == value ? String((juce::int64) value) : String(value, 3).trimCharactersAtEnd("0"); }

static String typeOf(const Param& p) {
    using Type = Param::Type;
    if (! p.choices.isEmpty())
        return "{" + p.choices.joinIntoString(",") + "}";
    switch (p.type) {
        case Type::integer:
        case Type::number: return p.max > p.min ? numberText(p.min) + ".." + (p.max >= 1.0e6 ? String() : numberText(p.max)) + (p.type == Type::integer ? "" : "f") : String("number");
        case Type::boolean: return "bool";
        case Type::string: return "text";
        case Type::colour: return "#RRGGBB";
        case Type::id: return "id";
        case Type::object: return "{id:value}";
        case Type::list: break;
    }
    if (p.items.empty())
        return "[ids]";
    StringArray fields;
    for (const auto& item : p.items)
        fields.add(item.name + (item.required ? "*:" : ":") + typeOf(item));
    return "[{" + fields.joinIntoString(" ") + "}]";
}

static String commandLine(const Command& c) {
    String line = c.name;
    for (const auto& p : c.params)
        line << " " << p.name << (p.required ? "*:" : ":") << typeOf(p);
    return line + " -- " + c.description + "\n";
}

static void explain(String& text, const std::vector<Param>& params, const String& indent) {
    for (const auto& p : params) {
        text << indent << p.name << (p.required ? "*: " : ": ") << (p.items.empty() ? typeOf(p) : String("list of")) << " -- " << p.description << "\n";
        explain(text, p.items, indent + "  ");
    }
}

static String deviceLine(const DeviceType& type) {
    String line = type.id + (type.kind == DeviceType::Kind::instrument ? " (instrument, " : " (effect, ") + type.name + ")";
    for (const auto& p : type.params) {
        line << " " << p.id << "=";
        if (! p.choices.isEmpty())
            line << p.choices[(int) p.defaultValue] << "{" << p.choices.joinIntoString(",") << "}";
        else
            line << numberText(p.defaultValue) << "(" << numberText(p.min) << ".." << numberText(p.max) << (p.unit.isNotEmpty() && p.unit != "%" ? p.unit : String()) << ")";
    }
    return line + "\n";
}

static String commands() {
    String text = "COMMANDS (* required, f fractions allowed, ticks: 960 per beat, 240 per step)\n";
    for (const auto& c : CommandRegistry::instance().all())
        text << commandLine(c);
    return text;
}

static String devices() {
    String text = "DEVICES (parameter=default(range); names of choices may be used as values)\n";
    for (const auto& type : deviceTypes())
        text << deviceLine(type);
    return text;
}

static String sounds() {
    String text = "SOUNDS (use as \"factory:Drums/Kick Deep.wav\")\n";
    std::map<String, StringArray> folders;
    const auto manifest = juce::JSON::parse(FactoryContent::textAsset("manifest.json"));
    if (const auto* list = manifest.getArray())
        for (const auto& item : *list)
            folders[item.toString().upToFirstOccurrenceOf("/", false, false)].add(item.toString().fromFirstOccurrenceOf("/", false, false).upToLastOccurrenceOf(".", false, false));
    for (const auto& [folder, names] : folders)
        text << folder << "/: " << names.joinIntoString(", ") << "\n";
    return text;
}

static String presets() {
    String text = "PRESETS (use as \"params\": \"$preset:Name\")\n";
    for (const auto& type : deviceTypes()) {
        StringArray names;
        for (const auto& p : Presets::list(type.id))
            names.add(p.name);
        if (! names.isEmpty())
            text << type.id << ": " << names.joinIntoString(", ") << "\n";
    }
    return text;
}

static String scales() {
    String text = "SCALES (semitones above the key)\n";
    for (const auto& s : scaleTypes()) {
        StringArray steps;
        for (const int i : s.intervals)
            steps.add(String(i));
        text << s.name << ": " << steps.joinIntoString(" ") << "\n";
    }
    return text;
}

String brief() { return commands() + "\n" + devices() + "\n" + sounds() + "\n" + presets() + "\n" + scales(); }

juce::Result details(const StringArray& names, String& text) {
    for (const auto& name : names) {
        const auto before = text.length();
        if (name == "commands") text << commands();
        if (name == "devices") text << devices();
        if (name == "sounds") text << sounds();
        if (name == "presets") text << presets();
        if (name == "scales") text << scales();
        for (const auto& c : CommandRegistry::instance().all())
            if (c.name == name || c.name.startsWith(name.trimCharactersAtEnd(".") + ".")) {
                text << c.name << " -- " << c.description << "\n";
                explain(text, c.params, "  ");
            }
        for (const auto& type : deviceTypes()) {
            if (type.id == name)
                text << deviceLine(type);
            for (const auto& p : Presets::list(type.id))
                if (p.name.equalsIgnoreCase(name))
                    text << p.name << " (" << type.id << "): " << juce::JSON::toString(p.params, true) << "\n";
        }
        if (text.length() == before)
            return juce::Result::fail("Nothing is called '" + name + "'. Try: SonariumCli describe --brief");
    }
    return juce::Result::ok();
}

} // namespace sonarium::Describe
