#include "audio/AudioExport.h"

#include "audio/Mp3Writer.h"

namespace sonarium {

using Format = ExportOptions::Format;

juce::String AudioExport::extensionFor(Format f) { return f == Format::flac24 ? ".flac" : f == Format::mp3 ? ".mp3" : ".wav"; }

juce::String AudioExport::nameFor(Format f) {
    switch (f) {
        case Format::wav16: return "WAV, 16-bit";
        case Format::wav24: return "WAV, 24-bit";
        case Format::wav32: return "WAV, 32-bit float";
        case Format::flac24: return "FLAC, 24-bit";
        case Format::mp3: return "MP3, 320 kbit/s";
    }
    return {};
}

std::vector<Format> AudioExport::availableFormats() {
    std::vector<Format> formats { Format::wav16, Format::wav24, Format::wav32, Format::flac24 };
    if (Mp3Writer::isAvailable())
        formats.push_back(Format::mp3);
    return formats;
}

/** Writes one file, with dither when reducing to 16 bits. */
class FileSink {
public:
    FileSink(const juce::File& target, Format f, double sampleRate) : temporary(target), dither(f == Format::wav16) {
        if (f == Format::mp3) {
            writer = Mp3Writer::create(temporary.getFile(), sampleRate);
            return;
        }
        std::unique_ptr<juce::OutputStream> stream = temporary.getFile().createOutputStream();
        if (stream == nullptr)
            return;
        using Options = juce::AudioFormatWriterOptions;
        const auto writerOptions = Options {}.withSampleRate(sampleRate).withNumChannels(2)
            .withBitsPerSample(f == Format::wav16 ? 16 : f == Format::wav32 ? 32 : 24)
            .withSampleFormat(f == Format::wav32 ? Options::SampleFormat::floatingPoint : Options::SampleFormat::integral);
        if (f == Format::flac24)
            writer = juce::FlacAudioFormat().createWriterFor(stream, writerOptions);
        else
            writer = juce::WavAudioFormat().createWriterFor(stream, writerOptions);
    }

    bool isOpen() const { return writer != nullptr; }

    bool write(const juce::AudioBuffer<float>& audio, int numSamples) {
        if (! dither)
            return writer->writeFromAudioSampleBuffer(audio, 0, numSamples);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < numSamples; ++i)
                dithered.setSample(c, i, audio.getSample(c, i) + (random.nextFloat() - random.nextFloat()) / 32768.0f);
        return writer->writeFromAudioSampleBuffer(dithered, 0, numSamples);
    }

    bool finish() {
        writer.reset(); // completes the header
        return temporary.overwriteTargetFileWithTemporary();
    }

private:
    juce::TemporaryFile temporary;
    std::unique_ptr<juce::AudioFormatWriter> writer;
    bool dither;
    juce::Random random;
    juce::AudioBuffer<float> dithered { 2, maxBlockSize };
};

AudioExport::AudioExport(const Project& project, const ExportOptions& o, const juce::File& target, SampleLibrary& library, PluginProvider* plugins)
    : options(o), renderer(project, o.render, library, plugins) {
    if (! options.stems) {
        outputFiles.push_back(target.withFileExtension(extensionFor(options.format)));
        return;
    }
    // Only tracks that something feeds.
    std::set<Id> used;
    for (const auto& c : project.channels)
        used.insert(c.mixerTrack);
    for (const auto& c : *project.clips)
        if (const auto* t = c.kind == ClipKind::audio ? project.findTrack(c.track) : nullptr)
            used.insert(t->mixerTrack);
    for (size_t hops = 0; hops < project.mixer.size(); ++hops)
        for (const auto& t : project.mixer)
            if (used.contains(t.id)) {
                if (t.output != 0)
                    used.insert(t.output);
                for (const auto& s : t.sends)
                    used.insert(s.target);
            }
    for (const auto& t : project.mixer) {
        if (! used.contains(t.id))
            continue;
        auto file = target.getSiblingFile(juce::File::createLegalFileName(target.getFileNameWithoutExtension() + " - " + t.name) + extensionFor(options.format));
        for (int n = 2; std::find(outputFiles.begin(), outputFiles.end(), file) != outputFiles.end(); ++n)
            file = target.getSiblingFile(juce::File::createLegalFileName(target.getFileNameWithoutExtension() + " - " + t.name + " " + juce::String(n)) + extensionFor(options.format));
        stemTracks.push_back(t.id);
        outputFiles.push_back(file);
    }
}

juce::Result AudioExport::run(const std::function<bool(float)>& progress) {
    std::vector<std::unique_ptr<FileSink>> sinks;
    for (const auto& file : outputFiles) {
        file.getParentDirectory().createDirectory();
        sinks.push_back(std::make_unique<FileSink>(file, options.format, options.render.sampleRate));
        if (! sinks.back()->isOpen())
            return juce::Result::fail("Could not create " + file.getFullPathName());
    }
    const auto writeTo = [](FileSink* sink) { return [sink](const juce::AudioBuffer<float>& b, int n) { return sink->write(b, n); }; };

    OfflineRenderer::Sink master;
    std::vector<OfflineRenderer::TrackSink> tracks;
    if (options.stems)
        for (size_t i = 0; i < sinks.size(); ++i)
            tracks.push_back({ stemTracks[i], writeTo(sinks[i].get()) });
    else
        master = writeTo(sinks.front().get());

    if (const auto result = renderer.run(master, tracks, progress); result.failed())
        return result;
    for (size_t i = 0; i < sinks.size(); ++i)
        if (! sinks[i]->finish())
            return juce::Result::fail("Could not write " + outputFiles[i].getFullPathName());
    return juce::Result::ok();
}

} // namespace sonarium
