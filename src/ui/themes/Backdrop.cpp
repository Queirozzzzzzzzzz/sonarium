#include "ui/themes/Backdrop.h"

#include "project/FactoryContent.h"

namespace sonarium {

using juce::Colour;

/** Averages neighbours twice in each direction; on an image this small that is a wide, smooth blur. */
static void blur(juce::Image& image, int radius) {
    const int w = image.getWidth(), h = image.getHeight();
    juce::Image::BitmapData data(image, juce::Image::BitmapData::readWrite);
    std::vector<juce::PixelRGB> line((size_t) juce::jmax(w, h));
    const auto pass = [&](int count, auto&& pixelAt) {
        for (int i = 0; i < count; ++i)
            line[(size_t) i] = *pixelAt(i);
        for (int i = 0; i < count; ++i) {
            int r = 0, g = 0, b = 0, n = 0;
            for (int j = juce::jmax(0, i - radius); j <= juce::jmin(count - 1, i + radius); ++j, ++n) {
                r += line[(size_t) j].getRed();
                g += line[(size_t) j].getGreen();
                b += line[(size_t) j].getBlue();
            }
            pixelAt(i)->setARGB(255, (juce::uint8) (r / n), (juce::uint8) (g / n), (juce::uint8) (b / n));
        }
    };
    for (int repeat = 0; repeat < 2; ++repeat) {
        for (int y = 0; y < h; ++y)
            pass(w, [&](int i) { return (juce::PixelRGB*) data.getPixelPointer(i, y); });
        for (int x = 0; x < w; ++x)
            pass(h, [&](int i) { return (juce::PixelRGB*) data.getPixelPointer(x, i); });
    }
}

void Backdrop::update(juce::Rectangle<int> area, float scale, const Theme& t) {
    if (theme && area == bounds && juce::approximatelyEqual(scale, pixelScale) && t.dark == theme->dark && t.aero == theme->aero && t.black == theme->black && t.hue == theme->hue)
        return;
    bounds = area;
    pixelScale = scale;
    theme = t;
    stale = true;
}

void Backdrop::render() const {
    if (! std::exchange(stale, false))
        return;
    const auto& t = *theme;
    const int w = juce::jmax(1, juce::roundToInt((float) bounds.getWidth() * pixelScale)), h = juce::jmax(1, juce::roundToInt((float) bounds.getHeight() * pixelScale));
    const auto full = juce::Rectangle<int>(w, h).toFloat();

    juce::Image image(juce::Image::RGB, w, h, false, juce::SoftwareImageType());
    {
        juce::Graphics g(image);
        juce::ColourGradient sky(t.skyTop, 0.0f, 0.0f, t.skyBottom, 0.0f, full.getHeight(), false);
        sky.addColour(0.30, t.skyUpper);
        sky.addColour(0.60, t.skyMiddle);
        sky.addColour(0.82, t.skyLower);
        g.setGradientFill(sky);
        g.fillRect(full);
        if (! t.black) {
            // Light falling through water
            juce::Random random(7);
            for (int i = 0; i < 9; ++i) {
                const auto centre = juce::Point<float>(random.nextFloat() * full.getWidth(), random.nextFloat() * full.getHeight() * 0.55f);
                const float radius = full.getHeight() * (0.12f + random.nextFloat() * 0.25f);
                juce::ColourGradient glow(t.caustic.withMultipliedAlpha(0.5f), centre, t.caustic.withAlpha(0.0f), centre.translated(radius, 0.0f), true);
                g.setGradientFill(glow);
                g.fillEllipse(juce::Rectangle<float>(radius * 2.4f, radius * 1.1f).withCentre(centre));
            }
            static const auto scene = juce::Drawable::createFromSVGString(FactoryContent::textAsset("scene.svg"));
            if (scene != nullptr) {
                const juce::RectanglePlacement placement(juce::RectanglePlacement::fillDestination | juce::RectanglePlacement::xMid | juce::RectanglePlacement::yBottom);
                scene->draw(g, t.sceneOpacity, placement.getTransformToFit({ 0.0f, 0.0f, 1600.0f, 900.0f }, full));
            }
        }
    }
    auto small = image.rescaled(juce::jmax(1, w / 8), juce::jmax(1, h / 8), juce::Graphics::highResamplingQuality).convertedToFormat(juce::Image::RGB);
    blur(small, 5);
    sharp = juce::NativeImageType().convert(image);
    frosted = juce::NativeImageType().convert(small);
}

void Backdrop::paint(juce::Graphics& g, juce::Rectangle<int> area) const {
    render();
    if (! sharp.isValid())
        return;
    juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(area);
    g.drawImage(sharp, bounds.toFloat());
}

void Backdrop::paintGlass(juce::Graphics& g, juce::Rectangle<int> area, juce::Point<int> origin) const {
    render();
    if (! frosted.isValid())
        return;
    juce::Graphics::ScopedSaveState state(g);
    if (! g.reduceClipRegion(area))
        return;
    g.setImageResamplingQuality(juce::Graphics::mediumResamplingQuality);
    g.drawImage(frosted, (bounds - origin).toFloat());
}

} // namespace sonarium
