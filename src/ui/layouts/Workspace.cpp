#include "ui/layouts/Workspace.h"

namespace sonarium {

using juce::Rectangle;
using Snap = PanelWindow::Snap;

PanelWindow::PanelWindow(Shell& s, std::unique_ptr<Panel> p, Icon i, bool resizable) : shell(s), content(std::move(p)), icon(i) {
    setBroughtToFrontOnMouseClick(true);
    addAndMakeVisible(*content);
    addAndMakeVisible(closeButton);
    closeButton.setTooltip("Close");
    closeButton.onClick = [this] { if (onClose) onClose(); };
    if (resizable) {
        limits.setMinimumSize(260, 120);
        limits.setMinimumOnscreenAmounts(titleHeight, 60, titleHeight, 60);
        resizer = std::make_unique<juce::ResizableBorderComponent>(this, &limits);
        resizer->setBorderThickness(juce::BorderSize<int>(border));
        addAndMakeVisible(*resizer);
        maximiseButton = std::make_unique<CaptionButton>(CaptionButton::Type::maximise);
        maximiseButton->onClick = [this] { setSnap(snapped == Snap::maximised ? Snap::none : Snap::maximised); };
        addAndMakeVisible(*maximiseButton);
    }
    setTitle(content->panelTitle());
}

Rectangle<int> PanelWindow::outerSize(int w, int h) { return { w + border * 2, h + titleHeight + border }; }

void PanelWindow::setTitle(const juce::String& title) {
    if (getName() != title) {
        setName(title);
        repaint(0, 0, getWidth(), titleHeight);
    }
}

void PanelWindow::setSnap(Snap target) {
    auto* workspace = findParentComponentOfClass<Workspace>();
    if (workspace == nullptr || ! isResizable())
        return;
    if (snapped == Snap::none && target != Snap::none)
        floating = getBounds();
    snapped = target;
    if (maximiseButton)
        maximiseButton->setToggleState(snapped == Snap::maximised, juce::dontSendNotification);
    setBounds(snapped == Snap::none ? floating : workspace->areaFor(snapped));
    if (onLayoutChanged)
        onLayoutChanged();
}

void PanelWindow::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    auto* workspace = findParentComponentOfClass<Workspace>();
    const bool active = workspace == nullptr || workspace->front() == this;
    const auto r = getLocalBounds().toFloat();
    juce::Path frame;
    const float radius = snapped == Snap::none ? t.radiusLarge - 1.0f : 0.0f;
    frame.addRoundedRectangle(r.getX() + 0.5f, r.getY() + 0.5f, r.getWidth() - 1.0f, r.getHeight() - 1.0f, radius, radius, true, true, ! t.aero, ! t.aero);
    {
        juce::Graphics::ScopedSaveState state(g);
        g.reduceClipRegion(frame);
        shell.backdrop().paintGlass(g, getLocalBounds(), shell.component().getLocalPoint(this, juce::Point<int>()));
        g.setColour(t.glass.withMultipliedAlpha(active ? 1.0f : 0.55f));
        g.fillAll();
        const auto title = r.withHeight((float) titleHeight);
        if (t.aero) {
            juce::Path streaks;
            for (float x = 30.0f; x < r.getWidth(); x += 210.0f)
                streaks.addQuadrilateral(x + 40.0f, 0.0f, x + 95.0f, 0.0f, x + 70.0f, (float) titleHeight, x + 15.0f, (float) titleHeight);
            g.setColour(juce::Colours::white.withAlpha(t.dark ? 0.05f : 0.15f));
            g.fillPath(streaks);
        }
        if (! t.black) {
            g.setGradientFill(juce::ColourGradient::vertical(juce::Colours::white.withAlpha(t.dark ? 0.14f : 0.55f), 0.0f, juce::Colours::white.withAlpha(0.03f), title.getHeight() * 0.6f));
            g.fillRect(title.withHeight(title.getHeight() * 0.55f));
        }
    }
    g.setColour(t.glassEdge);
    g.strokePath(frame, juce::PathStrokeType(1.0f), juce::AffineTransform::scale((r.getWidth() - 2.0f) / r.getWidth(), (r.getHeight() - 2.0f) / r.getHeight()).translated(1.0f, 1.0f));
    g.setColour(t.frameLine.withMultipliedAlpha(active ? 1.0f : 0.6f));
    g.strokePath(frame, juce::PathStrokeType(1.0f));
    icons::draw(g, icon, Rectangle<float>(6.0f, 4.0f, 16.0f, 16.0f), t, active ? 1.0f : 0.7f);
    paint::glowingText(g, getName(), { 27, 1, getWidth() - 100, titleHeight - 1 }, t, juce::Justification::centredLeft);
}

