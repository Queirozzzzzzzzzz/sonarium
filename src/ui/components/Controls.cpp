#include "ui/components/Controls.h"

#include "core/Model.h"
#include "ui/Shell.h"

namespace sonarium {

using juce::Colour;
using juce::Rectangle;

juce::String displayValue(const ParamSpec& spec, float value) {
    if (spec.id == "volume")
        return formatDb(value);
    if (spec.id == "pan") {
        const int percent = juce::roundToInt(value * 100.0f);
        return percent == 0 ? "Centre" : juce::String(std::abs(percent)) + (percent < 0 ? "% left" : "% right");
    }
    return spec.format(value);
}

float parseValue(const ParamSpec& spec, const juce::String& typed, float current) {
    const auto text = typed.trim().toLowerCase().replaceCharacter(',', '.');
    if (spec.scale == ParamSpec::Scale::choice) {
        for (int i = 0; i < spec.choices.size(); ++i)
            if (spec.choices[i].equalsIgnoreCase(text))
                return (float) i;
        return current;
    }
    if (spec.id == "volume" && text.startsWith("-inf"))
        return 0.0f;
    if (! text.containsAnyOf("0123456789"))
        return current;
    float number = text.retainCharacters("0123456789.-").getFloatValue();
    if (spec.id == "volume")
        return spec.constrain(text.contains("%") ? number * 0.01f : dbToGain(number));
    if (spec.id == "pan")
        return spec.constrain(number * (text.containsChar('l') ? -0.01f : 0.01f));
    if (spec.unit == "%")
        number *= 0.01f;
    else if (spec.unit == "Hz" && text.contains("k"))
        number *= 1000.0f;
    else if (spec.unit == "ms" && text.containsChar('s') && ! text.contains("ms"))
        number *= 1000.0f;
    return spec.constrain(number);
}

juce::String newGestureKey() {
    static int counter = 0;
    return "ui" + juce::String(++counter);
}

// ---- ValueControl ----

ValueControl::ValueControl(Style s, const ParamSpec& p) : style(s), spec(p), current(p.defaultValue) {
    setTitle(p.name);
    setMouseClickGrabsKeyboardFocus(false);
    setRepaintsOnMouseActivity(false);
    if (style == Style::fader)
        setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
}

std::unique_ptr<juce::AccessibilityHandler> ValueControl::createAccessibilityHandler() {
    struct Value : juce::AccessibilityValueInterface {
        explicit Value(ValueControl& c) : control(c) {}
        bool isReadOnly() const override { return false; }
        double getCurrentValue() const override { return control.current; }
        juce::String getCurrentValueAsString() const override { return displayValue(control.spec, control.current); }
        void setValue(double v) override { control.beginGesture(); control.change((float) v); }
        void setValueAsString(const juce::String& s) override { setValue(parseValue(control.spec, s, control.current)); }
        AccessibleValueRange getRange() const override { return { { control.spec.min, control.spec.max }, 0.01 }; }
        ValueControl& control;
    };
    return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::slider, juce::AccessibilityActions {},
                                                        juce::AccessibilityHandler::Interfaces { std::make_unique<Value>(*this) });
}

void ValueControl::setValue(float v) {
    v = spec.constrain(v);
    if (! juce::exactlyEqual(v, current)) {
        current = v;
        repaint();
    }
}

void ValueControl::change(float newValue) {
    newValue = spec.constrain(newValue);
    if (juce::exactlyEqual(newValue, current))
        return;
    current = newValue;
    repaint();
    showHint();
    if (onChange)
        onChange(current, gesture);
}

void ValueControl::beginGesture() { gesture = newGestureKey(); }

void ValueControl::showHint() {
    if (auto* shell = Shell::of(*this))
        shell->setHint((getTitle().isNotEmpty() ? getTitle() : spec.name) + ": " + (formatter ? formatter(current) : displayValue(spec, current)));
}

juce::String ValueControl::getTooltip() {
    const auto text = SettableTooltipClient::getTooltip();
    return (text.isNotEmpty() ? text : spec.name) + ": " + (formatter ? formatter(current) : displayValue(spec, current));
}

Rectangle<float> ValueControl::faderTrack() const {
    const auto r = getLocalBounds().toFloat();
    return style == Style::fader ? r.reduced(0.0f, 9.0f) : r.reduced(6.0f, 0.0f);
}

