#pragma once

#include "ui/Shell.h"

namespace sonarium {

/** Converts between ticks and pixels for a zoomable, scrollable view. */
struct TimeAxis {
    double pixelsPerTick = 0.1, first = 0.0; // `first` is the tick at x = 0

    float x(double tick) const { return (float) ((tick - first) * pixelsPerTick); }
    double tick(float position) const { return first + position / pixelsPerTick; }
    double visible(int width) const { return width / pixelsPerTick; }
    void zoom(double factor, float around, double min, double max) {
        const double anchor = tick(around);
        pixelsPerTick = juce::jlimit(min, max, pixelsPerTick * factor);
        first = juce::jmax(0.0, anchor - around / pixelsPerTick);
    }
    /** The finest grid whose lines stay comfortably apart. */
    int automaticGrid(int ticksPerBar) const;
};

/** Rounds to the grid; a grid of 1 or less leaves the tick alone. */
int snapTick(double tick, int grid);
int snapTickDown(double tick, int grid);

/** Chooses the grid. Remembered per panel. */
class SnapBox : public juce::ComboBox {
public:
    SnapBox(Session&, const juce::String& preferenceKey);
    /** The grid in ticks. Holding Alt while dragging turns it off; callers pass the modifiers. */
    int grid(const TimeAxis&, const juce::ModifierKeys& = {}) const;

private:
    Session& session;
    juce::String key;
};

/** Bars, beats and steps behind notes and clips. */
void paintTimeGrid(juce::Graphics&, juce::Rectangle<int> area, const TimeAxis&, int beatsPerBar, const Theme&, bool shadeBars);

/** Bar numbers above a grid. Click or drag to move the playhead; with loop support, drag with Ctrl or
    the right button to mark the loop region. */
class Ruler : public juce::Component, public juce::SettableTooltipClient {
public:
    Ruler(Session&, TimeAxis&, bool isSong);
    std::function<void(int tick)> onSeek;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;

    static constexpr int markerRow = 14;
    /** Songs with markers get a second row for them. */
    int idealHeight() const { return 20 + (hasMarkers() ? markerRow : 0); }

private:
    int gridTick(float x) const;
    bool hasMarkers() const { return song && ! session.project().markers.empty(); }
    juce::Rectangle<float> boundsOf(const Marker&) const;
    const Marker* markerAt(juce::Point<float>) const;
    void showMenu(const juce::MouseEvent&);
    Session& session;
    TimeAxis& axis;
    bool song, markingLoop = false;
    int loopAnchor = 0;
    Id dragged = 0;
    juce::String gesture;
};

/** The moving line. Only the strips it leaves and enters are repainted. */
class Playhead : public juce::Component {
public:
    Playhead() { setInterceptsMouseClicks(false, false); setSize(5, 10); }
    void place(float x, int height);
    void paint(juce::Graphics&) override;

private:
    float exact = 0.0f;
};

/** Where the current pattern is playing, in ticks from its start, if it is audible right now. */
std::optional<double> patternPosition(const Session&);
/** The length of one round of a pattern in ticks. */
int patternLength(const Project&, Id pattern);

/** Scrolls so that the playhead stays visible while playing. Returns true if the axis moved. */
bool followPlayhead(Session&, TimeAxis&, double tick, int width);

} // namespace sonarium
