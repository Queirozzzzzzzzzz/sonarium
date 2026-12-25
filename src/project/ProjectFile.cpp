#include "project/ProjectFile.h"

#include "project/FactoryContent.h"
#include "project/ProjectSerializer.h"

namespace sonarium::ProjectFile {

juce::Result save(const Project& project, const juce::File& file) {
    auto stored = project;
    const auto folder = file.getParentDirectory();
    for (auto& sample : stored.samples)
        if (juce::File::isAbsolutePath(sample.path) && juce::File(sample.path).isAChildOf(folder))
            sample.path = juce::File(sample.path).getRelativePathFrom(folder).replaceCharacter('\\', '/');

    if (const auto created = folder.createDirectory(); created.failed())
        return created;
    juce::TemporaryFile temporary(file, juce::TemporaryFile::useHiddenFile);
    if (! temporary.getFile().replaceWithText(ProjectSerializer::toJson(stored), false, false, "\n"))
        return juce::Result::fail("Could not write to " + folder.getFullPathName());
    if (! temporary.overwriteTargetFileWithTemporary())
        return juce::Result::fail("Could not replace " + file.getFullPathName());
    return juce::Result::ok();
}

static juce::File findSample(const juce::String& name, const juce::File& projectFolder, const juce::StringArray& folders) {
    if (const auto beside = projectFolder.getChildFile(name); beside.existsAsFile())
        return beside;
    for (const auto& folder : folders)
        if (juce::File::isAbsolutePath(folder))
            for (const auto& entry : juce::RangedDirectoryIterator(juce::File(folder), true, name.containsAnyOf(",;") ? "*" : name, juce::File::findFiles)) // both separate patterns
                if (entry.getFile().getFileName().equalsIgnoreCase(name))
                    return entry.getFile();
    return {};
}

juce::Result load(const juce::File& file, Project& result, const juce::StringArray& searchFolders) {
    if (! file.existsAsFile())
        return juce::Result::fail("The file does not exist: " + file.getFullPathName());
    if (const auto parsed = ProjectSerializer::fromJson(file.loadFileAsString(), result); parsed.failed())
        return parsed;

    const auto folder = file.getParentDirectory();
    for (auto& sample : result.samples) {
        if (sample.path.startsWith(FactoryContent::prefix) || sample.path.isEmpty())
            continue;
        if (! juce::File::isAbsolutePath(sample.path))
            sample.path = folder.getChildFile(sample.path).getFullPathName();
        if (const juce::File current(sample.path); ! current.existsAsFile())
            if (const auto found = findSample(current.getFileName(), folder, searchFolders); found != juce::File())
                sample.path = found.getFullPathName();
    }
    return juce::Result::ok();
}

juce::Result saveWithSamples(Project& project, const juce::File& file) {
    const auto folder = file.getSiblingFile(file.getFileNameWithoutExtension() + " samples");
    for (auto& sample : project.samples) {
        const auto source = FactoryContent::resolve(sample.path);
        if (sample.path.startsWith(FactoryContent::prefix) || ! source.existsAsFile() || source.isAChildOf(folder))
            continue;
        if (const auto created = folder.createDirectory(); created.failed())
            return created;
        auto target = folder.getChildFile(source.getFileName());
        if (target.existsAsFile() && ! target.hasIdenticalContentTo(source))
            target = target.getNonexistentSibling();
        if (! target.existsAsFile() && ! source.copyFileTo(target))
            return juce::Result::fail("Could not copy " + source.getFullPathName());
        sample.path = target.getFullPathName();
    }
    return save(project, file);
}

std::vector<Id> missingSamples(const Project& project) {
    std::vector<Id> missing;
    for (const auto& sample : project.samples)
        if (! FactoryContent::resolve(sample.path).existsAsFile())
            missing.push_back(sample.id);
    return missing;
}

} // namespace sonarium::ProjectFile
