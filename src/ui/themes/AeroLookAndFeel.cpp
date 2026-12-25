#include "ui/themes/AeroLookAndFeel.h"

#include "ui/themes/Icons.h"

#include <juce_gui_extra/juce_gui_extra.h>

namespace sonarium {

using juce::Colour;
using juce::Graphics;
using juce::Justification;
using juce::Rectangle;
using paint::ButtonState;

static ButtonState stateOf(const juce::Button& b, bool over, bool down) {
    return down ? ButtonState::down : b.getToggleState() ? ButtonState::on : over ? ButtonState::hover : ButtonState::normal;
}

static void arrow(Graphics& g, Rectangle<float> r, int direction, Colour colour) { // 0 up, 1 right, 2 down, 3 left
    juce::Path p;
    p.addTriangle(-3.5f, 1.8f, 3.5f, 1.8f, 0.0f, -2.2f);
    p.applyTransform(juce::AffineTransform::rotation((float) direction * juce::MathConstants<float>::halfPi).translated(r.getCentre()));
    g.setColour(colour);
    g.fillPath(p);
}

void AeroLookAndFeel::setTheme(const Theme& t) {
    current = t;
    setColourScheme({ t.glassStrong, t.surface, t.surface, t.buttonLine, t.text, t.accent, t.onAccent, t.accent, t.text });
    const std::pair<int, Colour> palette[] = {
        { juce::ResizableWindow::backgroundColourId, t.surfaceSunken },
        { juce::DocumentWindow::textColourId, t.text },
        { juce::Label::textColourId, t.text },
        { juce::Label::textWhenEditingColourId, t.text },
        { juce::Label::backgroundWhenEditingColourId, t.surface },
        { juce::Label::outlineWhenEditingColourId, t.accentBright },
        { juce::TextButton::textColourOffId, t.text },
        { juce::TextButton::textColourOnId, t.dark ? juce::Colours::white : t.text },
        { juce::ToggleButton::textColourId, t.text },
        { juce::TextEditor::backgroundColourId, t.surface },
        { juce::TextEditor::textColourId, t.text },
        { juce::TextEditor::highlightColourId, t.accentBright.withAlpha(0.35f) },
        { juce::TextEditor::highlightedTextColourId, t.text },
        { juce::TextEditor::outlineColourId, t.buttonLine },
        { juce::TextEditor::focusedOutlineColourId, t.accentBright },
        { juce::CaretComponent::caretColourId, t.text },
        { juce::ComboBox::textColourId, t.text },
        { juce::ComboBox::arrowColourId, t.textMuted },
        { juce::ComboBox::backgroundColourId, t.surface },
        { juce::PopupMenu::textColourId, t.text },
        { juce::PopupMenu::backgroundColourId, t.surface.withAlpha(1.0f) },
        { juce::PopupMenu::highlightedTextColourId, t.text },
        { juce::PopupMenu::highlightedBackgroundColourId, t.accentSoft },
        { juce::ListBox::backgroundColourId, t.surface },
        { juce::ListBox::textColourId, t.text },
        { juce::ListBox::outlineColourId, t.line },
        { juce::TreeView::backgroundColourId, juce::Colours::transparentBlack },
        { juce::TreeView::linesColourId, t.line },
        { juce::TreeView::selectedItemBackgroundColourId, juce::Colours::transparentBlack },
        { juce::TreeView::dragAndDropIndicatorColourId, t.accentBright },
        { juce::AlertWindow::textColourId, t.text },
        { juce::AlertWindow::backgroundColourId, t.surface },
        { juce::AlertWindow::outlineColourId, t.frameLine },
        { juce::TooltipWindow::textColourId, t.text },
        { juce::TooltipWindow::backgroundColourId, t.surface },
        { juce::ProgressBar::backgroundColourId, t.surfaceSunken },
        { juce::ProgressBar::foregroundColourId, t.leaf },
        { juce::TabbedButtonBar::tabTextColourId, t.textMuted },
        { juce::TabbedButtonBar::frontTextColourId, t.text },
        { juce::TabbedComponent::backgroundColourId, juce::Colours::transparentBlack },
        { juce::TabbedComponent::outlineColourId, t.line },
        { juce::Slider::textBoxTextColourId, t.text },
        { juce::Slider::textBoxOutlineColourId, t.line },
        { juce::Slider::textBoxBackgroundColourId, t.surface },
        { juce::GroupComponent::outlineColourId, t.line },
        { juce::GroupComponent::textColourId, t.textMuted },
        { juce::KeyMappingEditorComponent::backgroundColourId, t.surface },
        { juce::KeyMappingEditorComponent::textColourId, t.text },
    };
    for (const auto& [id, colour] : palette)
        setColour(id, colour);
    setDefaultSansSerifTypefaceName("Segoe UI");
}

// ---- Buttons ----

void AeroLookAndFeel::drawButtonBackground(Graphics& g, juce::Button& b, const Colour&, bool over, bool down) {
    g.setOpacity(b.isEnabled() ? 1.0f : 0.5f);
    paint::button(g, b.getLocalBounds().toFloat(), current, stateOf(b, over && b.isEnabled(), down), -1.0f, b.isConnectedOnLeft(), b.isConnectedOnRight());
    if (b.hasKeyboardFocus(true)) {
        g.setColour(current.accentBright.withAlpha(0.8f));
        g.drawRoundedRectangle(b.getLocalBounds().toFloat().reduced(2.0f), juce::jmax(1.0f, current.radiusSmall - 1.5f), 1.0f);
    }
}

void AeroLookAndFeel::drawButtonText(Graphics& g, juce::TextButton& b, bool, bool) {
    g.setFont(getTextButtonFont(b, b.getHeight()));
    g.setColour(b.findColour(b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId).withMultipliedAlpha(b.isEnabled() ? 1.0f : 0.45f));
    g.drawFittedText(b.getButtonText(), b.getLocalBounds().reduced(4, 1), Justification::centred, 1, 0.85f);
}

void AeroLookAndFeel::drawToggleButton(Graphics& g, juce::ToggleButton& b, bool over, bool down) {
    const float size = 14.0f, y = ((float) b.getHeight() - size) * 0.5f;
    drawTickBox(g, b, 2.0f, y, size, size, b.getToggleState(), b.isEnabled(), over, down);
    g.setFont(Theme::font(12.0f));
    g.setColour(current.text.withMultipliedAlpha(b.isEnabled() ? 1.0f : 0.45f));
    g.drawFittedText(b.getButtonText(), b.getLocalBounds().withTrimmedLeft(22).withTrimmedRight(2), Justification::centredLeft, 2);
}

void AeroLookAndFeel::drawTickBox(Graphics& g, juce::Component&, float x, float y, float w, float h, bool ticked, bool enabled, bool over, bool down) {
    const Rectangle<float> r(x, y, w, h);
    g.setOpacity(enabled ? 1.0f : 0.5f);
    paint::field(g, r, current, over || down);
    if (over) {
        g.setColour(current.accentSoft);
        g.fillRect(r.reduced(2.0f));
    }
    if (ticked) {
        juce::Path tick;
        tick.startNewSubPath(r.getX() + w * 0.24f, r.getY() + h * 0.52f);
        tick.lineTo(r.getX() + w * 0.43f, r.getY() + h * 0.72f);
        tick.lineTo(r.getX() + w * 0.78f, r.getY() + h * 0.26f);
        g.setColour(current.accent.withMultipliedAlpha(enabled ? 1.0f : 0.5f));
        g.strokePath(tick, juce::PathStrokeType(2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

// ---- Lists, menus and text ----

constexpr int menuGutter = 28;

void AeroLookAndFeel::drawPopupMenuBackgroundWithOptions(Graphics& g, int w, int h, const juce::PopupMenu::Options&) {
    const auto& t = current;
    g.fillAll(t.dark ? t.surface : t.aero ? Colour(0xfff5f6f8) : t.surface);
    if (t.aero) { // the icon gutter of Windows 7 menus
        g.setColour(t.dark ? Colour(0xff0b1a2a) : Colour(0xffeceff2));
        g.fillRect(1, 1, menuGutter + 1, h - 2);
        g.setColour(t.line);
        g.fillRect(menuGutter + 2, 2, 1, h - 4);
    }
    g.setColour(t.dark ? t.buttonLine.withAlpha(0.7f) : t.buttonLine);
    g.drawRect(0, 0, w, h);
}

void AeroLookAndFeel::drawPopupMenuItem(Graphics& g, const Rectangle<int>& area, bool separator, bool active, bool highlighted, bool ticked, bool subMenu,
                                        const juce::String& text, const juce::String& shortcut, const juce::Drawable* icon, const Colour* colour) {
    const auto& t = current;
    if (separator) {
        g.setColour(t.line);
        g.fillRect(area.withTrimmedLeft(menuGutter + 4).withTrimmedRight(4).withSizeKeepingCentre(area.getWidth() - menuGutter - 8, 1));
        return;
    }
    if (highlighted && active)
        paint::selection(g, area.toFloat().reduced(1.0f, 0.0f), t, ! t.dark);

    const float alpha = active ? 1.0f : 0.45f;
    const auto gutter = area.withWidth(menuGutter).toFloat().withSizeKeepingCentre(16.0f, 16.0f);
    if (icon != nullptr) {
        if (ticked) {
            g.setColour(t.accentSoft.withMultipliedAlpha(1.6f));
            g.fillRoundedRectangle(gutter.expanded(3.0f), 3.0f);
            g.setColour(t.selectLine);
            g.drawRoundedRectangle(gutter.expanded(3.0f), 3.0f, 1.0f);
        }
        icon->drawWithin(g, gutter, juce::RectanglePlacement::centred, alpha);
    } else if (ticked) {
        drawTickBox(g, *std::make_unique<juce::Component>(), gutter.getX() + 1.0f, gutter.getY() + 1.0f, 14.0f, 14.0f, true, active, false, false);
    }
    g.setFont(getPopupMenuFont());
    g.setColour((colour != nullptr ? *colour : t.text).withMultipliedAlpha(alpha));
    auto textArea = area.withTrimmedLeft(menuGutter + 8).withTrimmedRight(subMenu ? 20 : 10);
    g.drawText(text, textArea, Justification::centredLeft);
    if (shortcut.isNotEmpty()) {
        g.setColour(t.textMuted.withMultipliedAlpha(alpha));
        g.drawText(shortcut, textArea, Justification::centredRight);
    }
    if (subMenu)
        arrow(g, area.withLeft(area.getRight() - 16).toFloat(), 1, t.textMuted);
}

void AeroLookAndFeel::drawPopupMenuSectionHeader(Graphics& g, const Rectangle<int>& area, const juce::String& name) {
    g.setFont(Theme::font(11.0f, true));
    g.setColour(current.accent);
    g.drawText(name, area.withTrimmedLeft(menuGutter + 8), Justification::centredLeft);
}

void AeroLookAndFeel::getIdealPopupMenuItemSize(const juce::String& text, bool separator, int standardHeight, int& width, int& height) {
    if (separator) {
        width = 60;
        height = 7;
        return;
    }
    height = standardHeight > 0 ? juce::jmin(standardHeight, 24) : 23;
    width = juce::GlyphArrangement::getStringWidthInt(getPopupMenuFont(), text) + menuGutter + 44;
}

void AeroLookAndFeel::drawMenuBarItem(Graphics& g, int w, int h, int, const juce::String& text, bool over, bool open, bool, juce::MenuBarComponent& bar) {
    const Rectangle<int> r(w, h);
    if (over || open)
        paint::selection(g, r.toFloat().reduced(0.0f, 2.0f), current, ! open);
    g.setFont(Theme::font(12.0f));
    g.setColour(current.text.withMultipliedAlpha(bar.isEnabled() ? 1.0f : 0.5f));
    g.drawText(text, r, Justification::centred);
}

int AeroLookAndFeel::getMenuBarItemWidth(juce::MenuBarComponent&, int, const juce::String& text) {
    return juce::GlyphArrangement::getStringWidthInt(Theme::font(12.0f), text) + 14;
}

void AeroLookAndFeel::drawComboBox(Graphics& g, int w, int h, bool down, int, int, int, int, juce::ComboBox& box) {
    g.setOpacity(box.isEnabled() ? 1.0f : 0.5f);
    const Rectangle<float> r(0.0f, 0.0f, (float) w, (float) h);
    paint::button(g, r, current, down || box.isPopupActive() ? ButtonState::down : box.isMouseOver(true) ? ButtonState::hover : ButtonState::normal);
    arrow(g, r.withLeft((float) w - 16.0f), 2, current.textMuted);
}

void AeroLookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label) {
    label.setBounds(4, 1, box.getWidth() - 18, box.getHeight() - 2);
    label.setFont(getComboBoxFont(box));
    label.setBorderSize({ 0, 2, 0, 0 });
}

void AeroLookAndFeel::fillTextEditorBackground(Graphics& g, int w, int h, juce::TextEditor& e) {
    if (dynamic_cast<juce::Label*>(e.getParentComponent()) != nullptr) {
        g.fillAll(current.surface);
        return;
    }
    paint::field(g, Rectangle<int>(w, h).toFloat(), current, e.hasKeyboardFocus(true) && ! e.isReadOnly());
}

void AeroLookAndFeel::drawTreeviewPlusMinusBox(Graphics& g, const Rectangle<float>& area, Colour, bool open, bool over) {
    if (current.aero) { // the small triangles of the Windows 7 explorer
        juce::Path p;
        const auto c = area.getCentre();
        if (open)
            p.addTriangle(c.x + 2.5f, c.y - 3.0f, c.x + 2.5f, c.y + 2.5f, c.x - 3.0f, c.y + 2.5f);
        else
            p.addTriangle(c.x - 2.0f, c.y - 4.0f, c.x + 2.5f, c.y, c.x - 2.0f, c.y + 4.0f);
        g.setColour(over ? current.accentBright : current.text.withAlpha(0.75f));
        if (open)
            g.fillPath(p);
        else
            g.strokePath(p, juce::PathStrokeType(1.0f));
        return;
    }
    arrow(g, area, open ? 2 : 1, over ? current.accent : current.textMuted);
}

static juce::TextLayout tooltipLayout(const juce::String& text, Colour colour) {
    juce::AttributedString s;
    s.setJustification(Justification::centredLeft);
    s.append(text, Theme::font(12.0f), colour);
    juce::TextLayout layout;
    layout.createLayoutWithBalancedLineLengths(s, 360.0f);
    return layout;
}

Rectangle<int> AeroLookAndFeel::getTooltipBounds(const juce::String& text, juce::Point<int> pos, Rectangle<int> parent) {
    const auto layout = tooltipLayout(text, current.text);
    const int w = (int) std::ceil(layout.getWidth()) + 14, h = (int) std::ceil(layout.getHeight()) + 8;
    return Rectangle<int>(pos.x > parent.getCentreX() ? pos.x - (w + 12) : pos.x + 14, pos.y > parent.getCentreY() ? pos.y - (h + 6) : pos.y + 20, w, h)
        .constrainedWithin(parent);
}

void AeroLookAndFeel::drawTooltip(Graphics& g, const juce::String& text, int w, int h) {
    const Rectangle<float> r(0.0f, 0.0f, (float) w, (float) h);
    g.setGradientFill(juce::ColourGradient::vertical(current.tooltipTop, 0.0f, current.tooltipBottom, (float) h));
    g.fillRect(r);
    g.setColour(current.tooltipLine);
    g.drawRect(r, 1.0f);
    tooltipLayout(text, current.text).draw(g, r.reduced(7.0f, 4.0f));
}

// ---- Scroll bars ----

void AeroLookAndFeel::drawScrollbarButton(Graphics& g, juce::ScrollBar&, int w, int h, int direction, bool, bool over, bool down) {
    const Rectangle<float> r(0.0f, 0.0f, (float) w, (float) h);
    g.setColour(current.scrollTrack);
    g.fillRect(r);
    if (over || down)
        paint::button(g, r, current, down ? ButtonState::down : ButtonState::hover, 2.0f);
    arrow(g, r, direction, over ? current.text : current.textMuted);
}

void AeroLookAndFeel::drawScrollbar(Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int start, int size, bool over, bool down) {
    g.setColour(current.scrollTrack);
    g.fillRect(x, y, w, h);
    if (size <= 0)
        return;
    const auto thumb = (vertical ? Rectangle<int>(x, start, w, size) : Rectangle<int>(start, y, size, h)).toFloat().reduced(current.aero ? 0.5f : 2.0f);
    const float radius = current.aero ? 2.0f : juce::jmin(thumb.getWidth(), thumb.getHeight()) * 0.5f;
    if (! current.aero) {
        g.setColour(current.black ? (over || down ? current.scrollThumbHover : current.scrollThumb).top : current.accent.withAlpha(over || down ? 0.75f : 0.42f));
        g.fillRoundedRectangle(thumb, radius);
        return;
    }
    const auto& gloss = over || down ? current.scrollThumbHover : current.scrollThumb;
    g.setGradientFill(gloss.gradient(thumb, vertical));
    g.fillRoundedRectangle(thumb, radius);
    g.setColour(over || down ? current.selectLine.darker(0.2f) : current.buttonLine.withMultipliedAlpha(0.8f));
    g.drawRoundedRectangle(thumb, radius, 1.0f);
    const auto c = thumb.getCentre(); // grip
    if (size > 30)
        for (int i = -1; i <= 1; ++i) {
            const float d = (float) i * 3.0f;
            const auto grip = vertical ? Rectangle<float>(c.x - 3.5f, c.y + d, 7.0f, 1.0f) : Rectangle<float>(c.x + d, c.y - 3.5f, 1.0f, 7.0f);
            g.setColour(current.textMuted.withAlpha(0.8f));
            g.fillRect(grip);
        }
}

// ---- Sliders and progress ----

void AeroLookAndFeel::drawLinearSlider(Graphics& g, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider& s) {
    const Rectangle<float> r((float) x, (float) y, (float) w, (float) h);
    const bool vertical = s.isVertical();
    const auto track = vertical ? r.withSizeKeepingCentre(4.0f, r.getHeight()) : r.withSizeKeepingCentre(r.getWidth(), 4.0f);
    g.setColour(current.surfaceSunken);
    g.fillRoundedRectangle(track, 2.0f);
    g.setColour(current.buttonLine.withAlpha(0.8f));
    g.drawRoundedRectangle(track, 2.0f, 1.0f);
    g.setColour(current.accentBright);
    g.fillRoundedRectangle(vertical ? track.withTop(pos) : track.withRight(pos), 2.0f);
    const auto cap = vertical ? Rectangle<float>(20.0f, 11.0f).withCentre({ r.getCentreX(), pos }) : Rectangle<float>(11.0f, 20.0f).withCentre({ pos, r.getCentreY() });
    paint::faderCap(g, cap, current, s.isMouseOverOrDragging(), vertical);
}

void AeroLookAndFeel::drawRotarySlider(Graphics& g, int x, int y, int w, int h, float proportion, float, float, juce::Slider& s) {
    paint::knob(g, Rectangle<int>(x, y, w, h).toFloat(), current, proportion, s.getMinimum() < 0 ? 0.5f : 0.0f, current.accentBright, s.isMouseOverOrDragging(), s.isEnabled());
}

void AeroLookAndFeel::drawProgressBar(Graphics& g, juce::ProgressBar&, int w, int h, double progress, const juce::String& text) {
    const auto r = Rectangle<int>(w, h).toFloat().reduced(0.5f);
    g.setColour(current.surfaceSunken);
    g.fillRoundedRectangle(r, 3.0f);
    if (progress >= 0.0 && progress <= 1.0) {
        const auto fill = r.reduced(1.5f).withWidth((r.getWidth() - 3.0f) * (float) progress);
        if (current.black)
            g.setColour(current.accent.withAlpha(0.6f));
        else
            g.setGradientFill(Gloss { Colour(0xffb6f0b0), Colour(0xff64d564), Colour(0xff1fbd2f), Colour(0xff4fdc5c) }.gradient(fill));
        g.fillRoundedRectangle(fill, 2.0f);
    }
    g.setColour(current.buttonLine);
    g.drawRoundedRectangle(r, 3.0f, 1.0f);
    g.setColour(current.text);
    g.setFont(Theme::font(12.0f));
    g.drawText(text, r, Justification::centred);
}

// ---- Tabs ----

void AeroLookAndFeel::drawTabButton(juce::TabBarButton& b, Graphics& g, bool over, bool) {
    auto r = b.getActiveArea().toFloat();
    const bool front = b.isFrontTab();
    r = r.withTrimmedTop(front ? 0.0f : 2.0f).withTrimmedBottom(front ? -2.0f : 0.0f).reduced(0.5f, 0.5f);
    juce::Path p;
    p.addRoundedRectangle(r.getX(), r.getY(), r.getWidth(), r.getHeight(), current.radius, current.radius, true, true, false, false);
    if (front)
        g.setColour(current.surface);
    else
        g.setGradientFill((over ? current.buttonHover : current.button).gradient(r));
    g.fillPath(p);
    g.setColour(current.buttonLine.withMultipliedAlpha(0.7f));
    g.strokePath(p, juce::PathStrokeType(1.0f));
    g.setColour(front ? current.text : current.textMuted);
    g.setFont(Theme::font(12.0f));
    g.drawText(b.getButtonText(), b.getActiveArea(), Justification::centred);
}

int AeroLookAndFeel::getTabButtonBestWidth(juce::TabBarButton& b, int) {
    return juce::GlyphArrangement::getStringWidthInt(Theme::font(12.0f), b.getButtonText()) + 26;
}

void AeroLookAndFeel::drawTabAreaBehindFrontButton(juce::TabbedButtonBar&, Graphics& g, int w, int h) {
    g.setColour(current.buttonLine.withMultipliedAlpha(0.7f));
    g.fillRect(0, h - 1, w, 1);
}

// ---- Windows ----

void AeroLookAndFeel::drawAlertBox(Graphics& g, juce::AlertWindow& alert, const Rectangle<int>& textArea, juce::TextLayout& layout) {
    const auto& t = current;
    const auto bounds = alert.getLocalBounds();
    // A Windows 7 task dialog: white content above a pale strip with the buttons.
    g.fillAll(t.surface);
    const auto strip = bounds.withTop(bounds.getBottom() - 46);
    g.setColour(t.surfaceSunken);
    g.fillRect(strip);
    g.setColour(t.line);
    g.fillRect(strip.withHeight(1));
    if (alert.getAlertType() != juce::MessageBoxIconType::NoIcon) {
        const auto badge = Rectangle<float>(18.0f, 20.0f, 32.0f, 32.0f);
        const bool warning = alert.getAlertType() == juce::MessageBoxIconType::WarningIcon;
        const auto colour = warning ? t.warning : t.accentBright;
        if (t.black) {
            g.setColour(colour);
            g.fillEllipse(badge);
        } else {
            g.setGradientFill(juce::ColourGradient::vertical(colour.brighter(0.5f), badge.getY(), colour.darker(0.2f), badge.getBottom()));
            g.fillEllipse(badge);
            paint::shine(g, badge.reduced(4.0f, 2.0f), 12.0f, 0.8f);
        }
        g.setColour(t.black ? t.onAccent : juce::Colours::white);
        g.setFont(Theme::font(20.0f, true));
        g.drawText(alert.getAlertType() == juce::MessageBoxIconType::QuestionIcon ? "?" : warning ? "!" : "i", badge, Justification::centred);
    }
    g.setColour(t.text);
    layout.draw(g, textArea.toFloat());
    g.setColour(t.frameLine);
    g.drawRect(bounds);
}

CaptionButton::CaptionButton(Type t) : Button(t == Type::close ? "Close" : t == Type::maximise ? "Maximise" : "Minimise"), type(t) {
    setWantsKeyboardFocus(false);
    setMouseClickGrabsKeyboardFocus(false);
}

void CaptionButton::paintButton(Graphics& g, bool over, bool down) {
    const auto& t = Theme::of(*this);
    const auto r = getLocalBounds().toFloat();
    const bool close = type == Type::close;
    auto* window = findParentComponentOfClass<juce::ResizableWindow>();
    const bool active = window == nullptr || window->isActiveWindow();
    Colour ink = t.dark ? juce::Colours::white : t.text;
    if (t.aero) { // hangs from the top edge, as in Windows 7
        juce::Path p;
        const auto body = r.reduced(0.5f).withTop(-1.0f);
        p.addRoundedRectangle(body.getX(), body.getY(), body.getWidth(), body.getHeight(), 4.0f, 4.0f, false, false, type != Type::maximise, close);
        if (close && (active || over))
            g.setGradientFill((over ? t.closeButtonHover : t.closeButton).gradient(body));
        else if (over)
            g.setGradientFill(t.buttonHover.gradient(body));
        else
            g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::white.withAlpha(t.dark ? 0.22f : 0.55f), 0.0f, juce::Colours::white.withAlpha(0.06f), body.getBottom()));
        g.fillPath(p);
        if (down) {
            g.setColour(juce::Colours::black.withAlpha(0.2f));
            g.fillPath(p);
        }
        g.setColour(t.frameLine);
        g.strokePath(p, juce::PathStrokeType(1.0f));
        if (close && (active || over))
            ink = juce::Colours::white;
    } else if (over || down) {
        g.setColour(close ? t.danger.withAlpha(down ? 1.0f : 0.85f) : t.accentSoft.withMultipliedAlpha(down ? 2.2f : 1.5f));
        g.fillRoundedRectangle(r.reduced(1.0f), t.radiusSmall);
        if (close)
            ink = juce::Colours::white;
    }
    const auto c = r.getCentre().translated(0.0f, t.aero ? -0.5f : 0.0f);
    juce::Path shape;
    const float s = 4.0f;
    if (close) {
        shape.addLineSegment({ c.x - s, c.y - s, c.x + s, c.y + s }, 1.8f);
        shape.addLineSegment({ c.x - s, c.y + s, c.x + s, c.y - s }, 1.8f);
    } else if (type == Type::minimise) {
        shape.addRectangle(c.x - s, c.y + 1.5f, s * 2.0f, 2.0f);
    } else {
        juce::Path box;
        if (getToggleState()) {
            box.addRectangle(c.x - s, c.y - s + 2.5f, 6.0f, 5.5f);
            box.addRectangle(c.x - s + 2.5f, c.y - s, 6.0f, 5.5f);
        } else {
            box.addRectangle(c.x - s, c.y - s + 0.5f, s * 2.0f, s * 2.0f - 1.0f);
        }
        juce::PathStrokeType(1.5f).createStrokedPath(shape, box);
    }
    g.setColour(ink.withMultipliedAlpha(active ? 1.0f : 0.6f));
    g.fillPath(shape);
}

juce::Button* AeroLookAndFeel::createDocumentWindowButton(int type) {
    return new CaptionButton(type == juce::DocumentWindow::closeButton ? CaptionButton::Type::close
                             : type == juce::DocumentWindow::maximiseButton ? CaptionButton::Type::maximise : CaptionButton::Type::minimise);
}

void AeroLookAndFeel::positionDocumentWindowButtons(juce::DocumentWindow&, int x, int y, int w, int h, juce::Button* minimise, juce::Button* maximise, juce::Button* close, bool) {
    int right = x + w - (current.aero ? 6 : 2);
    const int height = current.aero ? juce::jmin(h, 19) : h - 2, top = current.aero ? y : y + 1;
    const auto place = [&](juce::Button* b, int width) {
        if (b != nullptr) {
            right -= width;
            b->setBounds(right, top, width, height);
        }
    };
    place(close, current.aero ? 44 : 38);
    place(maximise, current.aero ? 27 : 34);
    place(minimise, current.aero ? 28 : 34);
}

void AeroLookAndFeel::drawDocumentWindowTitleBar(juce::DocumentWindow& window, Graphics& g, int w, int h, int, int, const juce::Image*, bool) {
    const auto& t = current;
    const Rectangle<float> r(0.0f, 0.0f, (float) w, (float) h);
    const bool active = window.isActiveWindow();
    if (t.black)
        g.setColour(active ? t.toolbar.top : t.surface);
    else
        g.setGradientFill(juce::ColourGradient::vertical(t.skyTop.brighter(active ? 0.15f : 0.35f), 0.0f, t.skyUpper, (float) h));
    g.fillRect(r);
    if (t.aero) { // diagonal reflections and the bright top edge of glass
        juce::Path streaks;
        for (float x = -40.0f; x < (float) w; x += 260.0f) {
            streaks.addQuadrilateral(x + 60.0f, 0.0f, x + 150.0f, 0.0f, x + 110.0f, (float) h, x + 20.0f, (float) h);
            streaks.addQuadrilateral(x + 170.0f, 0.0f, x + 190.0f, 0.0f, x + 150.0f, (float) h, x + 130.0f, (float) h);
        }
        g.setColour(juce::Colours::white.withAlpha(t.dark ? 0.05f : 0.16f));
        g.fillPath(streaks);
        g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::white.withAlpha(t.dark ? 0.12f : 0.45f), 0.0f, juce::Colours::white.withAlpha(0.02f), (float) h * 0.55f));
        g.fillRect(r.withHeight((float) h * 0.5f));
    }
    icons::drawLogo(g, Rectangle<float>(16.0f, 16.0f).withCentre({ 16.0f, (float) h * 0.5f }));
    paint::glowingText(g, window.getName(), r.toNearestInt().withTrimmedLeft(30).withTrimmedRight(120), t, Justification::centredLeft);
}

