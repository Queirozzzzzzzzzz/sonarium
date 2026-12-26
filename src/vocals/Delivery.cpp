#include "vocals/Delivery.h"

#include "vocals/VocalEngine.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace sonarium::Delivery {

juce::Result plan(const Project& p, const VocalTrack& v, const VocalPhrase& phrase, Plan& result) {
    const auto unknown = Vocals::unknownWords(phrase);
    if (! unknown.isEmpty())
        return juce::Result::fail("Nobody knows how to say: " + unknown.joinIntoString(", ") + ". Give a pronunciation");
    const double secondsPerTick = 60.0 / (p.bpm * ticksPerBeat);
    const auto swung = [&](int tick) { // as the engine plays notes
        const int song = phrase.start + tick;
        return (tick + ((song / ticksPerStep) % 2 == 1 ? p.swing * ticksPerStep * 0.5 : 0.0)) * secondsPerTick;
    };
    const double origin = swung(0);
    result = {};
    for (const auto& word : Vocals::words(phrase)) {
        Slot slot;
        slot.text = word.text;
        slot.phonemes = word.phonemes;
        for (int i = word.first; i < word.first + word.count; ++i) {
            const auto& s = phrase.syllables[(size_t) i];
            const double start = lead + swung(s.start) - origin;
            slot.notes.push_back({ start, start + s.length * secondsPerTick, (double) s.key + v.transpose });
        }
        slot.start = slot.notes.front().start;
        slot.end = slot.notes.back().end;
        slot.onBeat = (phrase.start + phrase.syllables[(size_t) word.first].start) % ticksPerBeat == 0;
        if (! result.words.empty()) // swing moves starts but not ends
            result.words.back().end = result.words.back().notes.back().end = std::min(result.words.back().end, slot.start);
        result.words.push_back(std::move(slot));
    }
    if (result.words.empty())
        return juce::Result::fail("The phrase has no words");
    result.length = result.words.back().end + tail;
    return juce::Result::ok();
}

void loosen(Plan& plan, const Speech& speech) {
    auto& words = plan.words;
    if (speech.words.size() != words.size())
        return;
    constexpr double gap = 0.03, shortest = 0.05, amount = 0.7;
    const auto fixed = [&](size_t i) { return i == 0 || words[i].onBeat || words[i].start - words[i - 1].end > gap; };
    std::vector<double> starts;
    for (const auto& w : words)
        starts.push_back(w.start);
    for (size_t first = 0; first < words.size();) {
        size_t next = first + 1;
        while (next < words.size() && ! fixed(next))
            ++next;
        // Up to the next fixed word, or to the end of the last one if a rest follows
        const bool runsOn = next < words.size() && words[next].start - words[next - 1].end <= gap;
        const double from = words[first].start, to = runsOn ? words[next].start : words[next - 1].end;
        const double spokenFrom = speech.words[first].getStart(), spokenTo = runsOn ? speech.words[next].getStart() : speech.words[next - 1].getEnd();
        if (spokenTo > spokenFrom)
            for (size_t i = first + 1; i < next; ++i) {
                const double natural = from + (speech.words[i].getStart() - spokenFrom) / (spokenTo - spokenFrom) * (to - from);
                starts[i] += std::clamp((natural - starts[i]) * amount, -maxShift, maxShift);
                starts[i] = std::clamp(starts[i], starts[i - 1] + shortest, std::max(starts[i - 1] + shortest, to - shortest * (double) (next - i)));
            }
        first = next;
    }
    for (size_t i = 0; i < words.size(); ++i) {
        auto& w = words[i];
        const bool runsOn = i + 1 < words.size() && words[i + 1].start - w.end <= gap;
        const double start = starts[i], end = runsOn ? starts[i + 1] : w.end, scale = (end - start) / std::max(1.0e-6, w.end - w.start);
        for (auto& n : w.notes)
            n = { start + (n.start - w.start) * scale, start + (n.end - w.start) * scale, n.key };
        w.start = start;
        w.end = end;
    }
}

Plan performance(Plan plan) {
    double syllables = 0.0, sounding = 0.0;
    for (const auto& w : plan.words) {
        syllables += (double) w.notes.size();
        sounding += w.end - w.start;
    }
    // Not without limit: the longer a take, the more memory it needs, and tightening costs quality
    const double times = std::min({ syllables / std::max(0.01, sounding) / comfortable, 1.8, 20.0 / plan.length });
    if (times <= 1.05)
        return plan;
    const auto move = [&](double t) { return lead + (t - lead) * times; };
    for (auto& w : plan.words) {
        w.start = move(w.start);
        w.end = move(w.end);
        for (auto& n : w.notes)
            n = { move(n.start), move(n.end), n.key };
    }
    plan.length = plan.words.back().end + tail;
    return plan;
}

