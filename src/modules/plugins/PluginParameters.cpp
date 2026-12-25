#include "modules/plugins/PluginParameters.h"

namespace sonarium {

static juce::PopupMenu parameterMenu(Shell& shell, Id device, std::function<void(const juce::String&)> choose) {
    juce::PopupMenu menu;
    const auto plugin = shell.session().plugins().find(device);
    if (plugin == nullptr)
        return menu;
    const auto list = plugin->automatableParameters();
    const auto add = [&](juce::PopupMenu& to, const HostedPlugin::Parameter& p, const juce::String& prefix) {
        to.addItem(prefix + p.name, [choose, id = p.id] { choose(id); });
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

void addPluginParameterItems(juce::PopupMenu& menu, Shell& shell, const Device& device) {
    if (! device.isPlugin())
        return;
    auto& s = shell.session();
    const auto id = device.id;
    const auto automate = parameterMenu(shell, id, [&shell, id](const juce::String& p) { shell.automate(id, p); });
    if (automate.getNumItems() == 0)
        return;
    menu.addSubMenu("Automate", automate);
    auto links = parameterMenu(shell, id, [&s, id](const juce::String& p) { s.learnController(id, p); });
    links.addSeparator();
    for (const auto& link : s.project().controllers)
        if (link.target == id)
            links.addItem("Unlink controller " + juce::String(link.controller), [&s, id, param = link.param] { s.run("controller.unlink", makeArgs({ { "target", id }, { "param", param } })); });
    menu.addSubMenu("Link to a MIDI controller", links);
}

} // namespace sonarium
