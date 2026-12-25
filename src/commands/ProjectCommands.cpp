#include "commands/Commands.h"
#include "commands/Notation.h"
#include "core/Scales.h"

namespace sonarium {

static juce::Result readPoints(const Args& a, Automation& automation) {
    std::vector<AutomationPoint> points;
    for (const auto& item : a.list("points")) {
        const Args point(item);
        points.push_back({ point.integer("tick"), point.number("value"), point.number("curve") });
    }
    if (points.empty())
        return juce::Result::fail("Automation needs at least one point");
    std::stable_sort(points.begin(), points.end(), [](const auto& x, const auto& y) { return x.tick < y.tick; });
    automation.points = std::move(points);
    return juce::Result::ok();
}

void registerProjectCommands(CommandRegistry& r) {
    const auto pointsParam = listParam("points", "Curve points in ticks from the clip start.", {
        integerParam("tick", "Position in ticks.", 0, maxTick).asRequired(),
        numberParam("value", "Proportion of the parameter's range.", 0, 1).asRequired(),
        numberParam("curve", "Bend towards the next point; positive starts slowly.", -1, 1) });

    juce::StringArray scales;
    for (const auto& s : scaleTypes())
        scales.add(s.name);
    r.add({ "project.set", "Change project settings", "Changes the title, tempo, meter, key, swing or loop region.", {
        stringParam("title", "Project title."), stringParam("author", "Author."),
        numberParam("bpm", "Tempo in beats per minute.", 20, 400),
        integerParam("beatsPerBar", "Beats (quarter notes) in a bar.", 1, 16),
        stringParam("key", "Root of the scale.").oneOf(Notation::pitchNames()),
        stringParam("scale", "Scale of the song, shown in the piano roll. It does not change notes.").oneOf(scales),
        numberParam("swing", "Delays every second step.", 0, 1),
        booleanParam("loopEnabled", "Loop the region in song mode."),
        integerParam("loopStart", "Loop start in ticks.", 0, maxTick), integerParam("loopEnd", "Loop end in ticks.", 0, maxTick) },
        [](Project& p, const Args& a, juce::var&) {
            a.update("title", p.title);
            a.update("author", p.author);
            a.update("bpm", p.bpm);
            a.update("beatsPerBar", p.beatsPerBar);
            a.update("swing", p.swing);
            if (a.has("key"))
                p.key = Notation::pitchClass(a.text("key"));
            if (a.has("scale"))
                p.scale = a.text("scale") == scaleTypes().front().name ? juce::String() : a.text("scale");
            a.update("loopEnabled", p.loopEnabled);
            a.update("loopStart", p.loopStart);
            a.update("loopEnd", p.loopEnd);
            if (p.loopEnabled && p.loopEnd - p.loopStart < ticksPerStep)
                return juce::Result::fail("The loop must be at least one step long");
            return juce::Result::ok();
        } });

    const auto sortMarkers = [](Project& p) { std::stable_sort(p.markers.begin(), p.markers.end(), [](const Marker& x, const Marker& y) { return x.tick < y.tick; }); };
    r.add({ "marker.add", "Add marker", "Names a place in the song, such as a verse or a chorus.", {
        integerParam("tick", "Song position in ticks.", 0, maxTick), numberParam("bar", "Song position in bars, the first being 1, instead of ticks.", 1, 60000), stringParam("name", "Name.") },
        [sortMarkers](Project& p, const Args& a, juce::var& out) {
            if (a.has("tick") == a.has("bar"))
                return juce::Result::fail("Give either 'tick' or 'bar'");
            Marker m;
            m.id = p.newId();
            m.tick = a.has("bar") ? (int) std::min((double) maxTick, std::round((a.real("bar") - 1.0) * p.ticksPerBar())) : a.integer("tick");
            m.name = a.text("name", "Marker " + juce::String((int) p.markers.size() + 1));
            out = makeArgs({ { "id", m.id } });
            p.markers.push_back(std::move(m));
            sortMarkers(p);
            return juce::Result::ok();
        } });

    r.add({ "marker.set", "Change marker", "Moves or renames a marker.", {
        idParam("marker", "Marker id.").asRequired(), integerParam("tick", "Song position in ticks.", 0, maxTick), stringParam("name", "Name.") },
        [sortMarkers](Project& p, const Args& a, juce::var&) {
            auto* m = findById(p.markers, a.id("marker"));
            if (m == nullptr)
                return edit::missing("marker", a.id("marker"));
            a.update("tick", m->tick);
            a.update("name", m->name);
            sortMarkers(p);
            return juce::Result::ok();
        } });

    r.add({ "marker.remove", "Delete marker", "Deletes a marker.", { idParam("marker", "Marker id.").asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            const auto id = a.id("marker");
            return std::erase_if(p.markers, [&](const Marker& m) { return m.id == id; }) > 0 ? juce::Result::ok() : edit::missing("marker", id);
        } });

    r.add({ "sample.add", "Add sample", "Registers an audio file so that audio clips can use it.", {
        stringParam("path", "Absolute path, or factory:<name>.").asRequired() },
        [](Project& p, const Args& a, juce::var& out) {
            out = makeArgs({ { "id", edit::addSample(p, a.text("path")) } });
            return juce::Result::ok();
        } });

    r.add({ "sample.relink", "Relink sample", "Points a sample to another file.", {
        idParam("sample", "Sample id.").asRequired(), stringParam("path", "Absolute path.").asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            auto* s = findById(p.samples, a.id("sample"));
            if (s == nullptr)
                return edit::missing("sample", a.id("sample"));
            s->path = a.text("path");
            return juce::Result::ok();
        } });

    r.add({ "sample.set", "Rename sample", "Changes the name shown for a sample.", {
        idParam("sample", "Sample id.").asRequired(), stringParam("name", "Name.").asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            auto* s = findById(p.samples, a.id("sample"));
            if (s == nullptr)
                return edit::missing("sample", a.id("sample"));
            s->name = a.text("name");
            return juce::Result::ok();
        } });

    r.add({ "sample.remove", "Remove sample", "Removes a sample from the project with its audio clips. The file stays on the disk.", {
        idParam("sample", "Sample id.").asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            const auto id = a.id("sample");
            if (std::erase_if(p.samples, [&](const Sample& s) { return s.id == id; }) == 0)
                return edit::missing("sample", id);
            std::erase_if(p.clips.edit(), [&](const Clip& c) { return c.kind == ClipKind::audio && c.source == id; });
            for (auto& c : p.channels)
                if (c.sample == id)
                    c.sample = 0;
            return juce::Result::ok();
        } });

    r.add({ "automation.add", "Add automation", "Creates an automation curve for a parameter. Place it with clips.add.", {
        idParam("target", "Channel, mixer track or device id; 0 for the project.").asRequired(),
        stringParam("param", "volume, pan, bpm (project), send:<track id> (level of a mixer track's send) or a device parameter id.").asRequired(),
        stringParam("name", "Name; defaults to the parameter."), colourParam(), pointsParam },
        [](Project& p, const Args& a, juce::var& out) {
            Automation automation;
            automation.target = a.id("target");
            automation.param = a.text("param");
            const auto* spec = p.findParam(automation.target, automation.param);
            if (spec == nullptr)
                return juce::Result::fail("Nothing to automate: id " + juce::String(automation.target) + " has no parameter '" + automation.param + "'");
            automation.id = p.newId();
            automation.name = a.text("name", p.describeTarget(automation.target, automation.param));
            automation.colour = paletteColour((int) p.automations.size() + 3);
            a.updateColour(automation.colour);
            const auto value = spec->normalise(p.paramValue(automation.target, automation.param));
            automation.points = std::vector<AutomationPoint> { { 0, value, 0 }, { p.ticksPerBar() * 4, value, 0 } };
            if (a.has("points"))
                if (const auto result = readPoints(a, automation); result.failed())
                    return result;
            out = makeArgs({ { "id", automation.id } });
            p.automations.push_back(std::move(automation));
            return juce::Result::ok();
        } });

    r.add({ "automation.write", "Write automation", "Moves a parameter along a curve given in bars and in the parameter's own unit, and places it in the playlist. "
            "After its last point the parameter stays where it is.", {
        idParam("target", "Channel, mixer track or device id; 0 for the project.").asRequired(), stringParam("param", "As for automation.add.").asRequired(),
        idParam("track", "Playlist track for the clip.").asRequired(),
        stringParam("curve", "Points as bar:value, for example '1:300 9:6000^0.4 17.5:300'. The first bar is 1; ^ bends towards the next point, positive starts slowly.").asRequired(),
        stringParam("name", "Name; defaults to the parameter.") },
        [](Project& p, const Args& a, juce::var& out) {
            const auto target = a.id("target");
            const auto param = a.text("param");
            const auto* spec = p.findParam(target, param);
            if (spec == nullptr)
                return juce::Result::fail("Nothing to automate: id " + juce::String(target) + " has no parameter '" + param + "'");
            if (p.findTrack(a.id("track")) == nullptr)
                return edit::missing("playlist track", a.id("track"));
            std::vector<Notation::CurvePoint> curve;
            if (const auto result = Notation::readCurve(a.text("curve"), curve); result.failed())
                return result;
            const auto tickOf = [&](double bar) { return std::round(bar * p.ticksPerBar()); };
            if (tickOf(curve.back().bar) > maxTick)
                return juce::Result::fail("That is after the end of the longest possible song");
            Clip clip;
            clip.kind = ClipKind::automation;
            clip.track = a.id("track");
            clip.start = (int) tickOf(curve.front().bar);
            std::vector<AutomationPoint> points;
            for (const auto& x : curve) {
                if (x.value < spec->min - 1.0e-4f || x.value > spec->max + 1.0e-4f)
                    return juce::Result::fail("'" + param + "' must be between " + juce::String(spec->min) + " and " + juce::String(spec->max) + ", not " + juce::String(x.value));
                points.push_back({ (int) tickOf(x.bar) - clip.start, spec->normalise(x.value), x.bend });
            }
            clip.length = std::max(ticksPerStep, points.back().tick);
            Automation automation;
            automation.id = clip.source = p.newId();
            automation.name = a.text("name", p.describeTarget(target, param));
            automation.colour = paletteColour((int) p.automations.size() + 3);
            automation.target = target;
            automation.param = param;
            automation.points = std::move(points);
            clip.id = p.newId();
            out = makeArgs({ { "id", automation.id }, { "clip", clip.id } });
            p.automations.push_back(std::move(automation));
            p.clips.edit().push_back(clip);
            edit::sortClips(p);
            return juce::Result::ok();
        } });

    r.add({ "automation.set", "Edit automation", "Renames an automation curve or replaces its points.", {
        idParam("automation", "Automation id.").asRequired(), stringParam("name", "Name."), colourParam(), pointsParam },
        [](Project& p, const Args& a, juce::var&) {
            auto* automation = findById(p.automations, a.id("automation"));
            if (automation == nullptr)
                return edit::missing("automation", a.id("automation"));
            a.update("name", automation->name);
            a.updateColour(automation->colour);
            return a.has("points") ? readPoints(a, *automation) : juce::Result::ok();
        } });

    r.add({ "automation.remove", "Delete automation", "Deletes an automation curve and its clips.", {
        idParam("automation", "Automation id.").asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            const auto id = a.id("automation");
            if (std::erase_if(p.automations, [&](const auto& x) { return x.id == id; }) == 0)
                return edit::missing("automation", id);
            std::erase_if(p.clips.edit(), [&](const Clip& c) { return c.kind == ClipKind::automation && c.source == id; });
            return juce::Result::ok();
        } });

    r.add({ "controller.link", "Link MIDI controller", "Lets a knob or fader of a MIDI device move a parameter. One controller may move several; a parameter follows one controller.", {
        integerParam("channel", "MIDI channel.", 1, 16).asRequired(), integerParam("controller", "Controller number.", 0, 127).asRequired(),
        idParam("target", "Channel, mixer track or device id; 0 for the project.").asRequired(), stringParam("param", "As for automation.add.").asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            const ControllerLink link { a.integer("channel"), a.integer("controller"), a.id("target"), a.text("param") };
            if (p.findParam(link.target, link.param) == nullptr)
                return juce::Result::fail("Id " + juce::String(link.target) + " has no parameter '" + link.param + "'");
            std::erase_if(p.controllers, [&](const ControllerLink& x) { return x.target == link.target && x.param == link.param; });
            p.controllers.push_back(link);
            return juce::Result::ok();
        } });

    r.add({ "controller.unlink", "Unlink MIDI controller", "Frees a parameter from its MIDI controller.", {
        idParam("target", "Channel, mixer track or device id; 0 for the project.").asRequired(), stringParam("param", "As for automation.add.").asRequired() },
        [](Project& p, const Args& a, juce::var&) {
            return std::erase_if(p.controllers, [&](const ControllerLink& x) { return x.target == a.id("target") && x.param == a.text("param"); }) > 0
                ? juce::Result::ok() : juce::Result::fail("No MIDI controller is linked to this parameter");
        } });
}

} // namespace sonarium
