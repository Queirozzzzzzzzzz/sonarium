#pragma once

#include "ui/Shell.h"
#include "ui/components/Controls.h"
#include "ui/components/DragItem.h"

namespace sonarium {

/** Sounds, instruments, effects and projects. Click to hear, double click to use, or drag anywhere. */
class Browser : public Panel {
public:
    explicit Browser(Shell&);
    ~Browser() override;

    void paint(juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;
    void samplesChanged() override { wave.repaint(); }
    void frame() override;

    /** Rebuilds the tree, for example after folders or plugins changed. */
    void refresh();
    void addFolder();
    void activate(const DragItem&);
    void showMenu(const DragItem&, const juce::File& rootFolder);
    void select(const DragItem&);
    void search(const juce::String&);

    struct Node; // one row

private:
    /** The selected sound; click to hear it again. */
    struct Wave : juce::Component, juce::SettableTooltipClient {
        explicit Wave(Browser& b) : browser(b) { setTooltip("Click to hear the sound again"); }
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override;
        Browser& browser;
        juce::String path;
    };
    class Search;

    void showResults(int serial, const juce::Array<juce::File>&);

    juce::TextEditor filter;
    ToolButton addFolderButton { "Add folder", Icon::folder, "Add a folder with your own sounds" };
    ToolButton refreshButton { "Refresh", Icon::refresh, "Look for new files" };
    juce::ToggleButton previewToggle { "Play on click" };
    std::unique_ptr<Node> root;
    bool anyHovered = false;
    juce::TreeView tree;
    Wave wave { *this };
    juce::ThreadPool worker { juce::ThreadPoolOptions {}.withThreadName("Browser search").withNumberOfThreads(1) };
    std::shared_ptr<std::atomic<int>> searchSerial = std::make_shared<std::atomic<int>>(0);
    std::unique_ptr<juce::FileChooser> chooser;
};

/** Draws the outline of a sample, or part of it. `from` and `to` are proportions. */
void drawWaveform(juce::Graphics&, juce::Rectangle<float>, const SampleData&, double from, double to, juce::Colour);

} // namespace sonarium
