#pragma once

#include "ui/layouts/MainComponent.h"

namespace sonarium {

class MainWindow : public juce::DocumentWindow {
public:
    MainWindow(Session& s, AeroLookAndFeel& look, bool onDesktop = true)
        : DocumentWindow("Sonarium", look.theme().skyUpper, allButtons, onDesktop), session(s) {
        setUsingNativeTitleBar(false);
        setTitleBarHeight(27);
        auto content = std::make_unique<MainComponent>(s, look);
        main = content.get();
        main->attachTo(*this);
        main->onTitleChanged = [this] {
            const auto title = main->windowTitle();
            if (title != getName())
                setName(title);
        };
        main->onQuit = [this] { closeButtonPressed(); };
        setResizable(true, false);
        setResizeLimits(1000, 600, 10000, 10000);
        centreWithSize(1360, 800);
        setContentOwned(content.release(), false);
        if (onDesktop && ! restoreWindowStateFromString(s.preferences().values().getValue("window")))
            setFullScreen(true);
        setName(main->windowTitle());
    }

    MainComponent& contents() { return *main; }

    void closeButtonPressed() override {
        main->confirmDiscard([this] {
            session.preferences().values().setValue("window", getWindowStateAsString());
            main->saveLayout();
            juce::JUCEApplication::quit();
        });
    }

private:
    Session& session;
    MainComponent* main = nullptr;
};

} // namespace sonarium
