#include "audio/Mp3Writer.h"

#if JUCE_WINDOWS

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

namespace sonarium {

using Microsoft::WRL::ComPtr;

namespace {

/** Media Foundation is needed while a writer exists, on whatever thread uses it. */
struct MediaFoundation {
    MediaFoundation() : com(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), ok(SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) {}
    ~MediaFoundation() {
        if (ok) MFShutdown();
        if (SUCCEEDED(com)) CoUninitialize();
    }
    HRESULT com;
    bool ok;
};

class Writer final : public juce::AudioFormatWriter {
public:
    Writer(double rate) : AudioFormatWriter(nullptr, "MP3", rate, 2, 16) { usesFloatingPointData = false; }
    ~Writer() override {
        if (sink != nullptr && started)
            sink->Finalize();
    }

    bool open(const juce::File& file) {
        const auto rate = (UINT32) sampleRate;
        ComPtr<IMFMediaType> encoded, pcm;
        ComPtr<IMFAttributes> attributes;
        if (! foundation.ok
            || FAILED(MFCreateAttributes(&attributes, 1))
            || FAILED(attributes->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MP3)) // the temporary file has another extension
            || FAILED(MFCreateSinkWriterFromURL(file.getFullPathName().toWideCharPointer(), nullptr, attributes.Get(), &sink))
            || FAILED(MFCreateMediaType(&encoded)) || FAILED(MFCreateMediaType(&pcm)))
            return false;
        encoded->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        encoded->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_MP3);
        encoded->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        encoded->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
        encoded->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 40000);
        pcm->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        pcm->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        pcm->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        pcm->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
        pcm->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        pcm->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        pcm->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate * 4);
        started = SUCCEEDED(sink->AddStream(encoded.Get(), &stream))
               && SUCCEEDED(sink->SetInputMediaType(stream, pcm.Get(), nullptr))
               && SUCCEEDED(sink->BeginWriting());
        return started;
    }

    /** `source` holds 32-bit integers, as for every integer format in JUCE. */
    bool write(const int** source, int numSamples) override {
        ComPtr<IMFMediaBuffer> buffer;
        ComPtr<IMFSample> sample;
        const auto bytes = (DWORD) numSamples * 4;
        BYTE* data = nullptr;
        if (FAILED(MFCreateMemoryBuffer(bytes, &buffer)) || FAILED(buffer->Lock(&data, nullptr, nullptr)))
            return false;
        auto* out = reinterpret_cast<juce::int16*>(data);
        for (int i = 0; i < numSamples; ++i)
            for (int c = 0; c < 2; ++c)
                *out++ = (juce::int16) (source[c] != nullptr ? source[c][i] >> 16 : 0);
        buffer->Unlock();
        buffer->SetCurrentLength(bytes);
        const auto time = [&](juce::int64 position) { return (LONGLONG) (position * 10'000'000 / (juce::int64) sampleRate); };
        if (FAILED(MFCreateSample(&sample)) || FAILED(sample->AddBuffer(buffer.Get()))
            || FAILED(sample->SetSampleTime(time(written))) || FAILED(sample->SetSampleDuration(time(written + numSamples) - time(written))))
            return false;
        written += numSamples;
        return SUCCEEDED(sink->WriteSample(stream, sample.Get()));
    }

private:
    MediaFoundation foundation;
    ComPtr<IMFSinkWriter> sink;
    DWORD stream = 0;
    bool started = false;
    juce::int64 written = 0;
};

} // namespace

std::unique_ptr<juce::AudioFormatWriter> Mp3Writer::create(const juce::File& file, double sampleRate) {
    auto writer = std::make_unique<Writer>(sampleRate);
    if (! writer->open(file))
        return {};
    return writer;
}

bool Mp3Writer::isAvailable() {
    static const bool available = [] {
        const MediaFoundation foundation;
        const MFT_REGISTER_TYPE_INFO output { MFMediaType_Audio, MFAudioFormat_MP3 };
        IMFActivate** found = nullptr;
        UINT32 count = 0;
        if (! foundation.ok || FAILED(MFTEnumEx(MFT_CATEGORY_AUDIO_ENCODER, MFT_ENUM_FLAG_ALL, nullptr, &output, &found, &count)))
            return false;
        for (UINT32 i = 0; i < count; ++i)
            found[i]->Release();
        CoTaskMemFree(found);
        return count > 0;
    }();
    return available;
}

} // namespace sonarium

#endif
