#pragma once

#include "ui/Shell.h"

/** The panels, each defined in its own folder. */
namespace sonarium {

std::unique_ptr<Panel> createChannelRack(Shell&);
std::unique_ptr<Panel> createPianoRoll(Shell&);
std::unique_ptr<Panel> createPlaylist(Shell&);
std::unique_ptr<Panel> createMixer(Shell&);
std::unique_ptr<Panel> createVocals(Shell&);
/** The editor of an instrument or effect. */
std::unique_ptr<Panel> createDeviceEditor(Shell&, Id device);

enum class SettingsPage { appearance, audio, folders, shortcuts, plugins, vocals };
std::unique_ptr<Panel> createSettings(Shell&, SettingsPage);
std::unique_ptr<Panel> createExport(Shell&);
std::unique_ptr<Panel> createAbout(Shell&);
std::unique_ptr<Panel> createGuide(Shell&);

} // namespace sonarium
