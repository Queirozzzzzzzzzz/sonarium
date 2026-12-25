#pragma once

#include "audio/plugins/PluginHost.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace sonarium {

/** A plugin's own editor, in a window of its own because VST3 editors are native windows. */
class PluginWindow : public juce::DocumentWindow {
public:
    PluginWindow(const juce::String& title, std::shared_ptr<HostedPlugin>, juce::Colour background, juce::Component& centreOn);
    ~PluginWindow() override { clearContentComponent(); }

    bool shows(const std::shared_ptr<HostedPlugin>& p) const { return plugin == p; }
    std::function<void()> onClose;
    void closeButtonPressed() override { if (onClose) onClose(); }

private:
    std::shared_ptr<HostedPlugin> plugin; // must outlive the editor
};

} // namespace sonarium
