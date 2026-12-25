#include "modules/plugins/PluginWindow.h"

#include <windows.h>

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
    setVisible(true);
    // Windows keeps an owned window above its owner, but not above other programs.
    if (auto* owner = centreOn.getPeer(); owner != nullptr && getPeer() != nullptr)
        SetWindowLongPtrW((HWND) getPeer()->getNativeHandle(), GWLP_HWNDPARENT, (LONG_PTR) owner->getNativeHandle());
}

} // namespace sonarium
