#pragma once

#include "ui/themes/Paint.h"

namespace sonarium {

/** Draws every standard control from the current Theme. One instance is the application default. */
class AeroLookAndFeel : public juce::LookAndFeel_V4 {
public:
    AeroLookAndFeel() { setTheme(Theme::create(false, true, 200)); }

    const Theme& theme() const { return current; }
    void setTheme(const Theme&);

    // Buttons
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    juce::Font getTextButtonFont(juce::TextButton&, int) override { return Theme::font(12.0f); }
    void drawToggleButton(juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
    void drawTickBox(juce::Graphics&, juce::Component&, float x, float y, float w, float h, bool ticked, bool enabled, bool over, bool down) override;

    // Lists, menus and text
    void drawPopupMenuBackgroundWithOptions(juce::Graphics&, int w, int h, const juce::PopupMenu::Options&) override;
    void drawPopupMenuItem(juce::Graphics&, const juce::Rectangle<int>&, bool separator, bool active, bool highlighted, bool ticked, bool subMenu,
                           const juce::String& text, const juce::String& shortcut, const juce::Drawable* icon, const juce::Colour*) override;
    void drawPopupMenuSectionHeader(juce::Graphics&, const juce::Rectangle<int>&, const juce::String&) override;
    void getIdealPopupMenuItemSize(const juce::String&, bool separator, int standardHeight, int& width, int& height) override;
    juce::Font getPopupMenuFont() override { return Theme::font(12.0f); }
    int getPopupMenuBorderSizeWithOptions(const juce::PopupMenu::Options&) override { return 3; }
    void drawMenuBarBackground(juce::Graphics&, int, int, bool, juce::MenuBarComponent&) override {}
    void drawMenuBarItem(juce::Graphics&, int w, int h, int, const juce::String&, bool over, bool open, bool, juce::MenuBarComponent&) override;
    juce::Font getMenuBarFont(juce::MenuBarComponent&, int, const juce::String&) override { return Theme::font(12.0f); }
    int getMenuBarItemWidth(juce::MenuBarComponent&, int, const juce::String&) override;
    void drawComboBox(juce::Graphics&, int w, int h, bool down, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override { return Theme::font(12.0f); }
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    void fillTextEditorBackground(juce::Graphics&, int w, int h, juce::TextEditor&) override;
    void drawTextEditorOutline(juce::Graphics&, int, int, juce::TextEditor&) override {}
    juce::Font getLabelFont(juce::Label& l) override { return l.getFont(); }
    void drawTreeviewPlusMinusBox(juce::Graphics&, const juce::Rectangle<float>&, juce::Colour, bool open, bool over) override;
    juce::Rectangle<int> getTooltipBounds(const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    void drawTooltip(juce::Graphics&, const juce::String&, int w, int h) override;

    // Scroll bars
    bool areScrollbarButtonsVisible() override { return current.aero; }
    int getScrollbarButtonSize(juce::ScrollBar& b) override { return current.aero ? juce::jmin(b.getWidth(), b.getHeight()) : 0; }
    int getDefaultScrollbarWidth() override { return current.aero ? 15 : 11; }
    int getMinimumScrollbarThumbSize(juce::ScrollBar&) override { return 24; }
    void drawScrollbarButton(juce::Graphics&, juce::ScrollBar&, int w, int h, int direction, bool vertical, bool over, bool down) override;
    void drawScrollbar(juce::Graphics&, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int thumbStart, int thumbSize, bool over, bool down) override;

    // Sliders and progress
    void drawLinearSlider(juce::Graphics&, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    void drawRotarySlider(juce::Graphics&, int x, int y, int w, int h, float proportion, float, float, juce::Slider&) override;
    void drawProgressBar(juce::Graphics&, juce::ProgressBar&, int w, int h, double progress, const juce::String&) override;

    // Tabs
    void drawTabButton(juce::TabBarButton&, juce::Graphics&, bool over, bool down) override;
    int getTabButtonBestWidth(juce::TabBarButton&, int) override;
    void drawTabAreaBehindFrontButton(juce::TabbedButtonBar&, juce::Graphics&, int w, int h) override;

    // Windows
    void drawAlertBox(juce::Graphics&, juce::AlertWindow&, const juce::Rectangle<int>&, juce::TextLayout&) override;
    int getAlertWindowButtonHeight() override { return 25; }
    juce::Font getAlertWindowTitleFont() override { return Theme::font(16.0f); }
    juce::Font getAlertWindowMessageFont() override { return Theme::font(12.0f); }
    juce::Font getAlertWindowFont() override { return Theme::font(12.0f); }
    juce::Button* createDocumentWindowButton(int type) override;
    void positionDocumentWindowButtons(juce::DocumentWindow&, int x, int y, int w, int h, juce::Button* minimise, juce::Button* maximise, juce::Button* close, bool) override;
    void drawDocumentWindowTitleBar(juce::DocumentWindow&, juce::Graphics&, int w, int h, int, int, const juce::Image*, bool) override;
    void drawResizableWindowBorder(juce::Graphics&, int w, int h, const juce::BorderSize<int>&, juce::ResizableWindow&) override;
    void fillResizableWindowBackground(juce::Graphics&, int w, int h, const juce::BorderSize<int>&, juce::ResizableWindow&) override;
    void drawCornerResizer(juce::Graphics&, int w, int h, bool over, bool dragging) override;
    void drawStretchableLayoutResizerBar(juce::Graphics&, int w, int h, bool vertical, bool over, bool dragging) override;
    void drawLasso(juce::Graphics&, juce::Component&) override;
    void drawKeymapChangeButton(juce::Graphics&, int w, int h, juce::Button&, const juce::String& key) override;

private:
    Theme current;
};

/** Minimise, maximise and close, for the main window and panels. */
class CaptionButton : public juce::Button {
public:
    enum class Type { minimise, maximise, close };
    explicit CaptionButton(Type);
    void paintButton(juce::Graphics&, bool over, bool down) override;

private:
    Type type;
};

} // namespace sonarium
