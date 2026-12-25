#include "ui/components/TapTempo.h"

#include "ui/themes/Theme.h"

namespace sonarium {
namespace {

struct TapPad : juce::Component {
    explicit TapPad(std::function<void(double)> f) : found(std::move(f)) {
        button.setWantsKeyboardFocus(false);
        button.setTriggeredOnMouseDown(true);
        button.onClick = [this] { tap(); };
        label.setText("Tap here, or any key, in time with the music", juce::dontSendNotification);
        label.setFont(Theme::font(11.5f));
        label.setJustificationType(juce::Justification::centred);
        addAndMakeVisible(button);
        addAndMakeVisible(label);
        setWantsKeyboardFocus(true);
        setSize(230, 86);
    }
    void resized() override {
        auto r = getLocalBounds().reduced(4);
        label.setBounds(r.removeFromBottom(20));
        button.setBounds(r.reduced(20, 2));
    }
    bool keyPressed(const juce::KeyPress& key) override {
        if (key == juce::KeyPress::escapeKey)
            return false;
        tap();
        return true;
    }
    void parentHierarchyChanged() override {
        juce::MessageManager::callAsync([safe = SafePointer(this)] { if (safe && safe->isShowing()) safe->grabKeyboardFocus(); });
    }
    void tap() {
        if (const auto bpm = counter.tap(juce::Time::getMillisecondCounterHiRes() * 0.001)) {
            const double rounded = std::round(*bpm * 10.0) / 10.0;
            button.setButtonText(juce::String(rounded, 1) + " BPM");
            found(rounded);
        }
    }
    juce::TextButton button { "Tap" };
    juce::Label label;
    TapCounter counter;
    std::function<void(double)> found;
};

} // namespace

void showTapTempo(juce::Component& at, std::function<void(double)> found) {
    juce::CallOutBox::launchAsynchronously(std::make_unique<TapPad>(std::move(found)), at.getScreenBounds(), nullptr);
}

} // namespace sonarium