void PanelWindow::paintOverChildren(juce::Graphics& g) {
    g.setColour(Theme::of(*this).frameLine);
    g.drawRect(content->getBounds().expanded(1));
}

void PanelWindow::resized() {
    content->setBounds(getLocalBounds().withTrimmedTop(titleHeight).withTrimmedLeft(border).withTrimmedRight(border).withTrimmedBottom(border));
    const bool aero = Theme::of(*this).aero;
    closeButton.setBounds(getWidth() - 40, aero ? 1 : 2, 34, aero ? 16 : 19);
    if (maximiseButton)
        maximiseButton->setBounds(getWidth() - 66, aero ? 1 : 2, 26, aero ? 16 : 19);
    if (resizer) {
        resizer->setBounds(getLocalBounds());
        resizer->setVisible(snapped != Snap::maximised);
        resizer->toBack();
    }
    repaint();
}

void PanelWindow::broughtToFront() {
    if (auto* workspace = findParentComponentOfClass<Workspace>())
        workspace->bringForward(*this);
}

Rectangle<int> PanelWindow::magnetic(Rectangle<int> r) const {
    auto* workspace = getParentComponent();
    std::vector<int> xs { 0, workspace->getWidth() }, ys { 0, workspace->getHeight() };
    for (auto* other : workspace->getChildren())
        if (other != this && other->isVisible()) {
            xs.insert(xs.end(), { other->getX(), other->getRight() });
            ys.insert(ys.end(), { other->getY(), other->getBottom() });
        }
    const auto nearest = [](const std::vector<int>& lines, int low, int high) {
        int best = 9;
        for (int line : lines)
            for (int edge : { low, high })
                if (std::abs(line - edge) < std::abs(best))
                    best = line - edge;
        return best == 9 ? 0 : best;
    };
    return r.translated(nearest(xs, r.getX(), r.getRight()), nearest(ys, r.getY(), r.getBottom()));
}

void PanelWindow::mouseDown(const juce::MouseEvent& e) {
    toFront(true);
    dragging = e.y < titleHeight && e.mods.isLeftButtonDown();
    dragOffset = e.getPosition();
}

void PanelWindow::mouseDrag(const juce::MouseEvent& e) {
    auto* workspace = findParentComponentOfClass<Workspace>();
    if (! dragging || workspace == nullptr || ! e.mouseWasDraggedSinceMouseDown())
        return;
    const auto pointer = e.getEventRelativeTo(workspace).getPosition();
    if (snapped != Snap::none) { // pull it off the edge, keeping the pointer over the title bar
        dragOffset.x = dragOffset.x * floating.getWidth() / juce::jmax(1, getWidth());
        snapped = Snap::none;
        if (maximiseButton)
            maximiseButton->setToggleState(false, juce::dontSendNotification);
        setSize(floating.getWidth(), floating.getHeight());
    }
    auto target = getBounds().withPosition(pointer - dragOffset);
    target = magnetic(target);
    target.setY(juce::jlimit(0, juce::jmax(0, workspace->getHeight() - titleHeight), target.getY()));
    target.setX(juce::jlimit(60 - target.getWidth(), workspace->getWidth() - 60, target.getX()));
    setBounds(target);
    preview = ! isResizable() ? Snap::none : pointer.y <= 0 ? Snap::maximised : pointer.x <= 2 ? Snap::left : pointer.x >= workspace->getWidth() - 3 ? Snap::right : Snap::none;
    workspace->showSnapPreview(preview);
}

