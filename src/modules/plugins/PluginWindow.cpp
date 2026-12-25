#include "modules/plugins/PluginWindow.h"

namespace sonarium {

PluginWindow::PluginWindow(const juce::String& title, std::shared_ptr<HostedPlugin> p, juce::Colour background, juce::Component& centreOn)
    : DocumentWindow(title, background, closeButton, true), plugin(std::move(p)) {
    setUsingNativeTitleBar(false);
    setTitleBarHeight(27);
    auto& processor = plugin->processor();
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    if (processor.hasEditor())
        editor.reset(processor.createEditorAndMakeActive());
    if (editor == nullptr)
        editor = std::make_unique<juce::GenericAudioProcessorEditor>(processor);
    setResizable(editor->isResizable(), false);
    setContentOwned(editor.release(), true);
    centreAroundComponent(&centreOn, getWidth(), getHeight());
    setAlwaysOnTop(true); // above the main window, which would cover it at the first click
    setVisible(true);
}

} // namespace sonarium
