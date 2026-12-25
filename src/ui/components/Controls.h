#pragma once

#include "core/DeviceTypes.h"
#include "ui/themes/Icons.h"
#include "ui/themes/Paint.h"

namespace sonarium {

/** How a value is shown to people: volume in dB, pan as left/right. */
juce::String displayValue(const ParamSpec&, float value);
/** Reads what a person typed for a parameter; returns the current value if it makes no sense. */
float parseValue(const ParamSpec&, const juce::String& text, float current);

/** A knob, fader, slider or number box for one parameter.

    Drag to change, Ctrl for fine steps, wheel to nudge, double click to reset, right click for more. */
class ValueControl : public juce::Component, public juce::SettableTooltipClient {
public:
    enum class Style { knob, fader, slider, number };

    ValueControl(Style, const ParamSpec&);

    float value() const { return current; }
    /** Updates the display without calling onChange. */
    void setValue(float);
    void setColour(juce::Colour c) { colour = c; repaint(); }
    const ParamSpec& specification() const { return spec; }

    /** The key is the same during one gesture, so that it becomes a single undo step. */
    std::function<void(float value, const juce::String& mergeKey)> onChange;
    /** Adds items to the context menu. */
    std::function<void(juce::PopupMenu&)> onMenu;
    /** Replaces the value shown by number boxes. */
    std::function<juce::String(float)> formatter;

    juce::String getTooltip() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseEnter(const juce::MouseEvent&) override { repaint(); }
    void mouseExit(const juce::MouseEvent&) override { repaint(); }
    void enablementChanged() override { repaint(); }
    void typeValue();
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void change(float newValue);
    void beginGesture();
    void showHint();
    juce::Rectangle<float> faderTrack() const;

    Style style;
    ParamSpec spec;
    float current, dragProportion = 0.0f;
    juce::Colour colour;
    juce::String gesture;
    juce::Point<float> lastDrag;
    juce::uint32 lastWheel = 0;
    bool dragging = false;
};

/** A button that a right click does not press. It opens a menu instead, if there is one. */
class ButtonWithMenu : public juce::Button {
public:
    using juce::Button::Button;
    std::function<void()> onMenu;

    void mouseDown(const juce::MouseEvent& e) override {
        if (! e.mods.isPopupMenu())
            juce::Button::mouseDown(e);
        else if (onMenu != nullptr)
            onMenu();
    }
    void mouseDrag(const juce::MouseEvent& e) override {
        if (! e.mods.isPopupMenu())
            juce::Button::mouseDrag(e);
    }
};

/** A button with an icon, a text or both. */
class ToolButton : public ButtonWithMenu {
public:
    ToolButton(const juce::String& name, Icon, const juce::String& tooltip, bool showText = false);
    void setIcon(Icon i) { if (icon != i) { icon = i; repaint(); } }
    /** Without a frame until the mouse is over it, as on Windows 7 toolbars. */
    void setFlat(bool isFlat) { flat = isFlat; }
    int idealWidth(int height) const;
    void paintButton(juce::Graphics&, bool over, bool down) override;

private:
    Icon icon;
    bool showText, flat = true;
};

/** The small light that shows whether a channel or track sounds: click mutes, right click solos. */
class MuteLight : public juce::Component, public juce::SettableTooltipClient {
public:
    MuteLight();
    void set(bool muted, bool soloed);
    std::function<void(bool)> onMute, onSolo;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;

private:
    bool muted = false, soloed = false;
};

/** A peak meter with a slow fall and a held maximum. */
class LevelMeter : public juce::Component {
public:
    LevelMeter(int channels, bool vertical);
    /** Call once per frame with the peaks since the last call. */
    void push(float left, float right = 0.0f);
    void paint(juce::Graphics&) override;

private:
    struct Lane { float level = 0.0f, held = 0.0f, drawnLevel = -1.0f, drawnHeld = -1.0f; int holdFrames = 0; };
    static float position(float gain); // on a dB scale, 0..1
    int channels;
    bool vertical;
    std::array<Lane, 2> lanes;
};

/** A label with a double click editor, for names. */
class NameLabel : public juce::Label {
public:
    NameLabel();
    std::function<void(const juce::String&)> onRename;
    void textWasEdited() override { if (onRename) onRename(getText()); }
};

/** Shows a small field at a component and calls back with the entered text. */
void askForText(juce::Component& at, const juce::String& title, const juce::String& initial, std::function<void(const juce::String&)>);
/** A grid of colours to choose from, as a menu. */
juce::PopupMenu colourMenu(juce::uint32 current, std::function<void(juce::uint32)>);

/** Merge keys for gestures that start in a component. */
juce::String newGestureKey();

/** The file to write after a save dialog. Adds a missing extension, but never lands on a file that the dialog did not ask about. */
juce::File withExtension(const juce::File& chosen, const juce::String& extension);

} // namespace sonarium