void ValueControl::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    const auto r = getLocalBounds().toFloat();
    const auto tint = colour.isTransparent() ? t.accentBright : colour;
    const bool over = isMouseOver() || dragging;
    const float p = spec.normalise(current);
    switch (style) {
        case Style::knob:
            paint::knob(g, r, t, p, spec.min < 0.0f && spec.max > 0.0f ? spec.normalise(0.0f) : 0.0f, tint, over, isEnabled());
            break;
        case Style::fader: {
            const auto track = faderTrack();
            const auto slot = track.withSizeKeepingCentre(4.0f, track.getHeight());
            g.setColour(juce::Colours::black.withAlpha(t.dark ? 0.6f : 0.35f));
            g.fillRoundedRectangle(slot, 2.0f);
            g.setColour(juce::Colours::white.withAlpha(t.dark ? 0.10f : 0.6f));
            g.drawVerticalLine((int) slot.getRight(), slot.getY(), slot.getBottom());
            const float unity = track.getBottom() - track.getHeight() * spec.normalise(spec.id == "volume" ? 1.0f : 0.0f);
            g.setColour(t.textFaint);
            g.fillRect(r.getX() + 1.0f, unity - 0.5f, r.getWidth() - 2.0f, 1.0f);
            const float y = track.getBottom() - track.getHeight() * p;
            paint::faderCap(g, Rectangle<float>(juce::jmin(24.0f, r.getWidth()), 15.0f).withCentre({ r.getCentreX(), y }), t, over, true);
            break;
        }
        case Style::slider: {
            const auto track = faderTrack();
            const auto slot = track.withSizeKeepingCentre(track.getWidth(), 4.0f);
            g.setColour(juce::Colours::black.withAlpha(t.dark ? 0.6f : 0.25f));
            g.fillRoundedRectangle(slot, 2.0f);
            const float x = track.getX() + track.getWidth() * p, x0 = track.getX() + track.getWidth() * (spec.min < 0.0f ? spec.normalise(0.0f) : 0.0f);
            g.setColour(tint);
            g.fillRoundedRectangle(slot.withLeft(juce::jmin(x, x0)).withRight(juce::jmax(x, x0)), 2.0f);
            paint::faderCap(g, Rectangle<float>(10.0f, juce::jmin(18.0f, r.getHeight())).withCentre({ x, r.getCentreY() }), t, over, false);
            break;
        }
        case Style::number: {
            paint::lcd(g, r, t);
            if (over) {
                g.setColour(t.accentBright.withAlpha(0.6f));
                g.drawRoundedRectangle(r.reduced(1.0f), t.radius, 1.0f);
            }
            g.setColour(isEnabled() ? t.lcdText : t.lcdDim);
            const float size = juce::jmin(17.0f, r.getHeight() * 0.62f);
            g.setFont(Theme::font(size, size > 13.0f));
            g.drawFittedText(formatter ? formatter(current) : displayValue(spec, current), getLocalBounds().reduced(3, 0), juce::Justification::centred, 1, 0.7f);
            break;
        }
    }
}

void ValueControl::mouseDown(const juce::MouseEvent& e) {
    if (! isEnabled())
        return;
    if (e.mods.isPopupMenu()) {
        juce::PopupMenu menu;
        menu.addSectionHeader((getTitle().isNotEmpty() ? getTitle() : spec.name) + ": " + (formatter ? formatter(current) : displayValue(spec, current)));
        if (spec.scale == ParamSpec::Scale::choice) {
            for (int i = 0; i < spec.choices.size(); ++i)
                menu.addItem(spec.choices[i], true, juce::roundToInt(current) == i, [safe = juce::Component::SafePointer(this), i] {
                    if (safe) { safe->beginGesture(); safe->change((float) i); }
                });
            menu.addSeparator();
        } else {
            menu.addItem("Type a value...", [safe = juce::Component::SafePointer(this)] { if (safe) safe->typeValue(); });
        }
        menu.addItem("Reset to " + (formatter ? formatter(spec.defaultValue) : displayValue(spec, spec.defaultValue)), [safe = juce::Component::SafePointer(this)] {
            if (safe) { safe->beginGesture(); safe->change(safe->spec.defaultValue); }
        });
        if (onMenu)
            onMenu(menu);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this).withMousePosition());
        return;
    }
    beginGesture();
    dragging = true;
    dragProportion = spec.normalise(current);
    lastDrag = e.position;
    if (style == Style::fader || style == Style::slider) { // clicking beside the cap moves it there
        const auto track = faderTrack();
        const float clicked = style == Style::fader ? (track.getBottom() - e.position.y) / track.getHeight() : (e.position.x - track.getX()) / track.getWidth();
        const float pixels = std::abs(clicked - dragProportion) * (style == Style::fader ? track.getHeight() : track.getWidth());
        if (pixels > 8.0f) {
            dragProportion = juce::jlimit(0.0f, 1.0f, clicked);
            change(spec.denormalise(dragProportion));
        }
    }
    showHint();
    repaint();
}

