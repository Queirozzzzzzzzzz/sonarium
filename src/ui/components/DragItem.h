#pragma once

#include "shared/Units.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <optional>

namespace sonarium {

/** What is being dragged between panels. */
struct DragItem {
    enum class Type { sample, project, midi, pattern, automation, instrument, effect, device };
    Type type = Type::sample;
    juce::String value; // path, or device type
    Id id = 0;          // pattern, automation, or an effect that is in the mixer already
    juce::String label; // plugin name

    juce::var toVar() const {
        auto* object = new juce::DynamicObject();
        object->setProperty("sonarium", (int) type);
        object->setProperty("value", value);
        object->setProperty("id", id);
        object->setProperty("label", label);
        return object;
    }
    static std::optional<DragItem> from(const juce::var& v) {
        if (! v.hasProperty("sonarium"))
            return {};
        return DragItem { (Type) (int) v["sonarium"], v["value"].toString(), (int) v["id"], v["label"].toString() };
    }
    static std::optional<DragItem> from(const juce::DragAndDropTarget::SourceDetails& d) { return from(d.description); }
};

} // namespace sonarium
