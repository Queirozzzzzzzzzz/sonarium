#include "ui/themes/Theme.h"

#include "app/Preferences.h"
#include "ui/themes/AeroLookAndFeel.h"

namespace sonarium {

using juce::Colour;

static Colour hsl(int hue, float s, float l, float alpha = 1.0f) { return Colour::fromHSL((float) hue / 360.0f, s, l, alpha); }
static Colour white(float alpha) { return juce::Colours::white.withAlpha(alpha); }

juce::ColourGradient Gloss::gradient(juce::Rectangle<float> r, bool horizontal) const {
    auto g = horizontal ? juce::ColourGradient::horizontal(top, r.getX(), bottom, r.getRight())
                        : juce::ColourGradient::vertical(top, r.getY(), bottom, r.getBottom());
    g.addColour(0.49, upperMiddle);
    g.addColour(0.51, lowerMiddle);
    return g;
}

/** Tokens ported from Aerium's tokens.css and aero/tokens.css. */
Theme Theme::create(bool dark, bool aero, int hue) {
    Theme t;
    t.dark = dark;
    t.aero = aero;
    t.hue = hue;
    t.accent = dark ? hsl(hue, 0.88f, 0.64f) : hsl(hue, 0.84f, 0.40f);
    t.accentBright = dark ? hsl(hue, 0.95f, 0.70f) : hsl(hue, 0.90f, 0.56f);
    t.accentSoft = dark ? hsl(hue, 0.90f, 0.62f, 0.17f) : hsl(hue, 0.90f, 0.50f, 0.13f);
    t.onAccent = dark ? Colour(0xff04233a) : juce::Colours::white;
    t.warning = dark ? Colour(0xffffcf6b) : Colour(0xffe0951a);

    if (! dark) {
        t.leaf = aero ? Colour(0xff3d9b35) : Colour(0xff2f9a5b);
        t.danger = Colour(0xffc93b50);
        t.text = aero ? Colour(0xff10233a) : Colour(0xff16324a);
        t.textMuted = aero ? Colour(0xff3d566f) : Colour(0xff55728a);
        t.textFaint = aero ? Colour(0xff6a8298) : Colour(0xff8aa2b5);
        t.surface = aero ? juce::Colours::white : Colour(0xfffcfeff);
        t.surfaceSunken = aero ? Colour(0xfff0f6fb) : Colour(0xffeef7fc);
        t.line = aero ? Colour(48, 88, 128).withAlpha(0.22f) : Colour(44, 110, 156).withAlpha(0.18f);
        t.glass = aero ? Colour(200, 224, 244).withAlpha(0.42f) : white(0.42f);
        t.glassStrong = aero ? Colour(242, 248, 253).withAlpha(0.95f) : Colour(250, 254, 255).withAlpha(0.9f);
        t.glassEdge = white(0.85f);
        t.frameLine = aero ? Colour(22, 56, 90).withAlpha(0.62f) : Colour(44, 110, 156).withAlpha(0.30f);
        t.titleGlow = white(0.75f);
        t.shadow = Colour(8, 36, 66).withAlpha(0.42f);

        t.button = aero ? Gloss { Colour(0xfff6f8fa), Colour(0xffe9eef3), Colour(0xffdae2ea), Colour(0xffcbd6e0) }
                        : Gloss { Colour(0xffffffff), Colour(0xfff1f9fd), Colour(0xffe1f1f9), Colour(0xffeef8fc) };
        t.buttonHover = { hsl(hue, 0.90f, 0.97f), hsl(hue, 0.88f, 0.92f), hsl(hue, 0.84f, 0.84f), hsl(hue, 0.84f, 0.78f) };
        t.buttonDown = { hsl(hue, 0.70f, 0.86f), hsl(hue, 0.68f, 0.76f), hsl(hue, 0.66f, 0.66f), hsl(hue, 0.70f, 0.74f) };
        t.buttonLine = aero ? Colour(0xff6f8597) : Colour(0xffa9c9dc);
        t.toolbar = aero ? Gloss { Colour(0xfffbfdff), Colour(0xffeaf2fa), Colour(0xffdae7f4), Colour(0xffe4eef8) }
                         : Gloss { Colour(0xfffbfeff), Colour(0xfff3fafd), Colour(0xffebf6fb), Colour(0xffeff8fc) };
        t.select = { hsl(hue, 1.0f, 0.95f), hsl(hue, 0.96f, 0.91f), hsl(hue, 0.94f, 0.87f), hsl(hue, 0.92f, 0.84f) };
        t.selectLine = hsl(hue, 0.70f, 0.62f);
        t.hover = { hsl(hue, 1.0f, 0.985f), hsl(hue, 0.98f, 0.965f), hsl(hue, 0.96f, 0.945f), hsl(hue, 0.95f, 0.93f) };
        t.hoverLine = hsl(hue, 0.75f, 0.78f);
        t.scrollTrack = aero ? Colour(0xffeef0f2) : Colour(0x14306090);
        t.scrollThumb = { Colour(0xfff7f8f9), Colour(0xffe4e7eb), Colour(0xffcdd3d9), Colour(0xffdde2e7) };
        t.scrollThumbHover = { hsl(hue, 0.90f, 0.93f), hsl(hue, 0.82f, 0.84f), hsl(hue, 0.76f, 0.70f), hsl(hue, 0.82f, 0.80f) };

        t.skyTop = aero ? Colour(0xff7db4e4) : Colour(0xffbfe4fb);
        t.skyUpper = aero ? Colour(0xffacd6f4) : Colour(0xffd2edfc);
        t.skyMiddle = aero ? Colour(0xffd3eef8) : Colour(0xffe4f6fb);
        t.skyLower = aero ? Colour(0xffc9ecd6) : Colour(0xffe2f7ee);
        t.skyBottom = aero ? Colour(0xff9fd48f) : Colour(0xffd0efdc);
        t.caustic = white(0.72f);
        t.sceneOpacity = aero ? 1.0f : 0.45f;

        t.gridBack = Colour(0xfff4f9fc);
        t.gridShade = Colour(0xffe8f1f7);
        t.gridStep = Colour(0xffdbe6ee);
        t.gridBeat = Colour(0xffbccdda);
        t.gridBar = Colour(0xff89a4b8);
        t.meterBack = Colour(0xffd3dde5);
        t.lcdTop = Colour(0xff123b57);
        t.lcdBottom = Colour(0xff1b567c);

        t.knobTop = Colour(0xfffdfeff);
        t.knobBottom = Colour(0xffb4c5d4);
        t.ledOff = Colour(0xffa9b9c6);
        t.tooltipTop = juce::Colours::white;
        t.tooltipBottom = Colour(0xffe4e9f6);
        t.tooltipLine = Colour(0xff767676);
        t.stepOff = Colour(0xffe2ebf2);
        t.stepOffAlternate = Colour(0xffb7cfe0);
        t.stepLine = Colour(0xff8ba6ba);
    } else {
        t.leaf = aero ? Colour(0xff7fd873) : Colour(0xff6fd49a);
        t.danger = Colour(0xffff7b8d);
        t.text = aero ? Colour(0xffe2f0fb) : Colour(0xffdcedf9);
        t.textMuted = aero ? Colour(0xffa3c0d6) : Colour(0xff92b1c8);
        t.textFaint = aero ? Colour(0xff7593ab) : Colour(0xff63829a);
        t.surface = aero ? Colour(0xff0f2033) : Colour(0xff0e2032);
        t.surfaceSunken = aero ? Colour(0xff0a1827) : Colour(0xff0a1928);
        t.line = Colour(150, 205, 245).withAlpha(0.18f);
        t.glass = aero ? Colour(34, 74, 116).withAlpha(0.5f) : Colour(24, 58, 88).withAlpha(0.46f);
        t.glassStrong = Colour(19, 40, 63).withAlpha(0.96f);
        t.glassEdge = aero ? Colour(170, 222, 255).withAlpha(0.22f) : Colour(150, 218, 255).withAlpha(0.15f);
        t.frameLine = aero ? Colour(0, 6, 14).withAlpha(0.85f) : Colour(0, 10, 22).withAlpha(0.6f);
        t.titleGlow = Colour(3, 16, 30).withAlpha(0.7f);
        t.shadow = Colour(0, 4, 10).withAlpha(0.65f);

        t.button = aero ? Gloss { Colour(0xff34506b), Colour(0xff2a435c), Colour(0xff1f354b), Colour(0xff22394f) }
                        : Gloss { Colour(0xff24435e), Colour(0xff1d3850), Colour(0xff183149), Colour(0xff1c3750) };
        t.buttonHover = { hsl(hue, 0.55f, 0.42f), hsl(hue, 0.58f, 0.34f), hsl(hue, 0.70f, 0.24f), hsl(hue, 0.75f, 0.32f) };
        t.buttonDown = { hsl(hue, 0.65f, 0.18f), hsl(hue, 0.68f, 0.21f), hsl(hue, 0.70f, 0.24f), hsl(hue, 0.70f, 0.28f) };
        t.buttonLine = aero ? Colour(0xff6b8ba8) : Colour(0xff3d6484);
        t.toolbar = aero ? Gloss { Colour(0xff22405e), Colour(0xff1a344f), Colour(0xff132a42), Colour(0xff173049) }
                         : Gloss { Colour(0xff17324a), Colour(0xff142c42), Colour(0xff11283d), Colour(0xff132b41) };
        t.select = { hsl(hue, 0.60f, 0.36f), hsl(hue, 0.64f, 0.32f), hsl(hue, 0.68f, 0.28f), hsl(hue, 0.70f, 0.25f) };
        t.selectLine = hsl(hue, 0.70f, 0.52f);
        t.hover = { hsl(hue, 0.55f, 0.24f), hsl(hue, 0.56f, 0.22f), hsl(hue, 0.58f, 0.20f), hsl(hue, 0.60f, 0.19f) };
        t.hoverLine = hsl(hue, 0.60f, 0.42f);
        t.scrollTrack = aero ? Colour(0xff0d1d2e) : Colour(0x20a0d0f0);
        t.scrollThumb = { Colour(0xff3d5872), Colour(0xff2e465e), Colour(0xff233950), Colour(0xff2c445b) };
        t.scrollThumbHover = { hsl(hue, 0.55f, 0.46f), hsl(hue, 0.60f, 0.36f), hsl(hue, 0.70f, 0.28f), hsl(hue, 0.65f, 0.36f) };

        t.skyTop = aero ? Colour(0xff04101f) : Colour(0xff06182a);
        t.skyUpper = aero ? Colour(0xff0a2647) : Colour(0xff0a2540);
        t.skyMiddle = aero ? Colour(0xff0d3a5a) : Colour(0xff0a2c40);
        t.skyLower = aero ? Colour(0xff0c3d42) : Colour(0xff0a2c38);
        t.skyBottom = aero ? Colour(0xff0e3521) : Colour(0xff0c2e27);
        t.caustic = Colour(90, 210, 255).withAlpha(0.18f);
        t.sceneOpacity = aero ? 0.38f : 0.2f;

        t.gridBack = Colour(0xff11253a);
        t.gridShade = Colour(0xff0d1e30);
        t.gridStep = Colour(0xff1a3249);
        t.gridBeat = Colour(0xff28465f);
        t.gridBar = Colour(0xff44698a);
        t.meterBack = Colour(0xff0a1725);
        t.lcdTop = Colour(0xff030d17);
        t.lcdBottom = Colour(0xff082036);

        t.knobTop = Colour(0xff4d6d8a);
        t.knobBottom = Colour(0xff162a3e);
        t.ledOff = Colour(0xff243a50);
        t.tooltipTop = Colour(0xff28435e);
        t.tooltipBottom = Colour(0xff172b40);
        t.tooltipLine = t.buttonLine;
        t.stepOff = Colour(0xff1a3046);
        t.stepOffAlternate = Colour(0xff27435c);
        t.stepLine = Colour(0xff45688a);
    }
    t.icon = t.accent;
    t.closeButton = { Colour(0xffe6b0a6), Colour(0xffcf7564), Colour(0xffb23f2b), Colour(0xffc8604a) };
    t.closeButtonHover = { Colour(0xfffbc4b4), Colour(0xffee7a5c), Colour(0xffd5300f), Colour(0xfff5803c) };
    t.keyWhite = dark ? Colour(0xffc9dbe8) : Colour(0xffffffff);
    t.keyBlack = dark ? Colour(0xff16283a) : Colour(0xff34495c);
    t.playhead = dark ? Colour(0xffffb347) : Colour(0xffe8720c);
    t.lcdText = Colour(0xffbdf1ff);
    t.lcdDim = Colour(0xff6fb2cf);
    t.meterLow = Colour(0xff46c35a);
    t.meterMid = Colour(0xffe9c62f);
    t.meterHigh = Colour(0xffec4a35);
    if (! aero) {
        t.radiusSmall = 6.0f;
        t.radius = 8.0f;
        t.radiusLarge = 12.0f;
    }
    return t;
}

/** Neutral greys on black. Colour is left to the accent and to what the user has coloured. */
Theme Theme::createBlack(int hue) {
    const auto flat = [](Colour c) { return Gloss { c, c, c, c }; };
    auto t = create(true, false, hue);
    t.black = true;
    t.leaf = Colour(0xff5fd08a);
    t.danger = Colour(0xffff6b74);
    t.text = Colour(0xffececee);
    t.textMuted = Colour(0xffa6a6ad);
    t.textFaint = Colour(0xff7c7c84);
    t.onAccent = Colour(0xff0a0a0b);
    t.icon = Colour(0xffcfcfd4);
    t.surface = Colour(0xff121214);
    t.surfaceSunken = Colour(0xff0b0b0c);
    t.line = white(0.09f);
    t.glass = Colour(0xff1b1b1e);
    t.glassStrong = Colour(0xff151517);
    t.glassEdge = juce::Colours::transparentBlack;
    t.frameLine = Colour(0xff34343a);
    t.titleGlow = juce::Colours::transparentBlack;
    t.shadow = juce::Colours::black.withAlpha(0.7f);

    t.button = flat(Colour(0xff232327));
    t.buttonHover = flat(Colour(0xff313137));
    t.buttonDown = flat(hsl(hue, 0.55f, 0.27f));
    t.buttonLine = Colour(0xff3d3d44);
    t.toolbar = flat(Colour(0xff18181b));
    t.select = flat(hsl(hue, 0.45f, 0.22f));
    t.selectLine = hsl(hue, 0.60f, 0.50f);
    t.hover = flat(Colour(0xff26262a));
    t.hoverLine = Colour(0xff3d3d44);
    t.scrollTrack = juce::Colours::transparentBlack;
    t.scrollThumb = flat(Colour(0xff404047));
    t.scrollThumbHover = flat(Colour(0xff63636c));

    t.skyTop = t.skyUpper = t.skyMiddle = t.skyLower = t.skyBottom = Colour(0xff050506);
    t.caustic = juce::Colours::transparentBlack;
    t.sceneOpacity = 0.0f;

    t.gridBack = Colour(0xff141416);
    t.gridShade = Colour(0xff0e0e10);
    t.gridStep = Colour(0xff1f1f23);
    t.gridBeat = Colour(0xff2e2e34);
    t.gridBar = Colour(0xff50505a);
    t.keyWhite = Colour(0xffd9d9dc);
    t.keyBlack = Colour(0xff1c1c1f);
    t.meterBack = Colour(0xff0a0a0b);
    t.lcdTop = t.lcdBottom = Colour(0xff0a0a0b);
    t.lcdText = Colour(0xfff2f2f4);
    t.lcdDim = Colour(0xff8e8e96);

    t.knobTop = Colour(0xff38383e);
    t.knobBottom = Colour(0xff2a2a2f);
    t.ledOff = Colour(0xff34343a);
    t.tooltipTop = t.tooltipBottom = Colour(0xff242428);
    t.tooltipLine = Colour(0xff4a4a52);
    t.stepOff = Colour(0xff1f1f23);
    t.stepOffAlternate = Colour(0xff303036);
    t.stepLine = Colour(0xff45454d);

    t.radiusSmall = 3.0f;
    t.radius = 4.0f;
    t.radiusLarge = 7.0f;
    return t;
}

Theme Theme::from(const Preferences& p) { return p.black() ? createBlack(p.accentHue()) : create(p.dark(), p.aero(), p.accentHue()); }

const Theme& Theme::of(const juce::Component& c) {
    if (auto* laf = dynamic_cast<AeroLookAndFeel*>(&c.getLookAndFeel()))
        return laf->theme();
    static const auto fallback = create(false, true, 200);
    return fallback;
}

juce::Font Theme::font(float pixelSize, bool bold) {
    return juce::Font(juce::FontOptions {}.withName("Segoe UI").withStyle(bold ? "Semibold" : "Regular").withPointHeight(pixelSize));
}

} // namespace sonarium