std::vector<float> pitchOf(const std::vector<float>& audio, double rate) {
    // Compares the sound with itself a little later; the shortest delay that fits well is one period
    const int hop = juce::roundToInt(rate * frame), window = juce::roundToInt(rate * 0.05);
    const int shortest = (int) (rate / 420.0), longest = (int) (rate / 60.0);
    std::vector<float> padded((size_t) window, 0.0f);
    padded.insert(padded.end(), audio.begin(), audio.end());
    padded.resize(padded.size() + (size_t) (2 * window + longest + hop), 0.0f);
    std::vector<float> result;
    std::vector<float> score((size_t) longest + 2);
    for (int at = 0; at < (int) audio.size(); at += hop) {
        const float* x = padded.data() + window / 2 + at;
        double energy = 0.0, later = 0.0;
        for (int i = 0; i < window; ++i)
            energy += x[i] * x[i];
        float found = 0.0f;
        if (energy / window > 1.0e-5) {
            for (int i = 0; i < window; ++i)
                later += x[i + shortest - 1] * x[i + shortest - 1];
            float highest = 0.0f;
            for (int lag = shortest - 1; lag <= longest + 1; ++lag) {
                double product = 0.0;
                for (int i = 0; i < window; i += 2)
                    product += x[i] * x[i + lag];
                score[(size_t) lag] = (float) (2.0 * product / std::sqrt(energy * std::max(1.0e-9, later) + 1.0e-12));
                later += x[lag + window] * x[lag + window] - x[lag] * x[lag];
                if (lag >= shortest && lag <= longest)
                    highest = std::max(highest, score[(size_t) lag]);
            }
            if (highest > 0.6f)
                for (int lag = shortest; lag <= longest; ++lag)
                    if (score[(size_t) lag] > 0.92f * highest && score[(size_t) lag] >= score[(size_t) lag + 1]) {
                        found = (float) (rate / lag);
                        break;
                    }
        }
        result.push_back(found);
    }
    for (size_t i = 1; i + 1 < result.size(); ++i) // single frames that jump are mistakes
        if (result[i] > 0.0f && result[i - 1] > 0.0f && result[i + 1] > 0.0f)
            result[i] = std::max(std::min(result[i - 1], result[i]), std::min(std::max(result[i - 1], result[i]), result[i + 1]));
    return result;
}

TimeMap::TimeMap(const Speech& speech, const Plan& plan) {
    const double end = (double) speech.audio.size() / speech.rate;
    const double first = speech.words.empty() ? 0.0 : speech.words.front().getStart();
    points.emplace_back(0.0, std::max(0.0, first - plan.words.front().start));
    const auto add = [&](double take, double spoken) {
        if (take > points.back().first + 1.0e-3)
            points.emplace_back(take, std::max(spoken, points.back().second));
    };
    for (size_t i = 0; i < std::min(speech.words.size(), plan.words.size()); ++i) {
        add(plan.words[i].start, speech.words[i].getStart());
        add(plan.words[i].end, speech.words[i].getEnd());
    }
    points.emplace_back(plan.length, std::min(end, points.back().second + plan.length - points.back().first));
}

double TimeMap::operator()(double t) const {
    const auto next = std::upper_bound(points.begin(), points.end(), t, [](double x, const auto& point) { return x < point.first; });
    if (next == points.begin())
        return points.front().second;
    if (next == points.end())
        return points.back().second;
    const auto& a = *(next - 1);
    const auto& b = *next;
    return a.second + (b.second - a.second) * (t - a.first) / (b.first - a.first);
}