void ValueControl::mouseDrag(const juce::MouseEvent& e) {
    if (! dragging)
        return;
    const auto delta = e.position - lastDrag;
    lastDrag = e.position;
    const float fine = e.mods.isCtrlDown() || e.mods.isShiftDown() ? 0.1f : 1.0f;
    float move = 0.0f;
    if (style == Style::fader)
        move = -delta.y / faderTrack().getHeight();
    else if (style == Style::slider)
        move = delta.x / faderTrack().getWidth();
    else if (style == Style::number)
        move = (delta.x - delta.y) * (spec.scale == ParamSpec::Scale::integer ? 0.25f : 0.5f) / (spec.max - spec.min);
    else
        move = (delta.x * 0.5f - delta.y) / 160.0f;
    dragProportion = juce::jlimit(0.0f, 1.0f, dragProportion + move * fine);
    float v = spec.denormalise(dragProportion);
    if (style == Style::number && spec.scale == ParamSpec::Scale::linear && juce::approximatelyEqual(fine, 1.0f))
        v = std::round(v);
    if (spec.id == "pan" && std::abs(v) < 0.03f) // easy to find the centre again
        v = 0.0f;
    change(v);
}

void ValueControl::mouseUp(const juce::MouseEvent&) {
    dragging = false;
    repaint();
}

void ValueControl::mouseDoubleClick(const juce::MouseEvent& e) {
    if (! isEnabled() || e.mods.isPopupMenu())
        return;
    if (style == Style::number) {
        typeValue();
        return;
    }
    beginGesture();
    change(spec.defaultValue);
}

void ValueControl::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    if (! isEnabled() || (e.mods.isAnyMouseButtonDown()) || juce::approximatelyEqual(wheel.deltaY, 0.0f))
        return;
    const auto now = juce::Time::getMillisecondCounter();
    if (now - lastWheel > 700)
        beginGesture();
    lastWheel = now;
    const float direction = (wheel.deltaY > 0.0f) != wheel.isReversed ? 1.0f : -1.0f;
    if (spec.scale == ParamSpec::Scale::integer || spec.scale == ParamSpec::Scale::choice || style == Style::number)
        change(current + direction * (e.mods.isCtrlDown() && spec.scale == ParamSpec::Scale::linear ? 0.1f : 1.0f));
    else
        change(spec.denormalise(spec.normalise(current) + direction * (e.mods.isCtrlDown() ? 0.004f : 0.02f)));
}

void ValueControl::typeValue() {
    askForText(*this, getTitle().isNotEmpty() ? getTitle() : spec.name, formatter ? formatter(current) : displayValue(spec, current),
               [safe = juce::Component::SafePointer(this)](const juce::String& text) {
                   if (safe) { safe->beginGesture(); safe->change(parseValue(safe->spec, text, safe->current)); }
               });
}

// ---- ToolButton ----

ToolButton::ToolButton(const juce::String& name, Icon i, const juce::String& tooltip, bool text) : ButtonWithMenu(name), icon(i), showText(text) {
    setTooltip(tooltip);
    setButtonText(name);
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
}

int ToolButton::idealWidth(int height) const {
    return showText ? (icon == Icon::count ? 14 : height + 4) + juce::GlyphArrangement::getStringWidthInt(Theme::font(12.0f), getButtonText()) + 6 : height;
}

