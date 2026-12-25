#include "audio/SampleLibrary.h"

#include "project/FactoryContent.h"

namespace sonarium {

// Files are decoded into memory; this bounds a single one to about 700 MB of audio.
constexpr juce::int64 maxSamples = 90'000'000;

SampleLibrary::SampleLibrary() { formats.registerBasicFormats(); }
SampleLibrary::~SampleLibrary() { pool.removeAllJobs(true, 10000); }

SamplePtr SampleLibrary::decode(const juce::String& path) {
    const auto file = FactoryContent::resolve(path);
    const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(file));
    if (reader == nullptr || reader->numChannels == 0 || reader->lengthInSamples <= 0 || reader->sampleRate <= 0)
        return {};
    auto data = std::make_shared<SampleData>();
    const int length = (int) std::min(reader->lengthInSamples, maxSamples);
    const int channels = std::min(2, (int) reader->numChannels);
    data->audio.setSize(channels, length);
    if (! reader->read(&data->audio, 0, length, 0, true, true))
        return {};
    data->sampleRate = reader->sampleRate;
    for (int start = 0; start < length; start += SampleData::peakBlock) {
        const int n = std::min(SampleData::peakBlock, length - start);
        auto range = data->audio.findMinMax(0, start, n);
        if (channels > 1)
            range = range.getUnionWith(data->audio.findMinMax(1, start, n));
        data->peaks.push_back(range);
    }
    return data;
}

SamplePtr SampleLibrary::get(const juce::String& path) {
    if (path.isEmpty())
        return {};
    if (const auto found = entries.find(path); found != entries.end())
        return found->second.data;
    entries[path] = {};
    pool.addJob([this, path, weak = juce::WeakReference<SampleLibrary>(this)] {
        auto data = decode(path); // the pool is drained before `this` goes away
        juce::MessageManager::callAsync([weak, path, data = std::move(data)] {
            if (auto* self = weak.get()) {
                self->entries[path] = { data != nullptr ? State::ready : State::missing, data };
                self->sendChangeMessage();
            }
        });
    });
    return {};
}

SamplePtr SampleLibrary::getNow(const juce::String& path) {
    if (path.isEmpty())
        return {};
    auto& entry = entries[path];
    if (entry.data == nullptr) {
        entry.data = decode(path);
        entry.state = entry.data != nullptr ? State::ready : State::missing;
    }
    return entry.data;
}

SampleLibrary::State SampleLibrary::state(const juce::String& path) const {
    const auto found = entries.find(path);
    return found == entries.end() ? State::loading : found->second.state;
}

void SampleLibrary::refresh() {
    std::erase_if(entries, [](const auto& e) {
        return e.second.state == State::missing || (e.second.state == State::ready && e.second.data.use_count() == 1);
    });
}

bool SampleLibrary::canRead(const juce::File& file) const {
    return file.hasFileExtension(supportedWildcard().replace("*", ""));
}

} // namespace sonarium
