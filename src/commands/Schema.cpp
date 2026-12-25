#include "commands/Schema.h"

namespace sonarium {

using Type = Param::Type;

Param integerParam(const char* name, const char* description, int min, int max) { return { name, Type::integer, description, false, (double) min, (double) max, {}, {} }; }
Param numberParam(const char* name, const char* description, double min, double max) { return { name, Type::number, description, false, min, max, {}, {} }; }
Param booleanParam(const char* name, const char* description) { return { name, Type::boolean, description, false, 0, 0, {}, {} }; }
Param stringParam(const char* name, const char* description) { return { name, Type::string, description, false, 0, 0, {}, {} }; }
Param colourParam() { return { "colour", Type::colour, "Colour as #RRGGBB.", false, 0, 0, {}, {} }; }
Param idParam(const char* name, const char* description) { return { name, Type::id, description, false, 0, 0, {}, {} }; }
Param objectParam(const char* name, const char* description) { return { name, Type::object, description, false, 0, 0, {}, {} }; }
Param listParam(const char* name, const char* description, std::vector<Param> items) { return { name, Type::list, description, false, 0, 0, {}, std::move(items) }; }

static bool isNumber(const juce::var& v) { return v.isInt() || v.isInt64() || (v.isDouble() && std::isfinite((double) v)); }
static bool isWhole(const juce::var& v) { return isNumber(v) && std::abs((double) v) < 2147483648.0 && std::floor((double) v) == (double) v; }

static juce::Result validateValue(const Param& p, const juce::var& value) {
    const auto fail = [&](const juce::String& expected) { return juce::Result::fail("'" + p.name + "' must be " + expected); };

    switch (p.type) {
        case Type::integer:
        case Type::number:
            if (p.type == Type::integer ? ! isWhole(value) : ! isNumber(value))
                return fail(p.type == Type::integer ? "a whole number" : "a number");
            if (p.max > p.min && ((double) value < p.min - 1.0e-6 || (double) value > p.max + 1.0e-6))
                return fail("between " + juce::String(p.min) + " and " + juce::String(p.max));
            break;
        case Type::id:
            if (! isWhole(value) || (double) value < 0)
                return fail("an id");
            break;
        case Type::boolean:
            if (! value.isBool())
                return fail("true or false");
            break;
        case Type::string:
            if (! value.isString())
                return fail("text");
            if (! p.choices.isEmpty() && ! p.choices.contains(value.toString()))
                return fail("one of: " + p.choices.joinIntoString(", "));
            break;
        case Type::colour: {
            const auto text = value.toString();
            if (! value.isString() || text.length() != 7 || text[0] != '#' || ! text.substring(1).containsOnly("0123456789abcdefABCDEF"))
                return fail("a colour such as #3AA7E0");
            break;
        }
        case Type::object:
            if (value.getDynamicObject() == nullptr)
                return fail("an object");
            break;
        case Type::list:
            if (! value.isArray())
                return fail("a list");
            for (const auto& item : *value.getArray()) {
                if (p.items.empty()) {
                    if (! isWhole(item))
                        return fail("a list of ids");
                } else if (const auto r = validateArgs(p.items, item); r.failed()) {
                    return juce::Result::fail("In '" + p.name + "': " + r.getErrorMessage());
                }
            }
            break;
    }
    return juce::Result::ok();
}

juce::Result validateArgs(const std::vector<Param>& params, const juce::var& args) {
    const auto* object = args.getDynamicObject();
    if (object == nullptr && ! args.isVoid())
        return juce::Result::fail("Arguments must be an object");
    if (object != nullptr)
        for (const auto& property : object->getProperties())
            if (std::none_of(params.begin(), params.end(), [&](const Param& p) { return p.name == property.name.toString(); }))
                return juce::Result::fail("Unknown argument '" + property.name + "'");
    for (const auto& p : params) {
        if (object == nullptr || ! object->hasProperty(p.name)) {
            if (p.required)
                return juce::Result::fail("Missing argument '" + p.name + "'");
        } else if (const auto r = validateValue(p, object->getProperty(p.name)); r.failed()) {
            return r;
        }
    }
    return juce::Result::ok();
}

static juce::var schemaForValue(const Param& p) {
    auto* o = new juce::DynamicObject();
    const juce::var result(o);
    switch (p.type) {
        case Type::integer: case Type::id: o->setProperty("type", "integer"); break;
        case Type::number: o->setProperty("type", "number"); break;
        case Type::boolean: o->setProperty("type", "boolean"); break;
        case Type::string: o->setProperty("type", "string"); break;
        case Type::colour: o->setProperty("type", "string"); o->setProperty("pattern", "^#[0-9A-Fa-f]{6}$"); break;
        case Type::object: o->setProperty("type", "object"); break;
        case Type::list: {
            o->setProperty("type", "array");
            o->setProperty("items", p.items.empty() ? makeArgs({ { "type", "integer" } }) : schemaFor(p.items));
            break;
        }
    }
    if (p.description.isNotEmpty())
        o->setProperty("description", p.description);
    if (p.max > p.min) {
        o->setProperty("minimum", p.min);
        o->setProperty("maximum", p.max);
    }
    if (! p.choices.isEmpty())
        o->setProperty("enum", juce::var(p.choices));
    return result;
}

juce::var schemaFor(const std::vector<Param>& params) {
    auto* properties = new juce::DynamicObject();
    const juce::var propertiesVar(properties);
    juce::Array<juce::var> required;
    for (const auto& p : params) {
        properties->setProperty(p.name, schemaForValue(p));
        if (p.required)
            required.add(p.name);
    }
    return makeArgs({ { "type", "object" }, { "properties", propertiesVar }, { "required", required }, { "additionalProperties", false } });
}

std::vector<Id> Args::ids(const char* name) const {
    std::vector<Id> result;
    for (const auto& item : list(name))
        result.push_back((int) item);
    return result;
}

const juce::Array<juce::var>& Args::list(const char* name) const {
    static const juce::Array<juce::var> none;
    const auto* array = object[name].getArray();
    return array != nullptr ? *array : none;
}

void Args::updateColour(juce::uint32& target) const {
    if (has("colour"))
        target = colourFromText(object["colour"].toString(), target);
}

juce::var makeArgs(std::initializer_list<std::pair<const char*, juce::var>> values) {
    auto* object = new juce::DynamicObject();
    for (const auto& [name, value] : values)
        object->setProperty(name, value);
    return juce::var(object);
}

juce::var makeIdList(const std::vector<Id>& ids) {
    juce::Array<juce::var> list;
    for (const auto id : ids)
        list.add(id);
    return list;
}

juce::String colourToText(juce::uint32 argb) {
    return "#" + juce::String::toHexString((int) (argb & 0xffffff)).paddedLeft('0', 6).toUpperCase();
}

juce::uint32 colourFromText(const juce::String& text, juce::uint32 fallback) {
    return text.startsWithChar('#') ? 0xff000000u | (juce::uint32) text.substring(1).getHexValue32() : fallback;
}

} // namespace sonarium