void ToolButton::paintButton(juce::Graphics& g, bool over, bool down) {
    const auto& t = Theme::of(*this);
    const auto r = getLocalBounds().toFloat();
    over = over && isEnabled();
    if (! flat || over || down || getToggleState())
        paint::button(g, r, t, down ? paint::ButtonState::down : getToggleState() ? paint::ButtonState::on : over ? paint::ButtonState::hover : paint::ButtonState::normal);
    const float alpha = isEnabled() ? 1.0f : 0.38f, inset = juce::jmax(2.0f, r.getHeight() * 0.14f);
    auto content = r.reduced(inset);
    if (showText) {
        if (icon != Icon::count)
            icons::draw(g, icon, content.removeFromLeft(content.getHeight()), t, alpha);
        g.setFont(Theme::font(12.0f));
        g.setColour(t.text.withMultipliedAlpha(alpha));
        g.drawFittedText(getButtonText(), content.withTrimmedLeft(icon == Icon::count ? 0.0f : 4.0f).toNearestInt(),
                         icon == Icon::count ? juce::Justification::centred : juce::Justification::centredLeft, 1, 0.8f);
    } else {
        icons::draw(g, icon, content, t, alpha);
    }
}

// ---- MuteLight ----

MuteLight::MuteLight() {
    setTooltip("Click to mute, right click to solo");
    setMouseClickGrabsKeyboardFocus(false);
}

void MuteLight::set(bool m, bool s) {
    if (m != muted || s != soloed) {
        muted = m;
        soloed = s;
        repaint();
    }
}

void MuteLight::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    const auto r = getLocalBounds().toFloat();
    const float size = juce::jmin(11.0f, r.getHeight(), r.getWidth());
    paint::led(g, r.withSizeKeepingCentre(size, size), soloed ? t.warning : juce::Colour(0xff4fd04a), ! muted, t);
}

void MuteLight::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu() || e.mods.isCtrlDown()) {
        if (onSolo)
            onSolo(! soloed);
    } else if (onMute) {
        onMute(! muted);
    }
}

// ---- LevelMeter ----

LevelMeter::LevelMeter(int numChannels, bool isVertical) : channels(numChannels), vertical(isVertical) { setInterceptsMouseClicks(false, false); }

float LevelMeter::position(float gain) {
    const float db = gainToDb(gain);
    return juce::jlimit(0.0f, 1.0f, db < -60.0f ? 0.0f : db < -20.0f ? (db + 60.0f) / 40.0f * 0.35f : 0.35f + (db + 20.0f) / 23.0f * 0.65f);
}

void LevelMeter::push(float left, float right) {
    const std::array<float, 2> input { left, right };
    bool changed = false;
    const float size = (float) juce::jmax(1, vertical ? getHeight() : getWidth());
    for (int i = 0; i < channels; ++i) {
        auto& lane = lanes[(size_t) i];
        lane.level = juce::jmax(position(input[(size_t) i]), lane.level - 0.018f);
        if (lane.level >= lane.held) {
            lane.held = lane.level;
            lane.holdFrames = 45;
        } else if (--lane.holdFrames < 0) {
            lane.held = juce::jmax(lane.level, lane.held - 0.01f);
        }
        if (std::abs(lane.level - lane.drawnLevel) * size >= 0.5f || std::abs(lane.held - lane.drawnHeld) * size >= 0.5f) {
            lane.drawnLevel = lane.level;
            lane.drawnHeld = lane.held;
            changed = true;
        }
    }
    if (changed)
        repaint();
}

