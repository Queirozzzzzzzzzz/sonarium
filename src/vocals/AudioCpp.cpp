#include "vocals/AudioCpp.h"

#include "../third_party/audiocpp/audiocpp.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <windows.h>

namespace sonarium {

using Outcome = Generation::Outcome;

struct AudioCpp::Library {
    HMODULE module = nullptr;
    audiocpp_registry* registry = nullptr;
    audiocpp_model* model = nullptr;
    audiocpp_session* session = nullptr;

#define SONARIUM_FUNCTIONS(X) \
    X(abi_version) X(last_error) X(registry_create) X(registry_free) X(model_load) X(model_free) X(session_create) X(session_free) X(session_run) \
    X(request_create) X(request_free) X(request_set_text) X(request_set_option) X(request_set_option_array) X(request_set_voice_audio) \
    X(result_free) X(result_audio) X(result_word_count) X(result_word)
#define SONARIUM_DECLARE(name) decltype(&audiocpp_##name) name = nullptr;
    SONARIUM_FUNCTIONS(SONARIUM_DECLARE)
#undef SONARIUM_DECLARE

    bool resolve() {
        bool complete = true;
#define SONARIUM_RESOLVE(name) \
        name = reinterpret_cast<decltype(name)>(reinterpret_cast<void*>(GetProcAddress(module, "audiocpp_" #name))); \
        complete = complete && name != nullptr;
        SONARIUM_FUNCTIONS(SONARIUM_RESOLVE)
#undef SONARIUM_RESOLVE
        return complete;
    }

    ~Library() {
        if (session != nullptr) session_free(session);
        if (model != nullptr) model_free(model);
        if (registry != nullptr) registry_free(registry);
        // The library itself stays loaded: graphics drivers do not always survive that, and the process ends anyway
    }

    std::optional<Failure> check(audiocpp_status status) const {
        if (status == AUDIOCPP_OK)
            return {};
        const auto detail = juce::String::fromUTF8(last_error());
        // Backends report a failed allocation in several ways
        const bool memory = status == AUDIOCPP_ERR_OUT_OF_MEMORY || detail.containsIgnoreCase("memory") || detail.containsIgnoreCase("bad alloc") || detail.containsIgnoreCase("failed to allocate");
        return Failure { memory ? Outcome::outOfMemory : Outcome::failed, detail };
    }
};

AudioCpp::AudioCpp() : library(std::make_unique<Library>()) {}
AudioCpp::~AudioCpp() = default;

std::optional<AudioCpp::Failure> AudioCpp::open(const GenerationJob& job) {
    auto& l = *library;
    const auto file = job.runtime.getChildFile("audiocpp.dll");
    l.module = LoadLibraryExW(file.getFullPathName().toWideCharPointer(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (l.module == nullptr) {
        const auto code = GetLastError();
        const bool blocked = code == ERROR_VIRUS_INFECTED || code == ERROR_ACCESS_DENIED || code == ERROR_ACCESS_DISABLED_BY_POLICY || code == ERROR_INVALID_IMAGE_HASH || code == 4556; // the last one is Smart App Control
        return Failure { blocked ? Outcome::blocked : Outcome::failed, "error " + juce::String((int) code) + " while loading " + file.getFullPathName() };
    }
    // Packed as major, minor, patch; functions are only added within a major version
    if (! l.resolve() || (l.abi_version() >> 16) != AUDIOCPP_ABI_VERSION_MAJOR || ((l.abi_version() >> 8) & 0xff) < AUDIOCPP_ABI_VERSION_MINOR)
        return Failure { Outcome::failed, "this is not the version of audio.cpp that Sonarium was made for" };
    if (auto failed = l.check(l.registry_create(nullptr, &l.registry)))
        return failed;
    const auto family = job.family.toStdString(), backend = job.backend.toStdString();
    const audiocpp_model_config config { family.c_str(), nullptr, nullptr, nullptr };
    if (auto failed = l.check(l.model_load(l.registry, job.model.getFullPathName().toRawUTF8(), &config, nullptr, &l.model)))
        return failed;
    const audiocpp_backend_config device { backend.c_str(), 0, job.threads };
    return l.check(l.session_create(l.model, job.task.toRawUTF8(), "offline", &device, nullptr, &l.session));
}

std::optional<AudioCpp::Failure> AudioCpp::run(const GenerationRequest& r) {
    auto& l = *library;
    const auto started = juce::Time::getMillisecondCounterHiRes();
    const std::unique_ptr<audiocpp_request, decltype(l.request_free)> request(l.request_create(), l.request_free);
    if (r.text.isNotEmpty())
        if (auto failed = l.check(l.request_set_text(request.get(), r.text.toRawUTF8(), r.language.isEmpty() ? nullptr : r.language.toRawUTF8())))
            return failed;
    for (const auto& [key, value] : r.options)
        if (auto failed = l.check(l.request_set_option(request.get(), key.toRawUTF8(), value.toRawUTF8())))
            return failed;
    for (const auto& [key, list] : r.lists) {
        std::vector<const char*> values;
        for (const auto& item : list)
            values.push_back(item.toRawUTF8());
        if (auto failed = l.check(l.request_set_option_array(request.get(), key.toRawUTF8(), values.data(), values.size())))
            return failed;
    }
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    if (r.voice != juce::File()) {
        const std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(r.voice));
        if (reader == nullptr)
            return Failure { Outcome::failed, "cannot read " + r.voice.getFullPathName() };
        juce::AudioBuffer<float> audio(1, (int) reader->lengthInSamples);
        reader->read(&audio, 0, audio.getNumSamples(), 0, true, false);
        if (auto failed = l.check(l.request_set_voice_audio(request.get(), audio.getReadPointer(0), (size_t) audio.getNumSamples(), (int) reader->sampleRate, 1)))
            return failed;
    }

    audiocpp_result* made = nullptr;
    const auto status = l.session_run(l.session, request.get(), &made);
    const std::unique_ptr<audiocpp_result, decltype(l.result_free)> result(made, l.result_free);
    if (auto failed = l.check(status))
        return failed;
    const float* samples = nullptr;
    size_t frames = 0;
    int rate = 0, channels = 0;
    if (auto failed = l.check(l.result_audio(result.get(), &samples, &frames, &rate, &channels)))
        return failed;
    if (frames == 0 || rate <= 0 || channels < 1 || channels > 2)
        return Failure { Outcome::failed, "the model made no sound" };

    juce::AudioBuffer<float> audio(channels, (int) frames);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < (int) frames; ++i) {
            const float x = samples[(size_t) i * (size_t) channels + (size_t) c];
            if (! std::isfinite(x))
                return Failure { Outcome::failed, "the model calculated values that are not numbers" };
            audio.setSample(c, i, x);
        }
    juce::Array<juce::var> words;
    for (size_t i = 0; i < l.result_word_count(result.get()); ++i) {
        const char* text = nullptr;
        int64_t start = 0, end = 0;
        float confidence = 0.0f;
        if (l.result_word(result.get(), i, &text, &start, &end, &confidence) != AUDIOCPP_OK)
            break;
        words.add(juce::Array<juce::var> { juce::String::fromUTF8(text), (double) start / rate, (double) end / rate });
    }

    r.target.getParentDirectory().createDirectory();
    const auto partial = r.target.getSiblingFile(r.target.getFileName() + ".part");
    partial.deleteFile();
    {
        std::unique_ptr<juce::OutputStream> stream(partial.createOutputStream());
        if (stream == nullptr)
            return Failure { Outcome::failed, "cannot write to " + r.target.getParentDirectory().getFullPathName() };
        juce::WavAudioFormat wav;
        const auto writer = wav.createWriterFor(stream, juce::AudioFormatWriterOptions {}.withSampleRate(rate).withNumChannels(channels).withBitsPerSample(32)
                                                            .withSampleFormat(juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()))
            return Failure { Outcome::failed, "cannot write " + partial.getFullPathName() + "; the disk may be full" };
    }
    auto* info = new juce::DynamicObject();
    const juce::var holder(info);
    info->setProperty("words", words);
    info->setProperty("workSeconds", (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0);
    // The information comes last: whoever sees it finds the audio complete
    if (! partial.moveFileTo(r.target) || ! r.target.withFileExtension("json").replaceWithText(juce::JSON::toString(holder, true)))
        return Failure { Outcome::failed, "cannot write " + r.target.getFullPathName() };
    return {};
}

} // namespace sonarium
