#pragma once

#include "vocals/VocalRenderer.h"

#include <juce_data_structures/juce_data_structures.h>

namespace sonarium {

/** Settings that belong to the user rather than to a project; %APPDATA%/Sonarium/settings.xml. */
class Preferences {
public:
    Preferences();

    bool aero() const { return file.getBoolValue("aero", true); }
    void setAero(bool on) { file.setValue("aero", on); }
    bool dark() const { return file.getBoolValue("dark", false); }
    void setDark(bool on) { file.setValue("dark", on); }
    /** The black look replaces the other two while it is on. */
    bool black() const { return file.getBoolValue("black", false); }
    void setBlack(bool on) { file.setValue("black", on); }
    int accentHue() const { return file.getIntValue("accentHue", 200); }
    void setAccentHue(int hue) { file.setValue("accentHue", hue); }

    juce::StringArray sampleFolders() const { return readList("sampleFolders"); }
    void setSampleFolders(const juce::StringArray& folders) { writeList("sampleFolders", folders); }

    juce::StringArray recentFiles() const { return readList("recentFiles"); }
    void addRecentFile(const juce::File&);

    int autosaveMinutes() const { return file.getIntValue("autosaveMinutes", 2); }
    void setAutosaveMinutes(int minutes) { file.setValue("autosaveMinutes", minutes); }

    /** How vocals are calculated on this computer. */
    VocalSettings vocalSettings() const {
        return { file.getValue("vocalBackend", "auto"), (VocalSettings::Quality) std::max(0, VocalSettings::qualityNames().indexOf(file.getValue("vocalQuality"))) };
    }
    void setVocalSettings(const VocalSettings& s) {
        file.setValue("vocalBackend", s.backend);
        file.setValue("vocalQuality", VocalSettings::qualityNames()[(int) s.quality]);
    }

    /** For values that only one component cares about, such as layouts. */
    juce::PropertiesFile& values() { return file; }

private:
    juce::StringArray readList(const char* key) const { return juce::StringArray::fromLines(file.getValue(key)); }
    void writeList(const char* key, juce::StringArray list) {
        list.removeEmptyStrings();
        file.setValue(key, list.joinIntoString("\n"));
    }
    juce::PropertiesFile file;
};

} // namespace sonarium
