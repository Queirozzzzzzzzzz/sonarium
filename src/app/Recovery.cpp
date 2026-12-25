#include "app/Recovery.h"

#include "commands/Schema.h"
#include "project/ProjectSerializer.h"

namespace sonarium {

static juce::String lockName(const juce::File& file) { return "Sonarium-" + file.getFileNameWithoutExtension(); }

Recovery::Recovery(const juce::File& f) : folder(f), own(folder.getChildFile(juce::Uuid().toString() + ".recovery")) {
    lock = std::make_unique<juce::InterProcessLock>(lockName(own));
    lock->enter(0);
}

std::vector<juce::File> Recovery::abandonedFiles() const {
    std::vector<juce::File> result;
    for (const auto& file : folder.findChildFiles(juce::File::findFiles, false, "*.recovery")) {
        if (file == own)
            continue;
        juce::InterProcessLock other(lockName(file));
        if (other.enter(0)) { // nobody is using it
            other.exit();
            result.push_back(file);
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
    return result;
}

std::optional<Recovery::Found> Recovery::find() const {
    for (const auto& file : abandonedFiles()) {
        const auto document = juce::JSON::parse(file.loadFileAsString());
        Found found;
        if (ProjectSerializer::fromVar(document["project"], found.project).failed())
            continue;
        if (const auto path = document["file"].toString(); juce::File::isAbsolutePath(path))
            found.originalFile = juce::File(path);
        found.savedAt = file.getLastModificationTime();
        found.recoveryFile = file;
        return found;
    }
    return {};
}

void Recovery::discardAbandoned() {
    for (const auto& file : abandonedFiles())
        file.deleteFile();
}

void Recovery::store(const Project& project, const juce::File& originalFile) {
    folder.createDirectory();
    const auto document = makeArgs({ { "file", originalFile.getFullPathName() }, { "project", ProjectSerializer::toVar(project) } });
    own.replaceWithText(juce::JSON::toString(document, true));
}

void Recovery::clear() { own.deleteFile(); }

} // namespace sonarium
