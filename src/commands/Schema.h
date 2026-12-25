#pragma once

#include "shared/Units.h"

#include <juce_core/juce_core.h>

#include <cmath>
#include <initializer_list>
#include <vector>

namespace sonarium {

/** One typed argument of a command. Used to validate calls and to describe them to agents. */
struct Param {
    enum class Type { integer, number, boolean, string, colour, id, object, list };

    juce::String name;
    Type type;
    juce::String description;
    bool required = false;
    double min = 0.0, max = 0.0; // integer and number, when max > min
    juce::StringArray choices;   // string
    std::vector<Param> items;    // list: fields of each element; empty means a list of ids

    Param asRequired() const { auto p = *this; p.required = true; return p; }
    Param oneOf(juce::StringArray values) const { auto p = *this; p.choices = std::move(values); return p; }
};

Param integerParam(const char* name, const char* description, int min, int max);
Param numberParam(const char* name, const char* description, double min, double max);
Param booleanParam(const char* name, const char* description);
Param stringParam(const char* name, const char* description);
Param colourParam();
Param idParam(const char* name, const char* description);
Param objectParam(const char* name, const char* description);
Param listParam(const char* name, const char* description, std::vector<Param> items = {});

/** Checks presence, types and ranges, and rejects unknown arguments. */
juce::Result validateArgs(const std::vector<Param>& params, const juce::var& args);

/** The parameters as a JSON Schema object. */
juce::var schemaFor(const std::vector<Param>& params);

/** Reads validated arguments. */
class Args {
public:
    explicit Args(const juce::var& source) : object(source) {}

    bool has(const char* name) const { return object.hasProperty(name); }
    const juce::var& operator[](const char* name) const { return object[name]; }
    Id id(const char* name) const { return integer(name); }
    int integer(const char* name, int fallback = 0) const { return juce::roundToInt(juce::jlimit(-2147483647.0, 2147483647.0, real(name, fallback))); }
    float number(const char* name, float fallback = 0.0f) const { return (float) juce::jlimit(-1.0e30, 1.0e30, real(name, fallback)); }
    /** Files may hold anything, so what is not a finite number counts as missing. */
    double real(const char* name, double fallback = 0.0) const {
        const double value = has(name) ? (double) object[name] : fallback;
        return std::isfinite(value) ? value : fallback;
    }
    bool flag(const char* name, bool fallback = false) const { return has(name) ? (bool) object[name] : fallback; }
    juce::String text(const char* name, const juce::String& fallback = {}) const { return has(name) ? object[name].toString() : fallback; }
    std::vector<Id> ids(const char* name) const;
    const juce::Array<juce::var>& list(const char* name) const;

    /** Overwrites `target` only if the argument was given. */
    void update(const char* name, int& target) const { target = integer(name, target); }
    void update(const char* name, float& target) const { target = number(name, target); }
    void update(const char* name, double& target) const { target = real(name, target); }
    void update(const char* name, bool& target) const { target = flag(name, target); }
    void update(const char* name, juce::String& target) const { target = text(name, target); }
    void updateColour(juce::uint32& target) const;

private:
    juce::var object;
};

/** Builds an argument object: makeArgs({ { "channel", 3 }, { "volume", 0.5 } }). */
juce::var makeArgs(std::initializer_list<std::pair<const char*, juce::var>> values);
juce::var makeIdList(const std::vector<Id>& ids);

juce::String colourToText(juce::uint32 argb);
juce::uint32 colourFromText(const juce::String& text, juce::uint32 fallback);

} // namespace sonarium