std::vector<float> fit(const Speech& speech, const Plan& plan) {
    // As in TimeStretch, but the speed changes from word to word
    const TimeMap map(speech, plan);
    const int hop = juce::roundToInt(speech.rate * 0.02), reach = juce::roundToInt(speech.rate * 0.01), margin = 3 * hop + 2 * reach;
    const int length = juce::roundToInt(plan.length * speech.rate);
    std::vector<float> source((size_t) margin, 0.0f), out((size_t) (length + 2 * hop), 0.0f);
    source.insert(source.end(), speech.audio.begin(), speech.audio.end());
    source.resize(source.size() + (size_t) margin, 0.0f);
    const int last = (int) source.size() - 2 * hop - reach;
    int previous = -1;
    for (int at = 0; at < length; at += hop) {
        const int ideal = std::clamp(margin + juce::roundToInt(map(at / speech.rate) * speech.rate), reach, last);
        int best = ideal;
        if (previous >= 0) {
            const float* wanted = source.data() + std::min(previous + hop, last);
            double highest = -1.0e9;
            for (int shift = -reach; shift <= reach; shift += 2) {
                const float* x = source.data() + ideal + shift;
                double product = 0.0, energy = 1.0e-6;
                for (int i = 0; i < hop; i += 2) {
                    product += wanted[i] * x[i];
                    energy += x[i] * x[i];
                }
                if (const double score = product / std::sqrt(energy); score > highest) {
                    highest = score;
                    best = ideal + shift;
                }
            }
        }
        for (int i = 0; i < 2 * hop; ++i)
            out[(size_t) (at + i)] += source[(size_t) (best + i)] * (0.5f - 0.5f * std::cos(juce::MathConstants<float>::pi * ((float) i + 0.5f) / (float) hop));
        previous = best;
    }
    out.resize((size_t) length);
    return out;
}

static double middle(std::vector<double> values) {
    if (values.empty())
        return 0.0;
    std::nth_element(values.begin(), values.begin() + (std::ptrdiff_t) (values.size() / 2), values.end());
    return values[values.size() / 2];
}

static double toKey(double hz) { return 69.0 + 12.0 * std::log2(hz / 440.0); }

std::vector<float> rapPitch(const Speech& speech, const Plan& plan, float expression) {
    const TimeMap map(speech, plan);
    const auto spoken = pitchOf(speech.audio, speech.rate);
    std::vector<double> voiced, keys;
    for (const float hz : spoken)
        if (hz > 0.0f)
            voiced.push_back(toKey(hz));
    for (const auto& w : plan.words)
        for (const auto& n : w.notes)
            keys.push_back(n.key);
    const double voice = middle(voiced), melody = middle(keys);
    // The voice stays in its own range: a guide written high does not make a rapper sing high
    const double centre = voice + 2.0 + std::clamp((melody - voice) * 0.25, -2.0, 2.0);
    const double lively = 0.7 + expression * 1.1, pull = 0.35;

    std::vector<float> result;
    for (double t = 0.0; t < plan.length; t += frame) {
        const auto index = (size_t) (map(t) / frame);
        const float hz = index < spoken.size() ? spoken[index] : 0.0f;
        double towards = 0.0;
        bool sounds = false; // a pitch outside the words would ask for sound there
        for (const auto& w : plan.words) {
            sounds = sounds || (t >= w.start - frame && t < w.end);
            for (const auto& n : w.notes)
                if (t >= n.start && t < n.end)
                    towards = std::clamp(n.key - melody, -7.0, 7.0) * pull;
        }
        result.push_back(hz > 0.0f && sounds ? (float) keyToHz(centre + (toKey(hz) - voice) * lively + towards) : 0.0f);
    }
    return result;
}

