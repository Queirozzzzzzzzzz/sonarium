#pragma once

#include "ui/Shell.h"
#include "ui/themes/AeroLookAndFeel.h"

namespace sonarium {

/** A window inside the workspace: glass frame, title bar, and a panel as its content. */
class PanelWindow : public juce::Component {
public:
    enum class Snap { none, left, right, maximised };

    PanelWindow(Shell&, std::unique_ptr<Panel> content, Icon, bool resizable);

    Panel& panel() const { return *content; }
    void setTitle(const juce::String&);
    void setSnap(Snap);
    Snap snap() const { return snapped; }
    bool isResizable() const { return resizer != nullptr; }
    /** Where it goes when it is not snapped. */
    juce::Rectangle<int> restoredBounds() const { return snapped == Snap::none ? getBounds() : floating; }
    void setFloatingBounds(juce::Rectangle<int> b) { floating = b; }
    /** The size of the whole window for a given content size. */
    static juce::Rectangle<int> outerSize(int contentWidth, int contentHeight);

    std::function<void()> onClose, onLayoutChanged;

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    void moved() override { repaint(); }
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void broughtToFront() override;

    static constexpr int titleHeight = 23, border = 4;

private:
    juce::Rectangle<int> magnetic(juce::Rectangle<int>) const;

    Shell& shell;
    std::unique_ptr<Panel> content;
    Icon icon;
    CaptionButton closeButton { CaptionButton::Type::close };
    std::unique_ptr<CaptionButton> maximiseButton;
    juce::ComponentBoundsConstrainer limits;
    std::unique_ptr<juce::ResizableBorderComponent> resizer;
    Snap snapped = Snap::none, preview = Snap::none;
    juce::Rectangle<int> floating;
    juce::Point<int> dragOffset;
    bool dragging = false;
    friend class Workspace;
};

/** The area that holds the panel windows. Dragging a window to an edge docks it there, as Windows does. */
class Workspace : public juce::Component {
public:
    explicit Workspace(Shell& s) : shell(s) {}

    PanelWindow& add(std::unique_ptr<Panel>, Icon, bool resizable);
    void remove(PanelWindow&);
    void bringForward(PanelWindow&);
    const std::vector<std::unique_ptr<PanelWindow>>& windows() const { return items; }
    PanelWindow* front() const { return active.getComponent(); }
    juce::Rectangle<int> areaFor(PanelWindow::Snap) const;
    void showSnapPreview(PanelWindow::Snap);

    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;

private:
    Shell& shell;
    std::vector<std::unique_ptr<PanelWindow>> items;
    SafePointer<PanelWindow> active;
    PanelWindow::Snap snapPreview = PanelWindow::Snap::none;
    juce::Rectangle<int> lastArea;
};

} // namespace sonarium
