#include "ai/ProjectReport.h"

#include "commands/Commands.h"
#include "core/Scales.h"
#include "project/MidiFiles.h"
#include "project/ProjectFile.h"
#include "vocals/VocalEngine.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <numeric>
#include <set>

namespace sonarium::ProjectReport {

using juce::String;
using juce::var;

namespace {

using List = juce::Array<var>;

void set(const var& object, const char* name, const var& value) { object.getDynamicObject()->setProperty(name, value); }
double rounded(double value, int decimals = 1) { const double scale = std::pow(10.0, decimals); return std::round(value * scale) / scale; }
double powerDb(double power) { return power <= 1.0e-10 ? -100.0 : 10.0 * std::log10(power); }

/** "9-16" or "9"; positions inside a bar as decimals. */
String barsText(const Project& p, int start, int end) {
    const auto at = [&](double tick) { return String(rounded(tick / p.ticksPerBar(), 2)); };
    if (start % p.ticksPerBar() != 0 || end % p.ticksPerBar() != 0)
        return at(start + p.ticksPerBar()) + " to " + at(end + p.ticksPerBar());
    const int first = start / p.ticksPerBar() + 1, last = end / p.ticksPerBar();
    return first >= last ? String(first) : String(first) + "-" + String(last);
}

String sourceName(const Project& p, const Clip& c) {
    if (c.kind == ClipKind::pattern) return p.findPattern(c.source)->name;
    if (c.kind == ClipKind::audio) return p.findSample(c.source)->name;
    return p.findAutomation(c.source)->name;
}

String scaleText(const Project& p) { return p.scale.isEmpty() ? String() : keyName(p.key).dropLastCharacters(1) + " " + p.scale; }

} // namespace

String toText(const var& value) {
    const auto line = [](const var& v) { return juce::JSON::toString(v, juce::JSON::FormatOptions().withSpacing(juce::JSON::Spacing::singleLine).withMaxDecimalPlaces(4)); };
    const auto* object = value.getDynamicObject();
    if (object == nullptr)
        return line(value);
    juce::StringArray lines;
    for (const auto& property : object->getProperties()) {
        String text = juce::JSON::toString(property.name.toString()) + ": ";
        const auto* list = property.value.getArray();
        if (list != nullptr && ! list->isEmpty() && ((*list)[0].isObject() || (*list)[0].isString())) {
            juce::StringArray items;
            for (const auto& item : *list)
                items.add("  " + line(item));
            text << "[\n" << items.joinIntoString(",\n") << "]";
        } else {
            text << line(property.value);
        }
        lines.add(text);
    }
    return "{" + lines.joinIntoString(",\n") + "}";
}

var summary(const Project& p) {
    const auto mixerName = [&](Id id) { const auto* t = p.findMixerTrack(id); return t != nullptr ? t->name : p.master().name; };
    const auto result = makeArgs({ { "title", p.title }, { "bpm", rounded(p.bpm, 3) }, { "beatsPerBar", p.beatsPerBar }, { "scale", scaleText(p) }, { "swing", rounded(p.swing, 2) },
                                   { "bars", p.songLength() / p.ticksPerBar() }, { "seconds", rounded(p.songLength() * 60.0 / ticksPerBeat / p.bpm) } });
    List channels, patterns, mixer, tracks, markers;
    for (const auto& c : p.channels) {
        const auto v = makeArgs({ { "id", c.id }, { "name", c.name }, { "instrument", c.instrument.displayName() }, { "device", c.instrument.id }, { "volume", rounded(c.volume, 2) }, { "mixer", mixerName(c.mixerTrack) } });
        if (const auto* sample = p.findSample(c.sample)) set(v, "sample", sample->path);
        if (c.mute) set(v, "mute", true);
        if (c.solo) set(v, "solo", true);
        channels.add(v);
    }
    for (const auto& x : p.patterns) {
        const auto parts = makeArgs({});
        for (const auto& [channel, list] : x.notes)
            if (const auto* c = p.findChannel(channel))
                parts.getDynamicObject()->setProperty(c->name, (int) list->size());
        patterns.add(makeArgs({ { "id", x.id }, { "name", x.name }, { "bars", rounded((double) x.lengthInTicks(p.beatsPerBar) / p.ticksPerBar(), 2) }, { "notes", parts } }));
    }
    for (const auto& t : p.mixer) {
        const auto v = makeArgs({ { "id", t.id }, { "name", t.name }, { "volume", rounded(t.volume, 2) } });
        if (t.pan != 0.0f) set(v, "pan", rounded(t.pan, 2));
        if (t.mute) set(v, "mute", true);
        if (t.solo) set(v, "solo", true);
        if (t.id != p.master().id && t.output != p.master().id && t.output != 0) set(v, "output", mixerName(t.output));
        List effects, sends;
        for (const auto& e : t.effects)
            effects.add(e.displayName() + " (id " + String(e.id) + (e.enabled ? ")" : ", off)"));
        for (const auto& s : t.sends)
            sends.add(mixerName(s.target) + " " + String(rounded(s.amount, 2)));
        if (! effects.isEmpty()) set(v, "effects", effects);
        if (! sends.isEmpty()) set(v, "sends", sends);
        mixer.add(v);
    }
    for (const auto& t : p.tracks) {
        List clips;
        for (const auto& c : *p.clips)
            if (c.track == t.id)
                clips.add(sourceName(p, c) + ": " + barsText(p, c.start, c.end()) + (c.mute ? " (muted)" : ""));
        if (clips.isEmpty())
            continue;
        const auto v = makeArgs({ { "id", t.id }, { "name", t.name }, { "clips", clips } });
        if (t.mute) set(v, "mute", true);
        tracks.add(v);
    }
    for (const auto& m : p.markers)
        markers.add(String(rounded((double) m.tick / p.ticksPerBar() + 1.0, 2)) + ": " + m.name);
    set(result, "sections", markers);
    set(result, "channels", channels);
    set(result, "patterns", patterns);
    set(result, "mixer", mixer);
    set(result, "tracks", tracks);
    if (! p.vocals.empty()) {
        List vocals;
        for (const auto& v : p.vocals) {
            List phrases;
            for (const auto& x : *v.phrases) {
                static const char* const states[] = { "no take", "outdated take", "ready" };
                phrases.add(String(x.id) + ": bars " + barsText(p, x.start, x.end()) + ": " + x.text() + " (" + states[(int) Vocals::stateOf(p, v, x)] + ")");
            }
            const auto* track = p.findTrack(v.track);
            vocals.add(makeArgs({ { "id", v.id }, { "name", v.name }, { "engine", v.engine }, { "voice", v.voice }, { "delivery", deliveryNames()[(int) v.delivery] },
                                  { "track", track != nullptr ? track->name : String() }, { "phrases", phrases } }));
        }
        set(result, "vocals", vocals);
    }
    return result;
}

var notes(const Project& p, const Pattern& pattern) {
    List parts;
    for (const auto& [channel, list] : pattern.notes) {
        const auto* c = p.findChannel(channel);
        if (c == nullptr)
            continue;
        List rows;
        for (const auto& n : *list)
            rows.add(List { n.id, n.start, n.length, n.key, rounded(n.velocity, 3) });
        parts.add(makeArgs({ { "channel", c->id }, { "name", c->name }, { "notes", rows } }));
    }
    return makeArgs({ { "id", pattern.id }, { "name", pattern.name }, { "steps", pattern.steps }, { "columns", "id, start, length (ticks), key, velocity" }, { "parts", parts } });
}

// ---- Measuring ------------------------------------------------------------------------------

namespace {

constexpr int numBands = 6;
constexpr float bandEdges[numBands + 1] = { 20, 60, 200, 600, 2000, 6000, 20000 };
const char* const bandNames[numBands] = { "20-60", "60-200", "200-600", "600-2k", "2k-6k", "6k-20k" };

struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    double operator()(double x) {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

/** The two filters of loudness measurements (ITU-R BS.1770). */
std::array<Biquad, 2> loudnessFilters(double rate) {
    std::array<Biquad, 2> f;
    {
        const double k = std::tan(juce::MathConstants<double>::pi * 1681.974450955533 / rate), q = 0.7071752369554196;
        const double high = std::pow(10.0, 3.999843853973347 / 20.0), band = std::pow(high, 0.4996667741545416), a0 = 1.0 + k / q + k * k;
        f[0] = { (high + band * k / q + k * k) / a0, 2.0 * (k * k - high) / a0, (high - band * k / q + k * k) / a0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
    }
    {
        const double k = std::tan(juce::MathConstants<double>::pi * 38.13547087602444 / rate), q = 0.5003270373238773, a0 = 1.0 + k / q + k * k;
        f[1] = { 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
    }
    return f;
}

/** Collects levels, spectrum and the low end of one signal while it is rendered. */
class Meter {
public:
    static constexpr int order = 12, size = 1 << order, reduce = 64;

    explicit Meter(double sampleRate) : rate(sampleRate), piece((int) (sampleRate / 10.0)) {
        for (auto& f : loudness)
            f = loudnessFilters(rate);
        const double k = std::tan(juce::MathConstants<double>::pi * 120.0 / rate);
        for (size_t i = 0; i < 2; ++i) { // a fourth-order low-pass
            const double q = i == 0 ? 0.5411961 : 1.3065630, a0 = 1.0 + k / q + k * k;
            low[i] = { k * k / a0, 2.0 * k * k / a0, k * k / a0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
        }
    }

    void add(const juce::AudioBuffer<float>& audio, int count) {
        const float *l = audio.getReadPointer(0), *r = audio.getReadPointer(1);
        for (int i = 0; i < count; ++i) {
            const double left = l[i], right = r[i];
            const double highest = std::max(std::abs(left), std::abs(right));
            peak = std::max(peak, highest);
            clipped += highest >= 1.0;
            sumLeft += left * left;
            sumRight += right * right;
            sumBoth += left * right;
            const double weightedLeft = loudness[0][1](loudness[0][0](left)), weightedRight = loudness[1][1](loudness[1][0](right));
            pieceWeighted += weightedLeft * weightedLeft + weightedRight * weightedRight;
            piecePlain += 0.5 * (left * left + right * right);
            if (++inPiece == piece) {
                weighted.push_back(pieceWeighted / piece);
                plain.push_back(piecePlain / piece);
                pieceWeighted = piecePlain = 0.0;
                inPiece = 0;
            }
            const double bass = low[1](low[0](0.5 * (left + right)));
            if (++sinceLow == reduce) {
                sinceLow = 0;
                lowEnd.push_back((float) bass);
            }
            frame[0][(size_t) inFrame] = l[i];
            frame[1][(size_t) inFrame] = r[i];
            if (++inFrame == size)
                analyse();
        }
        samples += count;
    }

    /** Loudness in LUFS of all pieces of 100 ms from `first` to `end`, leaving out what is quiet. */
    double lufs(size_t first = 0, size_t end = std::numeric_limits<size_t>::max()) const {
        std::vector<double> blocks;
        for (size_t i = first; i + 4 <= std::min(end, weighted.size()); ++i)
            blocks.push_back((weighted[i] + weighted[i + 1] + weighted[i + 2] + weighted[i + 3]) / 4.0);
        const auto mean = [&](double gate) {
            double sum = 0.0;
            int n = 0;
            for (const double b : blocks)
                if (b > gate) { sum += b; ++n; }
            return n > 0 ? sum / n : 0.0;
        };
        const double open = std::pow(10.0, (-70.0 + 0.691) / 10.0);
        return powerDb(mean(std::max(open, mean(open) * 0.1))) - 0.691;
    }
    double rmsDb() const { return powerDb(0.5 * (sumLeft + sumRight) / std::max<juce::int64>(1, samples)); }
    double correlation() const { return sumLeft * sumRight > 1.0e-12 ? sumBoth / std::sqrt(sumLeft * sumRight) : 1.0; }
    /** Share of each band in the energy, in dB. */
    var bandList() const {
        List list;
        double total = 0.0;
        for (const double b : bands)
            total += b;
        for (const double b : bands)
            list.add(rounded(total > 0.0 ? powerDb(b / total) : -100.0));
        return list;
    }
    double bandShare(int from, int to) const {
        double total = 0.0, part = 0.0;
        for (int i = 0; i < numBands; ++i) {
            total += bands[(size_t) i];
            part += i >= from && i <= to ? bands[(size_t) i] : 0.0;
        }
        return total > 0.0 ? part / total : 0.0;
    }

    double peak = 0.0, sumLeft = 0.0, sumRight = 0.0, sumBoth = 0.0;
    juce::int64 samples = 0, clipped = 0;
    std::vector<double> weighted, plain; // power of each 100 ms
    std::vector<float> lowEnd;           // below 120 Hz, at a reduced rate

private:
    void analyse() {
        inFrame = 0;
        for (auto& channel : frame) {
            work.fill(0.0f);
            std::copy(channel.begin(), channel.end(), work.begin());
            window.multiplyWithWindowingTable(work.data(), size);
            fft.performFrequencyOnlyForwardTransform(work.data(), true);
            for (int i = 1; i < size / 2; ++i) {
                const double hz = i * rate / size;
                for (int b = 0; b < numBands; ++b)
                    if (hz >= bandEdges[b] && hz < bandEdges[b + 1])
                        bands[(size_t) b] += (double) work[(size_t) i] * work[(size_t) i];
            }
        }
    }

    double rate;
    int piece, inPiece = 0, sinceLow = 0, inFrame = 0;
    double pieceWeighted = 0.0, piecePlain = 0.0;
    std::array<std::array<Biquad, 2>, 2> loudness;
    std::array<Biquad, 2> low;
    std::array<std::array<float, size>, 2> frame {};
    std::array<float, size * 2> work {};
    std::array<double, numBands> bands {};
    juce::dsp::FFT fft { order };
    juce::dsp::WindowingFunction<float> window { size, juce::dsp::WindowingFunction<float>::hann, false };
};

constexpr size_t lowEndWindow = 34; // 50 ms

double loudestLowEnd(const std::vector<float>& a) {
    double loudest = 0.0;
    for (size_t at = 0; at + lowEndWindow <= a.size(); at += lowEndWindow)
        loudest = std::max(loudest, std::inner_product(a.begin() + (long) at, a.begin() + (long) (at + lowEndWindow), a.begin() + (long) at, 0.0));
    return loudest;
}

/** Two basses at once: how often both are strong below 120 Hz, and whether they weaken each other.
    Strong is what comes within 20 dB of `loudest`, the strongest bass of any track in the song. */
struct LowEndPair { double together = 0.0, sumDb = 0.0; };
LowEndPair compareLowEnd(const std::vector<float>& a, const std::vector<float>& b, double loudest) {
    std::vector<std::array<double, 3>> power; // a, b and both
    for (size_t at = 0; at + lowEndWindow <= std::min(a.size(), b.size()); at += lowEndWindow) {
        std::array<double, 3> sum {};
        for (size_t i = at; i < at + lowEndWindow; ++i) {
            sum[0] += a[i] * a[i];
            sum[1] += b[i] * b[i];
            sum[2] += (a[i] + b[i]) * (a[i] + b[i]);
        }
        power.push_back(sum);
    }
    const double audible = loudest * 0.01;
    int activeA = 0, activeB = 0, both = 0;
    double separate = 0.0, mixed = 0.0;
    for (const auto& p : power) {
        activeA += p[0] > audible;
        activeB += p[1] > audible;
        if (p[0] > audible && p[1] > audible && std::abs(powerDb(p[0] / p[1])) < 6.0) {
            ++both;
            separate += p[0] + p[1];
            mixed += p[2];
        }
    }
    if (both == 0 || loudest < 1.0e-6)
        return {};
    return { (double) both / std::min(activeA, activeB), powerDb(mixed / separate) };
}

/** Whether sound of one mixer track reaches another, through outputs or sends. */
bool feeds(const Project& p, Id from, Id to) {
    const auto* t = p.findMixerTrack(from);
    if (t == nullptr)
        return false;
    return t->output == to || std::any_of(t->sends.begin(), t->sends.end(), [&](const Send& s) { return s.target == to || feeds(p, s.target, to); }) || feeds(p, t->output, to);
}

void checkArrangement(const Project& p, List& errors, List& warnings, const var& facts) {
    std::set<Id> placed;
    for (const auto& c : *p.clips) {
        if (c.mute)
            continue;
        placed.insert(c.source);
        if (const auto* pattern = c.kind == ClipKind::pattern ? p.findPattern(c.source) : nullptr; pattern != nullptr && pattern->notes.empty())
            warnings.add("Pattern '" + pattern->name + "' is empty but plays in bars " + barsText(p, c.start, c.end()));
    }
    const auto& clips = *p.clips;
    for (size_t i = 0; i < clips.size(); ++i)
        for (size_t k = i + 1; k < clips.size() && clips[k].start < clips[i].end(); ++k)
            if (clips[i].kind == ClipKind::pattern && clips[i].source == clips[k].source && ! clips[i].mute && ! clips[k].mute)
                warnings.add("'" + sourceName(p, clips[i]) + "' plays twice at once in bars " + barsText(p, clips[k].start, std::min(clips[i].end(), clips[k].end())));
    for (const auto& x : p.patterns)
        if (! x.notes.empty() && ! placed.contains(x.id))
            warnings.add("Pattern '" + x.name + "' has notes but is not in the playlist");
    for (const auto& a : p.automations)
        if (! placed.contains(a.id))
            warnings.add("Automation '" + a.name + "' is not in the playlist");
    for (const auto id : ProjectFile::missingSamples(p))
        errors.add("The audio file of '" + p.findSample(id)->name + "' is missing: " + p.findSample(id)->path);

    for (const auto& v : p.vocals) {
        int without = 0, outdated = 0;
        juce::StringArray unknown;
        for (const auto& x : *v.phrases) {
            const auto state = Vocals::stateOf(p, v, x);
            without += state == Vocals::State::empty;
            outdated += state == Vocals::State::outdated;
            unknown.mergeArray(Vocals::unknownWords(x));
        }
        if (without > 0)
            warnings.add("Vocals '" + v.name + "': " + String(without) + " phrases have no audio yet. Render them with SonariumCli vocals render");
        if (outdated > 0)
            warnings.add("Vocals '" + v.name + "': " + String(outdated) + " phrases were changed after they were rendered");
        if (! unknown.isEmpty())
            warnings.add("Vocals '" + v.name + "': nobody knows how to say " + unknown.joinIntoString(", ") + ". Use 'pronounce' in vocal.setPhrase");
    }

    const auto* scale = findScale(p.scale);
    std::map<int, std::set<std::tuple<Id, int, int>>> bars; // what each bar plays
    juce::StringArray unused, outside;
    for (const auto& c : p.channels) {
        const auto played = MidiFiles::arrangedNotes(p, c.id);
        if (played.empty())
            unused.add(c.name);
        std::set<int> keys;
        std::map<int, int> foreign;
        for (const auto& n : played) {
            bars[n.start / p.ticksPerBar()].insert({ c.id, (n.start % p.ticksPerBar() + 60) / 120, n.key }); // small shifts do not count
            keys.insert(n.key);
            if (scale != nullptr && ! isInScale(n.key, p.key, *scale))
                ++foreign[n.key];
        }
        if (keys.size() > 1 && ! foreign.empty()) { // a single key is a drum
            String text = c.name + ":";
            for (const auto& [key, count] : foreign)
                text << " " << keyName(key) << " x" << count;
            outside.add(text);
        }
    }
    std::set<std::set<std::tuple<Id, int, int>>> different;
    int run = 1, longest = 1;
    const std::set<std::tuple<Id, int, int>>* last = nullptr;
    int lastBar = -2;
    for (const auto& [bar, content] : bars) {
        different.insert(content);
        run = last != nullptr && lastBar == bar - 1 && *last == content ? run + 1 : 1;
        longest = std::max(longest, run);
        last = &content;
        lastBar = bar;
    }
    set(facts, "barsWithNotes", (int) bars.size());
    set(facts, "differentBars", (int) different.size());
    set(facts, "longestRepeatOfOneBar", longest);
    if (! unused.isEmpty()) set(facts, "channelsWithoutNotes", unused.joinIntoString(", "));
    if (! outside.isEmpty()) set(facts, "outsideScale", outside.joinIntoString("; "));
    if (longest > 8)
        warnings.add("The same bar is repeated " + String(longest) + " times in a row");
}

} // namespace

var check(const Project& p, SampleLibrary& library, PluginProvider* plugins, const juce::StringArray& missingPlugins) {
    List errors, warnings;
    const auto facts = makeArgs({});
    const auto finish = [&](const var& report) {
        set(report, "ok", errors.isEmpty());
        set(report, "errors", errors);
        set(report, "warnings", warnings);
        return report;
    };
    const auto report = makeArgs({ { "ok", false }, { "errors", {} }, { "warnings", {} } }); // these come first
    checkArrangement(p, errors, warnings, facts);
    for (const auto& name : missingPlugins)
        errors.add("The plugin " + name + " is not installed");
    if (p.songLength() == 0) {
        errors.add("The playlist is empty");
        return finish(report);
    }

    RenderOptions options;
    OfflineRenderer renderer(p, options, library, plugins);
    Meter mix(options.sampleRate);
    std::vector<std::unique_ptr<Meter>> meters;
    std::vector<OfflineRenderer::TrackSink> sinks;
    std::set<Id> fed;
    for (const auto& c : p.channels)
        if (! MidiFiles::arrangedNotes(p, c.id).empty() && ! c.mute)
            fed.insert(c.mixerTrack);
    for (const auto& c : *p.clips)
        if (c.kind == ClipKind::audio && ! c.mute)
            fed.insert(p.findTrack(c.track)->mixerTrack);
    for (const auto& t : p.mixer) {
        meters.push_back(std::make_unique<Meter>(options.sampleRate));
        if (t.id != p.master().id)
            sinks.push_back({ t.id, [meter = meters.back().get()](const juce::AudioBuffer<float>& b, int n) { meter->add(b, n); return true; } });
    }
    struct Dynamics { const MixerTrack* track; const Device* device; double sum = 0.0, most = 0.0; int blocks = 0; };
    std::vector<Dynamics> dynamics;
    for (const auto& t : p.mixer)
        for (const auto& e : t.effects)
            if (e.enabled && (e.type == "compressor" || e.type == "limiter"))
                dynamics.push_back({ &t, &e });

    const int end = p.songLength();
    std::vector<int> tickOfPiece; // where in the song each 100 ms ends, also when the tempo changes
    const auto result = renderer.run([&](const juce::AudioBuffer<float>& b, int n) { mix.add(b, n); return true; }, sinks, [&](float done) {
        tickOfPiece.resize(mix.plain.size(), (int) (done * (float) end));
        for (auto& d : dynamics) {
            const double reduction = renderer.takeReduction(d.device->id);
            d.sum += reduction;
            d.most = std::max(d.most, reduction);
            ++d.blocks;
        }
        return true;
    });
    if (result.failed()) {
        errors.add(result.getErrorMessage());
        return finish(report);
    }

    const double peakDb = gainToDb((float) mix.peak), lufs = mix.lufs();
    if (mix.clipped > 0)
        errors.add("The mix clips: " + String(mix.clipped) + " samples reach full scale. Lower the master or add a limiter");
    if (renderer.invalidBlocks() > 0)
        errors.add("Something produced invalid sound " + String(renderer.invalidBlocks()) + " times");
    if (peakDb < -60.0)
        errors.add("The song is silent");

    // Silence of a bar or more before the end
    const auto barOf = [&](int tick) { return (double) tick / p.ticksPerBar(); };
    size_t quietFrom = 0;
    for (size_t i = 0; i <= tickOfPiece.size(); ++i) {
        if (i < tickOfPiece.size() && powerDb(mix.plain[i]) < -60.0)
            continue;
        const int from = quietFrom == 0 ? 0 : tickOfPiece[quietFrom - 1], to = i == 0 ? 0 : tickOfPiece[i - 1];
        if (to - from >= p.ticksPerBar() && peakDb >= -60.0)
            warnings.add("Silence from bar " + String(barOf(from) + 1.0, 1) + " to " + String(barOf(to) + 1.0, 1));
        quietFrom = i + 1;
    }

    set(report, "mix", makeArgs({ { "peakDb", rounded(peakDb) }, { "lufs", rounded(lufs) }, { "rmsDb", rounded(mix.rmsDb()) }, { "peakToLoudness", rounded(peakDb - lufs) },
                                  { "stereoCorrelation", rounded(mix.correlation(), 2) }, { "seconds", rounded((double) mix.samples / options.sampleRate) } }));
    juce::StringArray names;
    for (const auto* n : bandNames)
        names.add(n);
    set(report, "bandsHz", names.joinIntoString(", "));
    set(report, "bands", mix.bandList());
    if (peakDb >= -60.0) {
        if (peakDb - lufs < 7.0)
            warnings.add("The mix is squashed: its peaks are only " + String(peakDb - lufs, 1) + " dB above its loudness. Turn down the limiter's gain or the loudest tracks");
        if (mix.bandShare(0, 1) > 0.92)
            warnings.add("Nearly all energy is below 200 Hz; the rest is hard to hear on small speakers");
        if (mix.bandShare(0, 1) < 0.02)
            warnings.add("There is hardly any bass below 200 Hz");
        if (mix.bandShare(2, 2) > 0.6)
            warnings.add("Most energy is between 200 and 600 Hz, which sounds muddy");
        if (mix.bandShare(5, 5) < 1.0e-5)
            warnings.add("There is hardly anything above 6 kHz, which sounds dull");
        if (mix.correlation() < 0.0)
            warnings.add("Left and right cancel each other in mono");
    }

    std::vector<Marker> sections = p.markers;
    if (sections.empty() || sections.front().tick > 0)
        sections.insert(sections.begin(), { 0, 0, sections.empty() ? "Song" : "Start" });
    List sectionList;
    for (size_t i = 0; i < sections.size() && sections[i].tick < end; ++i) {
        const int from = sections[i].tick, to = i + 1 < sections.size() ? std::min(end, sections[i + 1].tick) : end;
        if (to <= from)
            continue;
        const auto first = (size_t) (std::lower_bound(tickOfPiece.begin(), tickOfPiece.end(), from) - tickOfPiece.begin());
        const auto last = (size_t) (std::lower_bound(tickOfPiece.begin(), tickOfPiece.end(), to) - tickOfPiece.begin());
        sectionList.add(makeArgs({ { "name", sections[i].name }, { "bars", barsText(p, from, to) }, { "lufs", rounded(mix.lufs(first, last)) } }));
    }
    set(report, "sections", sectionList);

    List trackList;
    for (size_t i = 0; i < p.mixer.size(); ++i) {
        const auto& t = p.mixer[i];
        const auto& m = *meters[i];
        if (t.id == p.master().id || (m.peak < 0.001 && ! fed.contains(t.id)))
            continue;
        const auto v = makeArgs({ { "name", t.name }, { "peakDb", rounded(gainToDb((float) m.peak)) }, { "lufs", rounded(m.lufs()) }, { "bands", m.bandList() } });
        if (t.mute) {
            set(v, "mute", true);
        } else if (m.peak < 0.001) {
            warnings.add("Mixer track '" + t.name + "' receives notes or clips but is silent");
        }
        trackList.add(v);
    }
    set(report, "tracks", trackList);

    List lowList;
    double strongestLow = 0.0;
    for (size_t i = 1; i < p.mixer.size(); ++i)
        strongestLow = std::max(strongestLow, loudestLowEnd(meters[i]->lowEnd));
    for (size_t i = 1; i < p.mixer.size(); ++i)
        for (size_t k = i + 1; k < p.mixer.size(); ++k) {
            if (feeds(p, p.mixer[i].id, p.mixer[k].id) || feeds(p, p.mixer[k].id, p.mixer[i].id))
                continue; // one contains the other
            const auto pair = compareLowEnd(meters[i]->lowEnd, meters[k]->lowEnd, strongestLow);
            if (pair.together < 0.1)
                continue;
            const auto both = p.mixer[i].name + " + " + p.mixer[k].name;
            lowList.add(makeArgs({ { "tracks", both }, { "togetherPercent", juce::roundToInt(100.0 * pair.together) }, { "sumDb", rounded(pair.sumDb) } }));
            if (pair.together > 0.5 || pair.sumDb < -2.0)
                warnings.add(both + " compete below 120 Hz" + (pair.sumDb < -2.0 ? " and weaken each other" : "") + ". Duck one with a sidechain compressor, or give them different rhythms or a low cut");
        }
    set(report, "lowEnd", lowList);

    List dynamicList;
    for (const auto& d : dynamics) {
        const double average = d.sum / std::max(1, d.blocks);
        dynamicList.add(makeArgs({ { "device", d.track->name + " " + d.device->displayName() }, { "averageDb", rounded(average) }, { "mostDb", rounded(d.most) } }));
        if (d.device->sidechain == 0 && average > 6.0)
            warnings.add(d.track->name + ": the " + d.device->displayName().toLowerCase() + " turns down by " + String(average, 1) + " dB on average, which is a lot");
    }
    set(report, "gainReduction", dynamicList);
    set(report, "arrangement", facts);
    return finish(report);
}

} // namespace sonarium::ProjectReport
