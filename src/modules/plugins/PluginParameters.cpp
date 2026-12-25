#include "modules/plugins/PluginParameters.h"

namespace sonarium {

juce::PopupMenu pluginParameterMenu(Shell& shell, Id device) {
    juce::PopupMenu menu;
    const auto plugin = shell.session().plugins().find(device);
    if (plugin == nullptr)
        return menu;
    const auto list = plugin->automatableParameters();
    const auto add = [&](juce::PopupMenu& to, const HostedPlugin::Parameter& p, const juce::String& prefix) {
        to.addItem(prefix + p.name, [&shell, device, id = p.id] { shell.automate(device, id); });
    };
    if (const int last = plugin->lastMoved(); last >= 0)
        for (const auto& p : list)
            if (p.index == last) {
                add(menu, p, "Last moved: ");
                menu.addSeparator();
            }
    constexpr size_t perMenu = 30;
    if (list.size() <= perMenu) {
        for (const auto& p : list)
            add(menu, p, {});
        return menu;
    }
    for (size_t first = 0; first < list.size(); first += perMenu) {
        juce::PopupMenu part;
        const auto end = std::min(first + perMenu, list.size());
        for (size_t i = first; i < end; ++i)
            add(part, list[i], {});
        menu.addSubMenu(list[first].name + " ... " + list[end - 1].name, part);
    }
    return menu;
}

} // namespace sonarium
