#include "audio/SampleLibrary.h"

#include "audio/Slices.h"
#include "project/FactoryContent.h"

namespace sonarium {

// Files are decoded into memory; this bounds a single one to about 700 MB of audio.
constexpr juce::int64 maxSamples = 90'000'000;

SampleLibrary::SampleLibrary() { formats.registerBasicFormats(); }
SampleLibrary::~SampleLibrary() {
    keepVariants({});
    pool.removeAllJobs(true, 10000);
}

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
    data->findPeaks();
    data->onsets = findOnsets(data->audio, data->sampleRate);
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

SamplePtr SampleLibrary::get(const juce::String& path, const SampleVariant& variant) {
    auto source = get(path);
    if (source == nullptr || variant.original())
        return source;
    const VariantKey key { path, variant };
    if (const auto found = variants.find(key); found != variants.end())
        return found->second.data;
    auto cancelled = std::make_shared<std::atomic<bool>>(false);
    variants[key] = { nullptr, cancelled };
    pool.addJob([key, source, cancelled, weak = juce::WeakReference<SampleLibrary>(this)] {
        if (cancelled->load())
            return;
        auto data = makeVariant(*source, key.second, cancelled.get());
        juce::MessageManager::callAsync([weak, key, cancelled, data = std::move(data)] {
            auto* self = weak.get();
            if (self == nullptr || cancelled->load())
                return;
            self->variants[key].data = data;
            self->sendChangeMessage();
        });
    });
    return {};
}

SamplePtr SampleLibrary::getNow(const juce::String& path, const SampleVariant& variant) {
    const auto source = getNow(path);
    if (source == nullptr || variant.original())
        return source;
    auto& entry = variants[{ path, variant }];
    if (entry.data == nullptr) {
        if (entry.cancelled != nullptr)
            *entry.cancelled = true;
        entry = { makeVariant(*source, variant), std::make_shared<std::atomic<bool>>(false) };
    }
    return entry.data;
}

void SampleLibrary::keepVariants(const std::set<VariantKey>& wanted) {
    std::erase_if(variants, [&](const auto& v) {
        if (wanted.contains(v.first))
            return false;
        *v.second.cancelled = true;
        return true;
    });
}

bool SampleLibrary::preparing() const {
    return std::any_of(variants.begin(), variants.end(), [](const auto& v) { return v.second.data == nullptr; });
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

void SampleLibrary::releaseUnused(juce::int64 maxBytes) {
    const auto unused = [](const auto& e) { return e.second.state == State::ready && e.second.data.use_count() == 1; };
    juce::int64 bytes = 0;
    for (const auto& e : entries)
        if (unused(e))
            bytes += (juce::int64) e.second.data->audio.getNumChannels() * e.second.data->length() * (juce::int64) sizeof(float);
    if (bytes > maxBytes)
        std::erase_if(entries, unused);
}

bool SampleLibrary::canRead(const juce::File& file) const {
    return file.hasFileExtension(supportedWildcard().replace("*", ""));
}

} // namespace sonarium
