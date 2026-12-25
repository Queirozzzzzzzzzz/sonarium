#include "project/FactoryContent.h"

#include <SonariumAssets.h>

namespace sonarium {

juce::File appDataFolder() {
    const auto custom = juce::SystemStats::getEnvironmentVariable("SONARIUM_DATA", {});
    if (juce::File::isAbsolutePath(custom))
        return juce::File(custom);
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("Sonarium");
}

namespace FactoryContent {

static juce::MemoryBlock findAsset(const juce::String& fileName) {
    for (int i = 0; i < assets::namedResourceListSize; ++i) {
        if (fileName == assets::originalFilenames[i]) {
            int size = 0;
            const auto* data = assets::getNamedResource(assets::namedResourceList[i], size);
            return { data, (size_t) size };
        }
    }
    return {};
}

juce::File folder() { return appDataFolder().getChildFile("Factory"); }

juce::String textAsset(const juce::String& fileName) { return findAsset(fileName).toString(); }

void unpack() {
    const auto manifest = juce::JSON::parse(textAsset("manifest.json"));
    if (const auto* names = manifest.getArray())
        for (const auto& name : *names) {
            const auto file = folder().getChildFile(name.toString());
            const auto data = findAsset(file.getFileName());
            if (data.getSize() > 0 && file.getSize() != (juce::int64) data.getSize()) {
                file.getParentDirectory().createDirectory();
                file.replaceWithData(data.getData(), data.getSize());
            }
        }
}

juce::File resolve(const juce::String& path) {
    if (path.startsWith(prefix))
        return folder().getChildFile(path.substring(prefix.length()));
    return juce::File::isAbsolutePath(path) ? juce::File(path) : juce::File();
}

juce::String pathFor(const juce::File& file) {
    if (file.isAChildOf(folder()))
        return prefix + file.getRelativePathFrom(folder()).replaceCharacter('\\', '/');
    return file.getFullPathName();
}

} // namespace FactoryContent
} // namespace sonarium