void PanelWindow::mouseUp(const juce::MouseEvent&) {
    if (! dragging)
        return;
    dragging = false;
    if (auto* workspace = findParentComponentOfClass<Workspace>())
        workspace->showSnapPreview(Snap::none);
    if (preview != Snap::none)
        setSnap(std::exchange(preview, Snap::none));
    else if (onLayoutChanged)
        onLayoutChanged();
}

void PanelWindow::mouseDoubleClick(const juce::MouseEvent& e) {
    if (e.y < titleHeight && isResizable())
        setSnap(snapped == Snap::maximised ? Snap::none : Snap::maximised);
}

// ---- Workspace ----

PanelWindow& Workspace::add(std::unique_ptr<Panel> panel, Icon icon, bool resizable) {
    items.push_back(std::make_unique<PanelWindow>(shell, std::move(panel), icon, resizable));
    addChildComponent(*items.back());
    return *items.back();
}

void Workspace::remove(PanelWindow& window) {
    std::erase_if(items, [&](const auto& w) { return w.get() == &window; });
}

void Workspace::bringForward(PanelWindow& window) {
    if (active == &window)
        return;
    if (active != nullptr)
        active->repaint();
    active = &window;
    window.repaint();
    window.toFront(false);
}

Rectangle<int> Workspace::areaFor(Snap snap) const {
    const auto r = getLocalBounds();
    switch (snap) {
        case Snap::left: return r.withWidth(r.getWidth() / 2);
        case Snap::right: return r.withTrimmedLeft(r.getWidth() / 2);
        default: return r;
    }
}

void Workspace::showSnapPreview(Snap snap) {
    if (snapPreview != snap) {
        snapPreview = snap;
        repaint();
    }
}

void Workspace::paint(juce::Graphics& g) {
    const auto& t = Theme::of(*this);
    for (const auto& window : items) // soft shadows, as cheap nested outlines
        if (window->isVisible() && window->snap() == Snap::none)
            for (int i = 1; i <= 6; ++i) {
                g.setColour(t.shadow.withMultipliedAlpha(0.16f * (1.0f - (float) i / 7.0f)));
                g.drawRoundedRectangle(window->getBounds().toFloat().translated(0.0f, 2.0f).expanded((float) i - 0.5f), t.radiusLarge + (float) i, 1.5f);
            }
}

void Workspace::paintOverChildren(juce::Graphics& g) {
    if (snapPreview == Snap::none)
        return;
    const auto& t = Theme::of(*this);
    const auto r = areaFor(snapPreview).toFloat().reduced(6.0f);
    g.setColour(t.accentBright.withAlpha(0.25f));
    g.fillRoundedRectangle(r, t.radiusLarge);
    g.setColour(juce::Colours::white.withAlpha(0.7f));
    g.drawRoundedRectangle(r, t.radiusLarge, 2.0f);
}

void Workspace::resized() {
    const auto area = getLocalBounds();
    if (! lastArea.isEmpty() && ! area.isEmpty())
        for (const auto& window : items) {
            if (window->snap() != Snap::none) {
                window->setBounds(areaFor(window->snap()));
                continue;
            }
            auto b = window->getBounds();
            if (window->isResizable()) { // keep the arrangement in proportion
                const float sx = (float) area.getWidth() / (float) lastArea.getWidth(), sy = (float) area.getHeight() / (float) lastArea.getHeight();
                b = juce::Rectangle<int>::leftTopRightBottom(juce::roundToInt((float) b.getX() * sx), juce::roundToInt((float) b.getY() * sy),
                                                              juce::roundToInt((float) b.getRight() * sx), juce::roundToInt((float) b.getBottom() * sy));
            }
            window->setBounds(b.withPosition(juce::jlimit(60 - b.getWidth(), juce::jmax(0, area.getWidth() - 60), b.getX()),
                                             juce::jlimit(0, juce::jmax(0, area.getHeight() - PanelWindow::titleHeight), b.getY())));
        }
    lastArea = area;
}

} // namespace sonarium
