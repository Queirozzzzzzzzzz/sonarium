#include "ui/themes/Paint.h"

namespace sonarium::paint {

using juce::Colour;
using juce::Rectangle;

static juce::Path rounded(Rectangle<float> r, float radius, bool flatLeft = false, bool flatRight = false) {
    juce::Path p;
    p.addRoundedRectangle(r.getX(), r.getY(), r.getWidth(), r.getHeight(), radius, radius, ! flatLeft, ! flatRight, ! flatLeft, ! flatRight);
    return p;
}

void button(juce::Graphics& g, Rectangle<float> r, const Theme& t, ButtonState state, float radius, bool flatLeft, bool flatRight) {
    if (radius < 0.0f)
        radius = t.radiusSmall;
    r = r.reduced(0.5f);
    const auto& gloss = state == ButtonState::hover ? t.buttonHover : state == ButtonState::normal ? t.button : t.buttonDown;
    const auto shape = rounded(r, radius, flatLeft, flatRight);
    g.setGradientFill(gloss.gradient(r));
    g.fillPath(shape);
    if (t.black) {
        // flat: the colour alone shows the state
    } else if (state == ButtonState::down || state == ButtonState::on) { // pressed in: shadow at the top
        g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::black.withAlpha(0.22f), r.getY(), juce::Colours::transparentBlack, r.getY() + 5.0f));
        g.fillPath(shape);
    } else {
        g.setColour(t.glassEdge.withMultipliedAlpha(0.9f));
        g.strokePath(rounded(r.reduced(1.0f), juce::jmax(0.0f, radius - 1.0f), flatLeft, flatRight), juce::PathStrokeType(1.0f));
    }
    g.setColour(state == ButtonState::normal ? t.buttonLine : t.selectLine.darker(t.dark ? 0.0f : 0.25f));
    g.strokePath(shape, juce::PathStrokeType(1.0f));
}

void field(juce::Graphics& g, Rectangle<float> r, const Theme& t, bool focused) {
    const float radius = t.aero ? 2.0f : t.radiusSmall;
    r = r.reduced(0.5f);
    g.setColour(t.surface);
    g.fillRoundedRectangle(r, radius);
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::black.withAlpha(0.10f), r.getY(), juce::Colours::transparentBlack, r.getY() + 3.5f));
    g.fillRoundedRectangle(r, radius);
    g.setColour(focused ? t.accentBright : t.buttonLine.withMultipliedAlpha(0.8f));
    g.drawRoundedRectangle(r, radius, focused ? 1.5f : 1.0f);
}

void lcd(juce::Graphics& g, Rectangle<float> r, const Theme& t) {
    r = r.reduced(0.5f);
    const float radius = t.radius;
    g.setGradientFill(juce::ColourGradient::vertical(t.lcdTop, r.getY(), t.lcdBottom, r.getBottom()));
    g.fillRoundedRectangle(r, radius);
    if (t.black) {
        g.setColour(t.buttonLine);
        g.drawRoundedRectangle(r, radius, 1.0f);
        return;
    }
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::white.withAlpha(0.20f), r.getY(), juce::Colours::white.withAlpha(0.05f), r.getCentreY()));
    g.fillRoundedRectangle(r.withHeight(r.getHeight() * 0.48f).reduced(1.0f, 0.5f), radius);
    g.setColour(juce::Colours::black.withAlpha(0.55f));
    g.drawRoundedRectangle(r, radius, 1.0f);
    g.setColour(juce::Colours::white.withAlpha(t.dark ? 0.08f : 0.35f));
    g.drawLine(r.getX() + radius, r.getBottom() + 0.5f, r.getRight() - radius, r.getBottom() + 0.5f, 1.0f);
}

void toolbar(juce::Graphics& g, Rectangle<int> r, const Theme& t) {
    g.setGradientFill(t.toolbar.gradient(r.toFloat()));
    g.fillRect(r);
    g.setColour(t.line);
    g.fillRect(r.removeFromBottom(1));
}

void selection(juce::Graphics& g, Rectangle<float> r, const Theme& t, bool hoverOnly) {
    r = r.reduced(0.5f);
    const float radius = t.aero ? 2.5f : t.radiusSmall;
    g.setGradientFill((hoverOnly ? t.hover : t.select).gradient(r));
    g.fillRoundedRectangle(r, radius);
    g.setColour(t.glassEdge.withMultipliedAlpha(0.7f));
    g.drawRoundedRectangle(r.reduced(1.0f), radius - 1.0f, 1.0f);
    g.setColour(hoverOnly ? t.hoverLine : t.selectLine);
    g.drawRoundedRectangle(r, radius, 1.0f);
}

