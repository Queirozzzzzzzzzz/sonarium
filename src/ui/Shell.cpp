#include "ui/Shell.h"

namespace sonarium {

void Shell::addControlItems(juce::PopupMenu& menu, Id target, const juce::String& param) {
    auto& s = session();
    menu.addSeparator();
    menu.addItem("Create automation clip", [this, target, param] { automate(target, param); });
    menu.addItem("Link to a MIDI controller", [&s, target, param] { s.learnController(target, param); });
    if (const auto* link = s.project().findController(target, param))
        menu.addItem("Unlink from MIDI controller " + juce::String(link->controller), [&s, target, param] {
            s.run("controller.unlink", makeArgs({ { "target", target }, { "param", param } }));
        });
}

} // namespace sonarium