void AeroLookAndFeel::fillResizableWindowBackground(Graphics& g, int, int, const juce::BorderSize<int>&, juce::ResizableWindow&) { g.fillAll(current.skyUpper); }

void AeroLookAndFeel::drawResizableWindowBorder(Graphics& g, int w, int h, const juce::BorderSize<int>& border, juce::ResizableWindow& window) {
    if (border.isEmpty() || window.isFullScreen())
        return;
    g.setColour(current.frameLine);
    g.drawRect(0, 0, w, h);
}

void AeroLookAndFeel::drawCornerResizer(Graphics& g, int w, int h, bool over, bool dragging) {
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j <= i; ++j) {
            const auto dot = Rectangle<float>((float) (w - 4 - j * 4), (float) (h - 4 - (i - j) * 4), 2.0f, 2.0f);
            g.setColour(over || dragging ? current.accentBright : current.textMuted.withAlpha(0.7f));
            g.fillRect(dot);
        }
}

void AeroLookAndFeel::drawStretchableLayoutResizerBar(Graphics& g, int w, int h, bool vertical, bool over, bool dragging) {
    if (over || dragging)
        g.fillAll(current.accentSoft);
    g.setColour(over ? current.accentBright : current.textMuted.withAlpha(0.6f));
    for (int i = -1; i <= 1; ++i)
        g.fillRect(vertical ? Rectangle<int>(w / 2 - 1, h / 2 + i * 5, 2, 2) : Rectangle<int>(w / 2 + i * 5, h / 2 - 1, 2, 2));
}

void AeroLookAndFeel::drawLasso(Graphics& g, juce::Component& c) {
    g.fillAll(current.accentBright.withAlpha(0.18f));
    g.setColour(current.accentBright);
    g.drawRect(c.getLocalBounds());
}

void AeroLookAndFeel::drawKeymapChangeButton(Graphics& g, int w, int h, juce::Button& b, const juce::String& key) {
    const auto r = Rectangle<int>(w, h).toFloat().reduced(1.0f);
    paint::button(g, r, current, stateOf(b, b.isOver(), b.isDown()), 2.0f);
    g.setColour(key.isEmpty() ? current.leaf : current.text);
    g.setFont(Theme::font(key.isEmpty() ? 14.0f : 11.0f, key.isEmpty()));
    const auto label = key.replace(" + ", "+").replace("ctrl", "Ctrl").replace("shift", "Shift").replace("alt", "Alt");
    g.drawText(key.isEmpty() ? "+" : label, r, Justification::centred);
}

} // namespace sonarium