void LevelMeter::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    auto area = getLocalBounds().toFloat();
    const float laneSize = (vertical ? area.getWidth() : area.getHeight()) / (float) channels;
    for (int i = 0; i < channels; ++i) {
        const auto& lane = lanes[(size_t) i];
        const auto r = (vertical ? area.removeFromLeft(laneSize) : area.removeFromTop(laneSize)).reduced(0.5f);
        g.setColour(t.meterBack);
        g.fillRoundedRectangle(r, 1.5f);
        if (lane.level > 0.0f) {
            auto gradient = vertical ? juce::ColourGradient::vertical(t.meterHigh, r.getY(), t.meterLow, r.getBottom())
                                     : juce::ColourGradient::horizontal(t.meterLow, r.getX(), t.meterHigh, r.getRight());
            gradient.addColour(vertical ? 0.12 : 0.88, t.meterHigh);
            gradient.addColour(vertical ? 0.28 : 0.72, t.meterMid);
            gradient.addColour(vertical ? 0.5 : 0.5, t.meterLow);
            g.setGradientFill(gradient);
            g.fillRoundedRectangle(vertical ? r.withTop(r.getBottom() - r.getHeight() * lane.level) : r.withWidth(r.getWidth() * lane.level), 1.0f);
            const float peak = lane.held;
            g.setColour(peak >= position(1.0f) ? t.meterHigh : t.meterMid);
            g.fillRect(vertical ? Rectangle<float>(r.getX(), r.getBottom() - r.getHeight() * peak, r.getWidth(), 1.5f)
                                : Rectangle<float>(r.getX() + r.getWidth() * peak - 1.5f, r.getY(), 1.5f, r.getHeight()));
        }
        if (t.aero) { // glass tube
            g.setColour(juce::Colours::white.withAlpha(t.dark ? 0.10f : 0.35f));
            g.fillRect(vertical ? r.withWidth(r.getWidth() * 0.35f) : r.withHeight(r.getHeight() * 0.35f));
        }
    }
}

// ---- Text entry ----

NameLabel::NameLabel() {
    setFont(Theme::font(12.0f));
    setEditable(false, true, false);
    setMinimumHorizontalScale(0.8f);
    setBorderSize({ 0, 3, 0, 3 });
}

namespace {
struct TextPrompt : juce::Component {
    TextPrompt(const juce::String& title, const juce::String& initial, std::function<void(const juce::String&)> done) : finished(std::move(done)) {
        label.setText(title, juce::dontSendNotification);
        label.setFont(Theme::font(12.0f));
        editor.setFont(Theme::font(12.0f));
        editor.setText(initial, false);
        editor.setSelectAllWhenFocused(true);
        editor.setIndents(5, 4);
        editor.onReturnKey = [this] {
            const auto text = editor.getText();
            const auto callback = finished;
            close();
            callback(text);
        };
        editor.onEscapeKey = [this] { close(); };
        addAndMakeVisible(label);
        addAndMakeVisible(editor);
        setSize(200, 46);
    }
    void resized() override {
        auto r = getLocalBounds();
        label.setBounds(r.removeFromTop(20));
        editor.setBounds(r.reduced(2, 1));
    }
    void parentHierarchyChanged() override {
        juce::MessageManager::callAsync([safe = SafePointer(this)] { if (safe && safe->isShowing()) safe->editor.grabKeyboardFocus(); });
    }
    void close() { if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss(); }
    juce::Label label;
    juce::TextEditor editor;
    std::function<void(const juce::String&)> finished;
};
} // namespace

void askForText(juce::Component& at, const juce::String& title, const juce::String& initial, std::function<void(const juce::String&)> done) {
    juce::CallOutBox::launchAsynchronously(std::make_unique<TextPrompt>(title, initial, std::move(done)), at.getScreenBounds(), nullptr);
}

juce::PopupMenu colourMenu(juce::uint32 current, std::function<void(juce::uint32)> choose) {
    static const char* const names[] = { "Sky", "Leaf", "Amber", "Coral", "Violet", "Lagoon", "Sun", "Rose", "Ocean", "Lime" };
    juce::PopupMenu menu;
    for (int i = 0; i < 10; ++i) {
        const auto colour = paletteColour(i);
        auto swatch = std::make_unique<juce::DrawableRectangle>();
        swatch->setRectangle(Rectangle<float>(16.0f, 16.0f));
        swatch->setFill(Colour(colour));
        swatch->setStrokeFill(Colour(colour).darker(0.6f));
        swatch->setStrokeThickness(1.0f);
        juce::PopupMenu::Item item(names[i]);
        item.setTicked(colour == current).setImage(std::move(swatch)).setAction([choose, colour] { choose(colour); });
        menu.addItem(std::move(item));
    }
    return menu;
}

juce::File withExtension(const juce::File& chosen, const juce::String& extension) {
    return chosen.hasFileExtension(extension) ? chosen : chosen.getSiblingFile(chosen.getFileName() + extension).getNonexistentSibling();
}

} // namespace sonarium
