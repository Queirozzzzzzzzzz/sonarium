#include "modules/playlist/ClipSettings.h"

#include "ui/components/Controls.h"

namespace sonarium {
namespace {

using Scale = ParamSpec::Scale;

class ClipSettings : public juce::Component, private Session::Listener {
public:
    ClipSettings(Session& s, Id clip) : session(s), id(clip) {
        addKnob(volume, "Volume", [](Clip& c, float v) { c.gain = v <= -59.9f ? 0.0f : dbToGain(v); });
        addKnob(pitch, "Pitch", [](Clip& c, float v) { c.pitch = v; });
        addKnob(speed, "Speed", [this](Clip& c, float v) { changeSpeed(c, [v](Clip& x) { x.speed = v; }); });
        addKnob(fadeIn, "Fade in", [](Clip& c, float v) { c.fadeIn = juce::jmin(juce::roundToInt(v * ticksPerBeat), c.length - c.fadeOut); });
        addKnob(fadeOut, "Fade out", [](Clip& c, float v) { c.fadeOut = juce::jmin(juce::roundToInt(v * ticksPerBeat), c.length - c.fadeIn); });
        tempo.setTitle("Original tempo");
        tempo.setComponentID("clipTempo");
        tempo.setTooltip("The tempo at which this audio was made");
        tempo.onChange = [this](float v, const juce::String& key) { edit(key, [this, v](Clip& c) { changeSpeed(c, [v](Clip& x) { x.tempo = v; }); }); };
        addAndMakeVisible(tempo);

        addButton(reverse, "clipReverse", "Play backwards", [this](Clip& c, bool on) {
            // The same part of the file stays in the clip.
            const double used = c.length / ticksPerSecond() * session.project().speedOf(c);
            if (const double seconds = fileSeconds(); seconds > 0.0)
                c.audioOffset = juce::jmax(0.0, seconds - c.audioOffset - used);
            c.reverse = on;
        });
        addButton(keepPitch, "clipKeepPitch", "Off: faster also sounds higher, as on tape", [](Clip& c, bool on) { c.keepPitch = on; });
        addButton(follow, "clipFollow", "Stretches the audio so that its beats stay with the project's", [this](Clip& c, bool on) {
            changeSpeed(c, [&](Clip& x) {
                x.speed = session.project().speedOf(x); // keep the present speed when switching off
                x.tempo = on ? guess() : 0.0;
            });
        });
        normalise.setButtonText("Normalise");
        normalise.setTooltip("Sets the volume so that the loudest moment just reaches full level");
        normalise.setWantsKeyboardFocus(false);
        normalise.onClick = [this] { edit({}, [this](Clip& c) {
            if (const float peak = loudest(c); peak > 0.0f)
                c.gain = juce::jmin(4.0f, 0.99f / peak);
        }); };
        addAndMakeVisible(normalise);
        session.addListener(this);
        refresh();
        setSize(316, 184);
    }
    ~ClipSettings() override { session.removeListener(this); }

    void paint(juce::Graphics& g) override {
        const auto* c = clip();
        const auto* sample = c != nullptr ? session.project().findSample(c->source) : nullptr;
        if (sample == nullptr)
            return;
        const auto& t = Theme::of(*this);
        g.setColour(t.text);
        g.setFont(Theme::font(13.0f, true));
        g.drawText(sample->name, getLocalBounds().removeFromTop(20).reduced(4, 0), juce::Justification::centredLeft);
        g.setFont(Theme::font(11.0f));
        for (const auto* knob : { &volume, &pitch, &speed, &fadeIn, &fadeOut }) {
            const auto r = knob->getBounds().withSizeKeepingCentre(62, 100);
            g.setColour(t.text);
            g.drawText(knob->getTitle(), r.withTop(knob->getBottom()).withHeight(14), juce::Justification::centred);
            g.setColour(t.textMuted);
            g.drawText(knob->specification().format(knob->value()), r.withTop(knob->getBottom() + 14).withHeight(14), juce::Justification::centred);
        }
    }
    void resized() override {
        auto r = getLocalBounds().withTrimmedTop(24);
        auto knobs = r.removeFromTop(74);
        for (auto* knob : { &volume, &pitch, &speed, &fadeIn, &fadeOut })
            knob->setBounds(knobs.removeFromLeft(getWidth() / 5).withHeight(40).withSizeKeepingCentre(40, 40));
        r.reduce(6, 0);
        auto row = r.removeFromTop(26);
        follow.setBounds(row.removeFromLeft(190));
        tempo.setBounds(row.removeFromLeft(100).reduced(0, 2));
        r.removeFromTop(2);
        row = r.removeFromTop(26);
        keepPitch.setBounds(row.removeFromLeft(190));
        normalise.setBounds(row.removeFromLeft(100).reduced(0, 1));
        reverse.setBounds(r.removeFromTop(26).removeFromLeft(190));
    }

private:
    const Clip* clip() const { return session.project().findClip(id); }
    double ticksPerSecond() const { return session.project().bpm / 60.0 * ticksPerBeat; }

    void addKnob(ValueControl& knob, const char* name, std::function<void(Clip&, float)> apply) {
        knob.setTitle(name);
        knob.setComponentID("clip" + juce::String(name).removeCharacters(" "));
        knob.onChange = [this, apply](float v, const juce::String& key) { edit(key, [&](Clip& c) { apply(c, v); }); };
        addAndMakeVisible(knob);
    }
    void addButton(juce::ToggleButton& button, const char* componentId, const char* tooltip, std::function<void(Clip&, bool)> apply) {
        button.setComponentID(componentId);
        button.setTooltip(tooltip);
        button.setWantsKeyboardFocus(false);
        button.onClick = [this, &button, apply] { edit({}, [&](Clip& c) { apply(c, button.getToggleState()); }); };
        addAndMakeVisible(button);
    }

