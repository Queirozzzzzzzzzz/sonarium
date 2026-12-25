#include "app/ControlRecorder.h"

namespace sonarium {

bool ControlRecorder::move(Id target, const ParamSpec& spec, const juce::String& param, float from, float to, int tick) {
    if (from == to || spec.scale == ParamSpec::Scale::choice)
        return false;
    const auto [found, isNew] = controls.try_emplace({ target, param });
    auto& c = found->second;
    if (isNew) {
        c.original = from;
        c.lastValue = spec.normalise(from);
        c.start = tick / ticksPerStep * ticksPerStep;
        c.points[c.start] = c.lastValue;
    } else if (tick < c.last) { // the song has looped
        const int start = tick / ticksPerStep * ticksPerStep;
        if (start < c.start)
            c.points.try_emplace(c.start = start, c.lastValue);
    } else {
        c.points.erase(c.points.upper_bound(c.last), c.points.lower_bound(tick));
    }
    if ((isNew || tick - c.last > ticksPerStep / 4) && tick - 1 > c.start) // it rested until now
        c.points[tick - 1] = c.lastValue;
    c.points[tick] = c.lastValue = spec.normalise(to);
    c.last = tick;
    return isNew;
}

std::vector<std::pair<Id, juce::String>> ControlRecorder::follow(const Project& before, const Project& now, int tick) {
    std::vector<std::pair<Id, juce::String>> fresh;
    const auto compare = [&](Id target, const ParamSpec& spec, const juce::String& param, float from, float to) {
        if (move(target, spec, param, from, to, tick))
            fresh.push_back({ target, param });
    };
    const auto compareDevice = [&](const Device& a, const Device& b) {
        const auto* type = findDeviceType(b.type);
        if (type != nullptr && a.id == b.id && a.type == b.type && a.params.size() == b.params.size() && b.params.size() == type->params.size())
            for (size_t i = 0; i < b.params.size(); ++i)
                compare(b.id, type->params[i], type->params[i].id, a.params[i], b.params[i]);
    };

    compare(0, tempoSpec(), tempoSpec().id, (float) before.bpm, (float) now.bpm);
    for (const auto& c : now.channels)
        if (const auto* old = before.findChannel(c.id)) {
            compare(c.id, volumeSpec(), volumeSpec().id, old->volume, c.volume);
            compare(c.id, panSpec(), panSpec().id, old->pan, c.pan);
            compare(c.id, pitchSpec(), pitchSpec().id, old->pitch, c.pitch);
            compareDevice(old->instrument, c.instrument);
        }
    for (const auto& t : now.mixer)
        if (const auto* old = before.findMixerTrack(t.id)) {
            compare(t.id, volumeSpec(), volumeSpec().id, old->volume, t.volume);
            compare(t.id, panSpec(), panSpec().id, old->pan, t.pan);
            for (const auto& s : t.sends)
                if (const auto* send = before.findSend(t.id, sendParam(s.target)))
                    compare(t.id, volumeSpec(), sendParam(s.target), send->amount, s.amount);
            for (const auto& e : t.effects)
                if (const auto* effect = findById(old->effects, e.id))
                    compareDevice(*effect, e);
        }
    return fresh;
}

/** Keeps the points that a straight line between their neighbours would miss (Ramer-Douglas-Peucker). */
static std::vector<AutomationPoint> simplify(const std::vector<AutomationPoint>& all) {
    constexpr float tolerance = 0.006f;
    std::vector<bool> keep(all.size(), false);
    keep.front() = keep.back() = true;
    std::vector<std::pair<size_t, size_t>> open { { 0, all.size() - 1 } };
    while (! open.empty()) {
        const auto [from, to] = open.back();
        open.pop_back();
        float worst = tolerance;
        size_t at = from;
        for (size_t i = from + 1; i < to; ++i) {
            const float part = (float) (all[i].tick - all[from].tick) / (float) (all[to].tick - all[from].tick);
            const float miss = std::abs(all[i].value - (all[from].value + (all[to].value - all[from].value) * part));
            if (miss > worst) {
                worst = miss;
                at = i;
            }
        }
        if (at == from)
            continue;
        keep[at] = true;
        open.push_back({ from, at });
        open.push_back({ at, to });
    }
    std::vector<AutomationPoint> kept;
    for (size_t i = 0; i < all.size(); ++i)
        if (keep[i])
            kept.push_back(all[i]);
    return kept;
}

std::vector<ControlRecorder::Take> ControlRecorder::finish() {
    std::vector<Take> takes;
    for (const auto& [name, c] : controls) {
        Take take { name.first, name.second, c.original, c.start, {} };
        std::vector<AutomationPoint> all;
        for (const auto& [tick, value] : c.points)
            all.push_back({ tick - c.start, value, 0.0f });
        take.points = simplify(all);
        takes.push_back(std::move(take));
    }
    controls.clear();
    return takes;
}

} // namespace sonarium