double lateness(const std::vector<float>& audio, double rate, const Plan& plan) {
    constexpr double hop = 0.005;
    constexpr int order = 9, size = 1 << order; // 21 ms at 24 kHz
    const std::vector<int> edges { 2, 5, 8, 12, 18, 26, 38, 56, 80, 120, 170, 250 };
    const size_t bands = edges.size() - 1;
    juce::dsp::FFT fft(order);
    juce::dsp::WindowingFunction<float> window((size_t) size, juce::dsp::WindowingFunction<float>::hann);
    std::vector<std::vector<double>> levels;
    double loudest = 0.0;
    for (int frameIndex = 0;; ++frameIndex) {
        const auto at = (size_t) juce::roundToInt(frameIndex * hop * rate);
        if (at + (size_t) size > audio.size())
            break;
        std::vector<float> block((size_t) size * 2, 0.0f);
        std::copy_n(audio.begin() + (std::ptrdiff_t) at, size, block.begin());
        window.multiplyWithWindowingTable(block.data(), (size_t) size);
        fft.performFrequencyOnlyForwardTransform(block.data());
        auto& row = levels.emplace_back(bands, 0.0);
        for (size_t b = 0; b < bands; ++b) {
            for (int i = edges[b]; i < edges[b + 1]; ++i)
                row[b] += block[(size_t) i];
            loudest = std::max(loudest, row[b]);
        }
    }
    if (loudest <= 0.0)
        return 0.0;
    std::vector<double> rises(1, 0.0); // how much the sound grows from one frame to the next
    double usual = 0.0;
    for (size_t f = 1; f < levels.size(); ++f) {
        double sum = 0.0;
        for (size_t b = 0; b < bands; ++b)
            sum += std::max(0.0, std::log((levels[f][b] + 0.01 * loudest) / (levels[f - 1][b] + 0.01 * loudest)));
        rises.push_back(sum);
        usual += sum / (double) levels.size();
    }
    const auto riseAt = [&](double t) { // of the frames whose middle is around t
        const int f = juce::roundToInt((t - size * 0.5 / rate) / hop);
        double sum = 0.0;
        for (int i = f - 2; i <= f + 3; ++i)
            sum += i >= 0 && i < (int) rises.size() ? rises[(size_t) i] / 6.0 : 0.0;
        return sum;
    };
    double best = 0.0, highest = 0.0;
    for (int shift = 0; shift <= 40; ++shift) {
        double sum = 0.0;
        int count = 0;
        for (const auto& w : plan.words)
            for (const auto& n : w.notes) {
                sum += riseAt(n.start + shift * hop);
                ++count;
            }
        if (sum / count > highest) {
            highest = sum / count;
            best = shift * hop;
        }
    }
    return highest > 1.5 * usual ? best : 0.0;
}

void advance(std::vector<float>& audio, double rate, double seconds) {
    const auto count = std::min(audio.size(), (size_t) std::max(0, juce::roundToInt(seconds * rate)));
    audio.erase(audio.begin(), audio.begin() + (std::ptrdiff_t) count);
    audio.resize(audio.size() + count, 0.0f);
}

void keepWordsOnly(std::vector<float>& audio, double rate, const Plan& plan) {
    constexpr double before = 0.08, after = 0.06, fade = 0.05; // consonants begin early and breath ends late
    for (size_t i = 0; i < audio.size(); ++i) {
        const double t = (double) i / rate;
        double distance = 1.0e9;
        for (const auto& w : plan.words)
            distance = std::min(distance, t < w.start - before ? w.start - before - t : t > w.end + after ? t - w.end - after : 0.0);
        if (distance > 0.0)
            audio[i] *= (float) std::max(0.0, 1.0 - distance / fade);
    }
}

juce::AudioBuffer<float> finish(const std::vector<float>& audio, double rate) {
    // Upwards with a windowed sinc: the simple interpolation of the engine would mirror the highs
    const double step = rate / finishedRate;
    const int length = (int) ((double) audio.size() / step), half = 24;
    juce::AudioBuffer<float> out(1, std::max(1, length));
    out.clear();
    const auto at = [&](int i) { return i >= 0 && i < (int) audio.size() ? (double) audio[(size_t) i] : 0.0; };
    for (int i = 0; i < length; ++i) {
        const double position = i * step;
        const int centre = (int) std::floor(position);
        double sum = 0.0;
        for (int k = centre - half + 1; k <= centre + half; ++k) {
            const double x = position - k, a = juce::MathConstants<double>::pi * x;
            sum += at(k) * (std::abs(x) < 1.0e-9 ? 1.0 : std::sin(a) / a) * (0.5 + 0.5 * std::cos(a / half));
        }
        out.setSample(0, i, (float) sum);
    }
    // Even loudness from take to take, measured where there is a voice
    std::vector<double> levels;
    const int block = (int) finishedRate / 20;
    for (int i = 0; i + block <= length; i += block)
        if (const double level = out.getRMSLevel(0, i, block); level > 1.0e-4)
            levels.push_back(level);
    std::sort(levels.begin(), levels.end());
    if (! levels.empty()) {
        const size_t from = levels.size() / 2;
        const double loud = std::accumulate(levels.begin() + (std::ptrdiff_t) from, levels.end(), 0.0) / (double) (levels.size() - from);
        const double peak = out.getMagnitude(0, length);
        out.applyGain((float) std::min(0.16 / loud, 0.89 / std::max(1.0e-6, peak)));
    }
    const int edge = std::min(length / 2, (int) (finishedRate * 0.01));
    out.applyGainRamp(0, edge, 0.0f, 1.0f);
    out.applyGainRamp(length - edge, edge, 1.0f, 0.0f);
    return out;
}

} // namespace sonarium::Delivery