    /** Changes the clip as it was when the gesture began, so that rounding does not add up. */
    void edit(const juce::String& gesture, const std::function<void(Clip&)>& change) {
        const auto* now = clip();
        if (now == nullptr)
            return;
        if (gesture.isEmpty() || gesture != lastGesture)
            atStart = *now;
        lastGesture = gesture;
        auto c = atStart;
        change(c);
        juce::Array<juce::var> list { makeArgs({ { "id", c.id }, { "length", c.length }, { "audioOffset", c.audioOffset }, { "gain", c.gain }, { "speed", c.speed }, { "tempo", c.tempo },
            { "pitch", c.pitch }, { "keepPitch", c.keepPitch }, { "reverse", c.reverse }, { "fadeIn", c.fadeIn }, { "fadeOut", c.fadeOut } }) };
        session.run("clips.set", makeArgs({ { "clips", list } }), gesture);
    }
    /** The clip grows or shrinks so that it holds the same part of the file. */
    void changeSpeed(Clip& c, const std::function<void(Clip&)>& change) const {
        const double before = session.project().speedOf(c);
        change(c);
        const double ratio = before / session.project().speedOf(c);
        c.length = juce::jmax(1, juce::roundToInt(c.length * ratio));
        c.fadeIn = juce::jmin(juce::roundToInt(c.fadeIn * ratio), c.length);
        c.fadeOut = juce::jmin(juce::roundToInt(c.fadeOut * ratio), c.length - c.fadeIn);
    }

    SamplePtr data() const {
        const auto* c = clip();
        const auto* sample = c != nullptr ? session.project().findSample(c->source) : nullptr;
        return sample != nullptr ? session.samples().get(sample->path) : nullptr;
    }
    double fileSeconds() const { const auto d = data(); return d != nullptr ? d->seconds() : 0.0; }
    double guess() const {
        const auto* c = clip();
        const auto* sample = c != nullptr ? session.project().findSample(c->source) : nullptr;
        const double seconds = fileSeconds();
        return sample != nullptr && seconds > 0.0 ? guessTempo(seconds, sample->name) : session.project().bpm;
    }
    /** The peak of the part that the clip plays. */
    float loudest(const Clip& c) const {
        const auto d = data();
        if (d == nullptr)
            return 0.0f;
        const double used = c.length / ticksPerSecond() * session.project().speedOf(c);
        const double from = c.reverse ? d->seconds() - c.audioOffset - used : c.audioOffset;
        const int first = juce::jlimit(0, (int) d->peaks.size(), (int) (from * d->sampleRate / SampleData::peakBlock));
        const int last = juce::jlimit(0, (int) d->peaks.size(), (int) std::ceil((from + used) * d->sampleRate / SampleData::peakBlock));
        float peak = 0.0f;
        for (int i = first; i < last; ++i)
            peak = juce::jmax(peak, std::abs(d->peaks[(size_t) i].getStart()), std::abs(d->peaks[(size_t) i].getEnd()));
        return peak;
    }

    void refresh() {
        const auto* c = clip();
        if (c == nullptr) {
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                box->dismiss();
            return;
        }
        const bool follows = c->tempo > 0.0;
        volume.setValue(gainToDb(c->gain));
        pitch.setValue(c->pitch);
        speed.setValue((float) session.project().speedOf(*c));
        speed.setEnabled(! follows);
        speed.setTooltip(follows ? "The speed follows the project tempo" : "Changes the speed of the audio and the length of the clip");
        fadeIn.setValue((float) c->fadeIn / ticksPerBeat);
        fadeOut.setValue((float) c->fadeOut / ticksPerBeat);
        tempo.setVisible(follows);
        tempo.setValue((float) c->tempo);
        follow.setToggleState(follows, juce::dontSendNotification);
        reverse.setToggleState(c->reverse, juce::dontSendNotification);
        keepPitch.setToggleState(c->keepPitch, juce::dontSendNotification);
        repaint();
    }
    void projectChanged(const Project&, const Project&) override { refresh(); }

    Session& session;
    Id id;
    Clip atStart;
    juce::String lastGesture;
    ValueControl volume { ValueControl::Style::knob, { "volume", "Volume", -60.0f, 12.0f, 0.0f, "dB", Scale::linear, {} } };
    ValueControl pitch { ValueControl::Style::knob, { "pitch", "Pitch", -24.0f, 24.0f, 0.0f, "st", Scale::linear, {} } };
    ValueControl speed { ValueControl::Style::knob, { "speed", "Speed", (float) minClipSpeed, (float) maxClipSpeed, 1.0f, "x", Scale::logarithmic, {} } };
    ValueControl fadeIn { ValueControl::Style::knob, { "fadeIn", "Fade in", 0.0f, 16.0f, 0.0f, "beats", Scale::linear, {} } };
    ValueControl fadeOut { ValueControl::Style::knob, { "fadeOut", "Fade out", 0.0f, 16.0f, 0.0f, "beats", Scale::linear, {} } };
    ValueControl tempo { ValueControl::Style::number, { "tempo", "Original tempo", 30.0f, 300.0f, 120.0f, "BPM", Scale::linear, {} } };
    juce::ToggleButton follow { "Follow the project tempo" }, keepPitch { "Keep the pitch when stretching" }, reverse { "Reverse" };
    juce::TextButton normalise;
};

} // namespace

std::unique_ptr<juce::Component> createClipSettings(Session& s, Id clip) { return std::make_unique<ClipSettings>(s, clip); }

void showClipSettings(Session& s, Id clip, juce::Rectangle<int> screenArea) {
    juce::CallOutBox::launchAsynchronously(createClipSettings(s, clip), screenArea, nullptr);
}

} // namespace sonarium
