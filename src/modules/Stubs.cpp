#include "modules/Panels.h"
namespace sonarium {
struct Stub : Panel { Stub(Shell& s, const char* n) : Panel(s) { setName(n); setSize(400,300);} void paint(juce::Graphics& g) override { g.fillAll(theme().surface); } };
std::unique_ptr<Panel> createChannelRack(Shell& s) { return std::make_unique<Stub>(s, "Channel rack"); }
std::unique_ptr<Panel> createPianoRoll(Shell& s) { return std::make_unique<Stub>(s, "Piano roll"); }
std::unique_ptr<Panel> createPlaylist(Shell& s) { return std::make_unique<Stub>(s, "Playlist"); }
std::unique_ptr<Panel> createMixer(Shell& s) { return std::make_unique<Stub>(s, "Mixer"); }
std::unique_ptr<Panel> createDeviceEditor(Shell& s, Id) { return std::make_unique<Stub>(s, "Device"); }
std::unique_ptr<Panel> createSettings(Shell& s, SettingsPage) { return std::make_unique<Stub>(s, "Settings"); }
std::unique_ptr<Panel> createExport(Shell& s) { return std::make_unique<Stub>(s, "Export"); }
std::unique_ptr<Panel> createAbout(Shell& s) { return std::make_unique<Stub>(s, "About"); }
}