void shine(juce::Graphics& g, Rectangle<float> r, float radius, float strength) {
    const auto upper = r.withHeight(r.getHeight() * 0.5f);
    g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::white.withAlpha(0.65f * strength), upper.getY(),
                                                     juce::Colours::white.withAlpha(0.18f * strength), upper.getBottom()));
    juce::Path p;
    p.addRoundedRectangle(upper.getX(), upper.getY(), upper.getWidth(), upper.getHeight(), radius, radius, true, true, false, false);
    g.fillPath(p);
}

void knob(juce::Graphics& g, Rectangle<float> r, const Theme& t, float proportion, float origin, Colour colour, bool hovered, bool enabled) {
    const float size = juce::jmin(r.getWidth(), r.getHeight());
    r = r.withSizeKeepingCentre(size, size).reduced(1.0f);
    const auto centre = r.getCentre();
    const float radius = r.getWidth() * 0.5f, start = -2.4f, sweep = 4.8f;
    const auto angleAt = [&](float p) { return start + sweep * p; };
    if (! enabled)
        colour = t.textFaint;

    // The value ring
    const float ring = juce::jmax(2.0f, radius * 0.16f), ringRadius = radius - ring * 0.5f;
    juce::Path track, value;
    track.addCentredArc(centre.x, centre.y, ringRadius, ringRadius, 0.0f, start, start + sweep, true);
    g.setColour(t.dark ? juce::Colours::black.withAlpha(0.45f) : juce::Colours::black.withAlpha(0.14f));
    g.strokePath(track, juce::PathStrokeType(ring, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (std::abs(proportion - origin) > 0.002f) {
        value.addCentredArc(centre.x, centre.y, ringRadius, ringRadius, 0.0f, angleAt(juce::jmin(origin, proportion)), angleAt(juce::jmax(origin, proportion)), true);
        g.setColour(hovered ? colour.brighter(0.25f) : colour);
        g.strokePath(value, juce::PathStrokeType(ring, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // The cap: glossy glass in Aero mode, softer otherwise
    const auto cap = r.reduced(ring + radius * 0.10f);
    g.setColour(juce::Colours::black.withAlpha(t.dark ? 0.5f : 0.25f));
    g.fillEllipse(cap.translated(0.0f, radius * 0.08f).expanded(0.6f));
    g.setGradientFill(juce::ColourGradient(hovered ? t.knobTop.interpolatedWith(t.accentBright, 0.15f) : t.knobTop, centre.x, cap.getY(),
                                           hovered ? t.knobBottom.interpolatedWith(t.accentBright, 0.25f) : t.knobBottom, centre.x, cap.getBottom(), false));
    g.fillEllipse(cap);
    if (t.aero) {
        g.setGradientFill(juce::ColourGradient(juce::Colours::white.withAlpha(t.dark ? 0.32f : 0.9f), centre.x, cap.getY(),
                                               juce::Colours::white.withAlpha(0.02f), centre.x, centre.y + 1.0f, false));
        g.fillEllipse(cap.reduced(cap.getWidth() * 0.12f, cap.getHeight() * 0.06f).withHeight(cap.getHeight() * 0.5f));
    }
    g.setColour(t.buttonLine.withMultipliedAlpha(0.9f));
    g.drawEllipse(cap, 0.9f);

    // Pointer
    const auto direction = juce::Point<float>(std::sin(angleAt(proportion)), -std::cos(angleAt(proportion)));
    const float capRadius = cap.getWidth() * 0.5f;
    g.setColour(enabled ? (t.dark ? juce::Colours::white : t.text) : t.textFaint);
    g.drawLine({ centre + direction * capRadius * 0.35f, centre + direction * capRadius * 0.88f }, juce::jmax(1.4f, radius * 0.12f));
}

void faderCap(juce::Graphics& g, Rectangle<float> r, const Theme& t, bool hovered, bool vertical) {
    const float radius = t.aero ? 2.0f : 4.0f;
    g.setColour(juce::Colours::black.withAlpha(0.28f));
    g.fillRoundedRectangle(r.translated(0.0f, 1.5f), radius);
    g.setGradientFill((hovered ? t.buttonHover : t.button).gradient(r));
    g.fillRoundedRectangle(r, radius);
    g.setColour(t.glassEdge);
    g.drawRoundedRectangle(r.reduced(1.0f), radius, 0.8f);
    g.setColour(t.buttonLine);
    g.drawRoundedRectangle(r, radius, 1.0f);
    g.setColour(t.accent);
    if (vertical)
        g.fillRect(r.reduced(3.0f, 0.0f).withSizeKeepingCentre(r.getWidth() - 6.0f, 1.6f));
    else
        g.fillRect(r.withSizeKeepingCentre(1.6f, r.getHeight() - 6.0f));
}

void block(juce::Graphics& g, Rectangle<float> r, Colour colour, const Theme& t, bool selected, float radius) {
    if (selected)
        colour = colour.interpolatedWith(t.dark ? juce::Colours::white : t.playhead, t.dark ? 0.45f : 0.55f);
    r = r.reduced(0.5f);
    if (r.getWidth() < 3.0f) {
        g.setColour(colour);
        g.fillRect(r);
        return;
    }
    if (t.black) {
        g.setColour(colour);
        g.fillRoundedRectangle(r, radius);
        g.setColour(selected ? juce::Colours::white : colour.darker(0.55f));
        g.drawRoundedRectangle(r, radius, 1.0f);
        return;
    }
    const auto light = colour.interpolatedWith(juce::Colours::white, t.dark ? 0.12f : 0.32f);
    if (t.aero) {
        juce::ColourGradient fill(light, 0.0f, r.getY(), colour.darker(0.12f), 0.0f, r.getBottom(), false);
        fill.addColour(0.49, colour.interpolatedWith(light, 0.45f));
        fill.addColour(0.51, colour);
        g.setGradientFill(fill);
    } else {
        g.setGradientFill(juce::ColourGradient::vertical(light, r.getY(), colour, r.getBottom()));
    }
    g.fillRoundedRectangle(r, radius);
    g.setColour(juce::Colours::white.withAlpha(t.dark ? 0.16f : 0.45f));
    g.drawHorizontalLine((int) r.getY() + 1, r.getX() + 1.0f, r.getRight() - 1.0f);
    g.setColour(selected ? (t.dark ? juce::Colours::white : colour.darker(0.9f)) : colour.darker(0.55f));
    g.drawRoundedRectangle(r, radius, 1.0f);
}

void led(juce::Graphics& g, Rectangle<float> r, Colour colour, bool on, const Theme& t) {
    r = r.reduced(1.0f);
    if (t.black) {
        g.setColour(on ? colour : t.ledOff);
        g.fillEllipse(r);
        return;
    }
    if (on) {
        g.setColour(colour.withAlpha(0.35f));
        g.fillEllipse(r.expanded(1.8f));
    }
    const auto body = on ? colour : t.ledOff;
    g.setGradientFill(juce::ColourGradient(body.brighter(on ? 0.7f : 0.3f), r.getCentreX(), r.getY(), body.darker(0.25f), r.getCentreX(), r.getBottom(), false));
    g.fillEllipse(r);
    g.setColour(juce::Colours::white.withAlpha(on ? 0.75f : 0.35f));
    g.fillEllipse(r.reduced(r.getWidth() * 0.24f, r.getHeight() * 0.12f).withHeight(r.getHeight() * 0.32f));
    g.setColour(body.darker(0.8f).withAlpha(0.8f));
    g.drawEllipse(r, 0.8f);
}

void glowingText(juce::Graphics& g, const juce::String& text, Rectangle<int> r, const Theme& t, juce::Justification j, bool bold) {
    g.setFont(Theme::font(12.0f, bold));
    if (t.aero) {
        g.setColour(t.titleGlow.withMultipliedAlpha(0.35f));
        for (const auto& offset : { juce::Point<int>(-1, 0), juce::Point<int>(1, 0), juce::Point<int>(0, -1), juce::Point<int>(0, 1), juce::Point<int>(-2, 1), juce::Point<int>(2, 1) })
            g.drawText(text, r + offset, j);
    }
    g.setColour(t.text);
    g.drawText(text, r, j);
}

Colour textOn(Colour background) { return background.getPerceivedBrightness() > 0.6f ? Colour(0xff10233a) : juce::Colours::white; }

} // namespace sonarium::paint
