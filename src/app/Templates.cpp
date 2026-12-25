#include "app/Templates.h"

#include "ai/CommandScript.h"
#include "project/FactoryContent.h"
#include "project/ProjectFile.h"

namespace sonarium::Templates {

static juce::File folder() { return appDataFolder().getChildFile("Templates"); }

std::vector<Template> list() {
    std::vector<Template> result { { "Lo-fi beat, 78 BPM", "template-lofi.json", {} }, { "House, 124 BPM", "template-house.json", {} },
                                   { "Ambient, 70 BPM", "template-ambient.json", {} }, { "Drum and bass, 174 BPM", "template-drum-and-bass.json", {} } };
    auto files = folder().findChildFiles(juce::File::findFiles, false, "*" + ProjectFile::extension);
    files.sort();
    for (const auto& f : files)
        result.push_back({ f.getFileNameWithoutExtension(), {}, f });
    return result;
}

juce::Result runScript(const juce::String& asset, Project& result) {
    ProjectStore store;
    store.reset(createEmptyProject());
    if (const auto outcome = CommandScript::run(store, juce::JSON::parse(FactoryContent::textAsset(asset)), "Template"); outcome.status.failed())
        return outcome.status;
    result = store.project();
    return juce::Result::ok();
}

juce::Result load(const Template& chosen, Project& result, const juce::StringArray& sampleFolders) {
    if (chosen.asset.isNotEmpty())
        return runScript(chosen.asset, result);
    const auto loaded = ProjectFile::load(chosen.file, result, sampleFolders);
    result.title.clear(); // that of the song it was saved from
    return loaded;
}

juce::Result save(const Project& project, const juce::String& name) {
    const auto fileName = juce::File::createLegalFileName(name.trim());
    return fileName.isEmpty() ? juce::Result::fail("The template needs a name") : ProjectFile::save(project, folder().getChildFile(fileName + ProjectFile::extension));
}

} // namespace sonarium::Templates
