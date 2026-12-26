#include "app/VocalJob.h"

namespace sonarium {

VocalJob::VocalJob(const Project& p, const std::vector<Id>& phrases, const VocalSettings& settings, const juce::File& target, VocalRenderer::Runner runner, const Hardware& hardware)
    : folder(target), mergeKey("vocals " + juce::Uuid().toString()), waiting(phrases.begin(), phrases.end()), renderer(p, phrases, settings, std::move(runner), hardware) {}

juce::Result VocalJob::update(const Project& project, const Run& run) {
    for (const auto& take : renderer.collect()) {
        waiting.erase(take.phrase);
        const auto* phrase = project.findPhrase(take.phrase);
        if (phrase == nullptr)
            continue; // deleted meanwhile
        juce::String name;
        for (const auto& v : project.vocals)
            if (findById(*v.phrases, take.phrase) != nullptr)
                name = v.name;
        const auto words = phrase->text().removeCharacters("-,.;:!?").substring(0, 40).trim();
        auto file = folder.getChildFile(juce::File::createLegalFileName(name + " - " + words + " " + take.made.substring(0, 6)) + ".wav");
        if (file.existsAsFile() && ! file.hasIdenticalContentTo(take.file))
            file = file.getNonexistentSibling(); // an earlier take may still be in the undo history
        if (const auto created = folder.createDirectory(); created.failed())
            return created;
        if (! file.existsAsFile() && ! take.file.copyFileTo(file))
            return juce::Result::fail("Could not write " + file.getFullPathName());
        const double ticksPerSecond = project.bpm / 60.0 * ticksPerBeat;
        const auto placed = run("vocal.setTake", makeArgs({ { "phrase", take.phrase }, { "path", file.getFullPathName() }, { "lead", juce::roundToInt(Delivery::lead * ticksPerSecond) },
                                                            { "length", std::max(1, (int) std::ceil(take.seconds * ticksPerSecond)) }, { "made", take.made } }), mergeKey);
        if (! placed.ok())
            return placed.status;
    }
    return juce::Result::ok();
}

std::vector<Id> phrasesToRender(const Project& p, Id vocal) {
    std::vector<Id> result;
    for (const auto& v : p.vocals)
        if (vocal == 0 || v.id == vocal)
            for (const auto& phrase : *v.phrases)
                if (Vocals::stateOf(p, v, phrase) != Vocals::State::current)
                    result.push_back(phrase.id);
    return result;
}

} // namespace sonarium
