#include "app/Preferences.h"

#include "project/FactoryContent.h"

namespace sonarium {

static juce::PropertiesFile::Options fileOptions() {
    juce::PropertiesFile::Options options;
    options.millisecondsBeforeSaving = 800;
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    return options;
}

Preferences::Preferences() : file(appDataFolder().getChildFile("settings.xml"), fileOptions()) {}

void Preferences::addRecentFile(const juce::File& project) {
    auto list = recentFiles();
    list.removeString(project.getFullPathName(), true);
    list.insert(0, project.getFullPathName());
    list.removeRange(12, list.size());
    writeList("recentFiles", list);
}

} // namespace sonarium
