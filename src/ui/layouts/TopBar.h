#pragma once

#include "ui/Shell.h"
#include "ui/components/Controls.h"

namespace sonarium {

/** A round glass button, as in the media player of Windows 7. */
class OrbButton : public juce::Button {
public:
    OrbButton(const juce::String& name, Icon, juce::Colour tint, const juce::String& tooltip);
    void setIcon(Icon i) { if (icon != i) { icon = i; repaint(); } }
    void paintButton(juce::Graphics&, bool over, bool down) override;
    bool hitTest(int x, int y) override;

private:
    Icon icon;
    juce::Colour tint;
};

/** What can be undone and redone, to go several steps at once. */
juce::PopupMenu historyMenu(Session&);

/** Menus, hints, transport, tempo, position, pattern choice, panel buttons and the master level. */
class TopBar : public Panel {
public:
    TopBar(Shell&, juce::MenuBarModel&);

    static constexpr int height = 58;
    void setHint(const juce::String&);
    /** Which panel buttons are lit. */
    void setPanelVisible(PanelType, bool);

    void frame() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void projectChanged(const Project&, const Project&) override { refresh(); }
    void selectionChanged() override { refresh(); }
    void transportChanged() override { refresh(); }

private:
    /** Position and time on a glass display. */
    struct Display : juce::Component, juce::SettableTooltipClient {
        explicit Display(TopBar& b) : bar(b) { setTooltip("Song position. Click to switch between bars and time"); }
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override { showTime = ! showTime; repaint(); }
        TopBar& bar;
        juce::String text;
        bool showTime = false;
    };
    /** Switches between looping one pattern and playing the whole song. */
    struct ModeSwitch : juce::Component, juce::SettableTooltipClient {
        explicit ModeSwitch(TopBar& b) : bar(b) { setTooltip("Play the current pattern or the whole song (L)"); }
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override { bar.session.setSongMode(! bar.session.songMode()); }
        TopBar& bar;
    };
    struct Hint : juce::Component {
        void paint(juce::Graphics&) override;
        juce::String text;
    };

    void refresh();
    juce::String positionText(double tick) const;
    void showPatternMenu();

    juce::MenuBarComponent menu;
    Hint hint;
    ModeSwitch mode { *this };
    OrbButton play { "Play", Icon::play, juce::Colour(0xff39a0e8), "Play or pause (Space)" };
    OrbButton stop { "Stop", Icon::stop, juce::Colour(0xff8fb2cc), "Stop; press again to return to the start" };
    OrbButton record { "Record", Icon::record, juce::Colour(0xffe06a5a), "Record; right click to choose notes or audio (R)" };
    ToolButton metronome { "Metronome", Icon::metronome, "Metronome (Ctrl+M)" };
    ToolButton loop { "Loop", Icon::loop, "Loop the marked region of the song" };
    ToolButton typing { "Typing keyboard", Icon::keyboard, "Play notes with the computer keyboard (Ctrl+T)" };
    ValueControl tempo { ValueControl::Style::number, tempoSpec() };
    Display display { *this };
    juce::TextButton pattern;
    ToolButton previousPattern { "Previous pattern", Icon::up, "Previous pattern" }, nextPattern { "Next pattern", Icon::down, "Next pattern" };
    ToolButton addPattern { "New pattern", Icon::plus, "New pattern (F4)" };
    std::map<PanelType, std::unique_ptr<ToolButton>> panels;
    ToolButton undo { "Undo", Icon::undo, "Undo (Ctrl+Z)" }, redo { "Redo", Icon::redo, "Redo (Ctrl+Y)" };
    ToolButton save { "Save", Icon::save, "Save the project (Ctrl+S)" };
    ValueControl master { ValueControl::Style::knob, volumeSpec() };
    LevelMeter meter { 2, false };
    juce::Label load;
    int frameCount = 0;
};

} // namespace sonarium
