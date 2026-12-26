#include "ai/Describe.h"
#include "ai/ProjectReport.h"
#include "app/Session.h"
#include "vocals/Phonemes.h"
#include "audio/AudioExport.h"
#include "project/FactoryContent.h"
#include "project/MidiFiles.h"
#include "project/ProjectFile.h"
#include "project/ProjectSerializer.h"

#include <iostream>
#include <iterator>

using namespace sonarium;

static const char* const usage = R"(SonariumCli: compose, inspect, check and render projects without the user interface.
docs/AI_COMPOSITION.md explains scripts and has examples.

  SonariumCli describe [--brief | <name>...]
      What scripts can use. --brief: everything in short. Names: a command (pattern.write), a group (notes),
      a device (synth), a preset, or commands, devices, sounds, presets, scales. Without either: all of it as JSON Schema.
  SonariumCli run <script.json|-> [--project <in.sonarium>] [--import <in.mid>] [--save <out.sonarium>]
                  [--render <out.wav>] [--stems <out.wav>] [--midi <out.mid>] [--json]
      Applies a script (- reads it from the standard input) to a project, or to an empty one. If any command fails,
      nothing is written. Without --save it is a trial run. --json prints the ids behind the names of the script.
  SonariumCli inspect <project.sonarium> [--summary | --pattern <name or id>]
      Prints a project as JSON: all of it, an overview, or the notes of a pattern.
  SonariumCli check <project.sonarium>
      Renders in memory and reports faults, levels, frequency balance and arrangement as JSON. Fails if there are errors.
  SonariumCli render <project.sonarium> <out.wav|flac|mp3|mid> [--stems]
      Renders the arrangement, or writes its notes to a MIDI file.
  SonariumCli vocals status | voices | bench
      Installed vocal engines and what this computer can do; the voices; a speed test with a short line.
  SonariumCli vocals import <project.sonarium> <lyrics.txt|lrc> --save <out.sonarium> [--vocal <name>]
      Adds lyrics as phrases to a vocal track (a new one unless named).
  SonariumCli vocals render <project.sonarium> --save <out.sonarium> [--vocal <name>] [--phrases <id,id|all>] [--engine soulx|kokoro]
                  [--backend auto|cpu|vulkan|cuda] [--quality auto|draft|balanced|high] [--seed <n>]
      Makes the audio of phrases that are new or changed and puts it on the playlist. Interrupted? Run it again: finished phrases are kept.
  SonariumCli vocals preview <project.sonarium> <out.wav> --phrase <id> [--engine ...] [--backend ...] [--quality ...] [--seed ...]
      Makes one phrase without changing the project.
)";

static int fail(const juce::String& message) {
    std::cerr << "Error: " << message << std::endl;
    return 1;
}

static juce::File fileArgument(const juce::String& path) { return juce::File::getCurrentWorkingDirectory().getChildFile(path.unquoted()); }

/** Separates "--name value", "--flag" and plain arguments. What is unknown is refused: a mistyped --save must not pass in silence. */
struct Arguments {
    juce::StringArray plain;
    juce::StringPairArray values { false };
    juce::String error;

    Arguments(const juce::StringArray& args, const juce::StringArray& withValue, const juce::StringArray& flags) {
        for (int i = 0; i < args.size(); ++i) {
            if (! args[i].startsWith("--")) {
                plain.add(args[i]);
            } else if (flags.contains(args[i])) {
                values.set(args[i], "yes");
            } else if (! withValue.contains(args[i])) {
                error = "Unknown option " + args[i];
            } else if (i + 1 >= args.size() || args[i + 1].startsWith("--")) {
                error = args[i] + " needs a value";
            } else {
                values.set(args[i], args[i + 1]);
                ++i;
            }
        }
    }
    bool has(const char* name) const { return values.containsKey(name); }
    juce::File file(const char* name) const { return fileArgument(values[name]); }
};

static juce::Result render(const Project& project, const juce::File& target, bool stems, SampleLibrary& library, PluginHost& plugins, juce::StringArray& written) {
    if (target.hasFileExtension("mid")) {
        const auto result = MidiFiles::writeSong(project, target);
        if (result.wasOk())
            written.add(target.getFullPathName());
        return result;
    }
    using Format = ExportOptions::Format;
    ExportOptions options;
    options.stems = stems;
    options.format = target.hasFileExtension("flac") ? Format::flac24 : target.hasFileExtension("mp3") ? Format::mp3 : Format::wav24;
    for (const auto& name : plugins.notInstalled(project))
        std::cerr << "Warning: the plugin " << name << " is not installed and stays silent" << std::endl;
    AudioExport exporter(project, options, target, library, &plugins.offline());
    if (const auto result = exporter.run(nullptr); result.failed())
        return result;
    for (const auto& file : exporter.files())
        written.add(file.getFullPathName());
    return juce::Result::ok();
}

static juce::Result readScript(const juce::String& name, juce::var& script) {
    juce::String text;
    if (name == "-") {
        const std::string input { std::istreambuf_iterator<char>(std::cin), {} };
        text = juce::String::createStringFromData(input.data(), (int) input.size());
    } else if (const auto file = fileArgument(name); file.existsAsFile()) {
        text = file.loadFileAsString();
    } else {
        return juce::Result::fail("There is no file " + file.getFullPathName());
    }
    if (const auto parsed = juce::JSON::parse(text, script); parsed.failed())
        return juce::Result::fail("The script is not valid JSON: " + parsed.getErrorMessage());
    return juce::Result::ok();
}

/** The names a script gave with "as", without those that exist in every script. */
static juce::var givenNames(const juce::var& all) {
    auto* result = new juce::DynamicObject();
    const juce::var holder(result);
    for (const auto& p : all.getDynamicObject()->getProperties())
        if (const auto name = p.name.toString(); all.getDynamicObject()->hasProperty(name.upToFirstOccurrenceOf(".", false, false) + ".id") && ! name.endsWith(".id"))
            result->setProperty(p.name, p.value);
    return holder;
}

static int runScript(const juce::StringArray& rest) {
    const Arguments args(rest, { "--project", "--import", "--save", "--render", "--stems", "--midi" }, { "--json" });
    if (args.error.isNotEmpty())
        return fail(args.error);
    if (args.plain.size() != 1)
        return fail("Name one script, or - for the standard input");
    if (args.has("--save") && ! args.file("--save").hasFileExtension(ProjectFile::extension))
        return fail("The name after --save must end with " + ProjectFile::extension);
    juce::var script;
    if (const auto read = readScript(args.plain[0], script); read.failed())
        return fail(read.getErrorMessage());

    // The same object that is behind the interface, without opening any audio device
    const auto session = std::make_unique<Session>();
    auto project = createEmptyProject();
    if (args.has("--project"))
        if (const auto loaded = ProjectFile::load(args.file("--project"), project, session->preferences().sampleFolders()); loaded.failed())
            return fail(loaded.getErrorMessage());
    session->projectStore().reset(std::move(project));
    if (args.has("--import"))
        if (const auto imported = session->importMidi(args.file("--import")); imported.failed())
            return fail(imported.getErrorMessage());

    const auto folder = args.plain[0] == "-" ? juce::File::getCurrentWorkingDirectory() : fileArgument(args.plain[0]).getParentDirectory();
    const auto outcome = session->runScript(script, "Script", folder);
    if (outcome.status.failed())
        return fail(outcome.status.getErrorMessage() + "\nNothing was written.");

    juce::StringArray written;
    if (args.has("--save")) {
        if (const auto saved = ProjectFile::save(session->project(), args.file("--save")); saved.failed())
            return fail(saved.getErrorMessage());
        written.add(args.file("--save").getFullPathName());
    }
    for (const auto* option : { "--midi", "--render", "--stems" })
        if (args.has(option))
            if (const auto result = render(session->project(), args.file(option), juce::String(option) == "--stems", session->samples(), session->plugins(), written); result.failed())
                return fail(result.getErrorMessage());

    if (args.has("--json")) {
        std::cout << ProjectReport::toText(makeArgs({ { "commands", outcome.executed }, { "names", givenNames(outcome.names) }, { "files", juce::var(written) } })) << std::endl;
        return 0;
    }
    std::cout << "Applied " << outcome.executed << " commands" << (args.has("--save") ? "" : ". The project was not saved, as there is no --save") << std::endl;
    for (const auto& file : written)
        std::cout << "Wrote " << file << std::endl;
    return 0;
}

// ---- Vocals ---------------------------------------------------------------------------------

static juce::String gigabytes(juce::int64 bytes) { return juce::String((double) bytes / 1.0e9, 1) + " GB"; }

static int vocalStatus() {
    const auto h = Hardware::detect();
    std::cout << "Processor: " << h.processor << ", " << h.threads << " threads used\nMemory: " << gigabytes(h.memory) << ", " << gigabytes(h.freeMemory) << " free\nGraphics: "
              << (h.graphics.isEmpty() ? juce::String("none") : h.graphics + ", " + gigabytes(h.videoMemory) + (h.sharedMemory ? " shared with the processor" : " free")) << "\nFolder: " << Catalogue::folder().getFullPathName() << "\n\n";
    for (const auto& p : Catalogue::packs())
        std::cout << (Catalogue::isInstalled(p) ? "installed      " : "not installed  ") << p.id.paddedRight(' ', 11) << p.name << " (" << juce::String(p.bytes() / 1000000) << " MB, " << p.licence << ")\n";
    std::cout << "\n";
    for (const auto& e : vocalEngines()) {
        VocalSetup setup;
        const auto result = VocalSetup::choose({}, h, e.id, setup);
        std::cout << e.id << ": " << (result.failed() ? result.getErrorMessage() : "ready with " + VocalSettings::describe(setup.backend).toLowerCase() + (e.id == "soulx" ? ", " + VocalSettings::qualityNames()[(int) setup.quality] + " quality" : juce::String())) << "\n";
    }
    return 0;
}

/** Waits for a job and shows its progress on the error output. */
static VocalRenderer::Status waitFor(const std::function<VocalRenderer::Status()>& ask) {
    for (juce::String shown;;) {
        const auto s = ask();
        const auto line = s.finished ? juce::String() : s.text + ", " + juce::String(s.done) + " of " + juce::String(s.total);
        if (line != shown && line.isNotEmpty())
            std::cerr << line << std::endl;
        shown = line;
        if (s.finished)
            return s;
        juce::Thread::sleep(50);
    }
}

static int vocalBench() {
    auto project = createEmptyProject();
    ProjectStore store;
    store.reset(std::move(project));
    CommandDispatcher run(store);
    run.run("project.set", makeArgs({ { "bpm", 100 } }));
    const auto vocal = run.run("vocal.addTrack", makeArgs({})).id();
    const auto written = run.run("vocal.write", makeArgs({ { "vocal", vocal }, { "phrases", juce::Array<juce::var> { makeArgs({ { "bar", 1 },
        { "text", "Take it to the riv-er and we nev-er look a-round" }, { "notes", "A4:1 A4 Bb4 A4 G4 A4 F4 G4 A4 G4 F4 E4 D4:2" } }) } } }));
    if (! written.ok())
        return fail(written.error());
    const auto phrase = (int) written.output["ids"][0];
    std::cout << "engine  backend  quality    work s  audio s  work per second of audio  peak memory" << std::endl;
    bool any = false;
    int seed = (int) (juce::Time::currentTimeMillis() % 1000000); // not from the cache
    for (const auto& e : vocalEngines()) {
        run.run("vocal.setTrack", makeArgs({ { "vocal", vocal }, { "engine", e.id } }));
        for (const auto* backend : { "cpu", "vulkan", "cuda" }) {
            VocalSettings settings { backend, VocalSettings::Quality::draft };
            VocalSetup setup;
            if (VocalSetup::choose(settings, Hardware::detect(), e.id, setup).failed())
                continue;
            run.run("vocal.setPhrase", makeArgs({ { "phrase", phrase }, { "seed", ++seed } }));
            VocalRenderer renderer(store.project(), { phrase }, settings);
            const auto s = waitFor([&] { return renderer.status(); });
            any = true;
            std::cout << e.id.paddedRight(' ', 8) << juce::String(backend).paddedRight(' ', 9);
            if (s.result.failed()) {
                std::cout << s.result.getErrorMessage() << std::endl;
                continue;
            }
            std::cout << juce::String("draft").paddedRight(' ', 11) << juce::String(s.workSeconds, 1).paddedLeft(' ', 6) << juce::String(s.audioSeconds, 1).paddedLeft(' ', 9)
                      << juce::String(s.workSeconds / s.audioSeconds, 1).paddedLeft(' ', 26) << gigabytes(s.peakMemory).paddedLeft(' ', 13) << std::endl;
        }
    }
    return any ? 0 : fail("The vocal engines are not installed. Run install_vocals.ps1");
}

static int vocalCommand(juce::StringArray args) {
    const auto what = args[0];
    args.remove(0);
    if (what == "status")
        return vocalStatus();
    if (what == "bench")
        return vocalBench();
    if (what == "voices") {
        for (const auto& e : vocalEngines()) {
            std::cout << e.id << " (" << e.name << "): " << e.description << "\n";
            for (const auto& v : e.voices)
                std::cout << "  " << v.id.paddedRight(' ', 14) << v.name << "\n";
        }
        return 0;
    }
    if (what != "import" && what != "render" && what != "preview")
        return fail("Write vocals status, voices, bench, import, render or preview");

    const Arguments given(args, what == "import" ? juce::StringArray { "--save", "--vocal" }
                              : what == "render" ? juce::StringArray { "--save", "--vocal", "--phrases", "--engine", "--backend", "--quality", "--seed" }
                                                 : juce::StringArray { "--phrase", "--engine", "--backend", "--quality", "--seed" }, {});
    if (given.error.isNotEmpty())
        return fail(given.error);
    if (given.plain.size() != (what == "render" ? 1 : 2))
        return fail(what == "import" ? "Name a project and a file with lyrics" : what == "render" ? "Name one project" : "Name a project and the file to write");
    if (what != "preview" && (! given.has("--save") || ! given.file("--save").hasFileExtension(ProjectFile::extension)))
        return fail("Say where to write the result: --save <name>" + ProjectFile::extension);
    const auto session = std::make_unique<Session>();
    auto project = createEmptyProject();
    if (const auto loaded = ProjectFile::load(fileArgument(given.plain[0]), project, session->preferences().sampleFolders()); loaded.failed())
        return fail(loaded.getErrorMessage());
    session->projectStore().reset(std::move(project));
    const auto& now = session->project();
    const auto run = [&](const juce::String& name, const juce::var& values, const juce::String& key) { return CommandDispatcher(session->projectStore()).run(name, values, key); };

    Id vocal = 0;
    if (given.has("--vocal")) {
        for (const auto& v : now.vocals)
            if (v.name == given.values["--vocal"] || juce::String(v.id) == given.values["--vocal"])
                vocal = v.id;
        if (vocal == 0 && what == "render")
            return fail("There is no vocal track called '" + given.values["--vocal"] + "'");
    }
    if (what == "import") {
        const auto lyrics = fileArgument(given.plain[1]);
        if (! lyrics.existsAsFile())
            return fail("There is no file " + lyrics.getFullPathName());
        if (vocal == 0)
            vocal = run("vocal.addTrack", given.has("--vocal") ? makeArgs({ { "name", given.values["--vocal"] } }) : makeArgs({}), {}).id();
        const auto added = run("vocal.importLyrics", makeArgs({ { "vocal", vocal }, { "text", lyrics.loadFileAsString() } }), {});
        if (! added.ok())
            return fail(added.error());
        if (const auto saved = ProjectFile::save(now, given.file("--save")); saved.failed())
            return fail(saved.getErrorMessage());
        std::cout << ProjectReport::toText(added.output) << "\nWrote " << given.file("--save").getFullPathName() << std::endl;
        return 0;
    }

    VocalSettings settings = session->preferences().vocalSettings();
    if (given.has("--backend")) {
        if (! VocalSettings::backendNames().contains(given.values["--backend"]))
            return fail("--backend can be: " + VocalSettings::backendNames().joinIntoString(", "));
        settings.backend = given.values["--backend"];
    }
    if (given.has("--quality")) {
        const int index = VocalSettings::qualityNames().indexOf(given.values["--quality"]);
        if (index < 0)
            return fail("--quality can be: " + VocalSettings::qualityNames().joinIntoString(", "));
        settings.quality = (VocalSettings::Quality) index;
    }
    std::vector<Id> phrases;
    const auto list = given.values[what == "render" ? "--phrases" : "--phrase"];
    if (what == "preview" && list.isEmpty())
        return fail("Name the phrase: --phrase <id>. SonariumCli inspect <project> --summary lists them");
    if (list.isNotEmpty() && list != "all") {
        for (const auto& id : juce::StringArray::fromTokens(list, ", ", {}))
            if (id.isNotEmpty()) {
                if (now.findPhrase(id.getIntValue()) == nullptr)
                    return fail("There is no phrase with id " + id);
                phrases.push_back(id.getIntValue());
            }
    }
    const bool changed = given.has("--engine") || given.has("--seed");
    if (list.isEmpty() && ! changed)
        phrases = phrasesToRender(now, vocal);
    else if (phrases.empty())
        for (const auto& v : now.vocals)
            if (vocal == 0 || v.id == vocal)
                for (const auto& x : *v.phrases)
                    phrases.push_back(x.id);
    if (given.has("--engine"))
        for (size_t i = 0; i < now.vocals.size(); ++i) {
            const auto& v = now.vocals[i];
            if (std::any_of(phrases.begin(), phrases.end(), [&](Id id) { return findById(*v.phrases, id) != nullptr; }))
                if (const auto set = run("vocal.setTrack", makeArgs({ { "vocal", v.id }, { "engine", given.values["--engine"] } }), {}); ! set.ok())
                    return fail(set.error());
        }
    if (given.has("--seed")) {
        if (! given.values["--seed"].containsOnly("0123456789"))
            return fail("--seed needs a number");
        for (const auto id : phrases)
            run("vocal.setPhrase", makeArgs({ { "phrase", id }, { "seed", given.values["--seed"].getIntValue() } }), {});
    }

    if (what == "preview") {
        VocalRenderer renderer(now, phrases, settings);
        const auto s = waitFor([&] { return renderer.status(); });
        const auto takes = renderer.collect();
        if (s.result.failed() || takes.empty())
            return fail(s.result.getErrorMessage());
        const auto target = fileArgument(given.plain[1]);
        if (! takes.front().file.copyFileTo(target))
            return fail("Could not write " + target.getFullPathName());
        std::cout << "Wrote " << target.getFullPathName() << std::endl;
        return 0;
    }

    const auto target = given.file("--save");
    auto s = VocalRenderer::Status();
    if (! phrases.empty()) {
        VocalJob job(now, phrases, settings, target.getSiblingFile(target.getFileNameWithoutExtension() + " samples"));
        auto placed = juce::Result::ok();
        s = waitFor([&] {
            const auto status = job.status();
            if (placed.wasOk())
                placed = job.update(now, run);
            return status;
        });
        if (placed.failed())
            return fail(placed.getErrorMessage());
    }
    // Finished phrases are saved even if a later one failed
    if (const auto saved = ProjectFile::save(now, target); saved.failed())
        return fail(saved.getErrorMessage());
    std::cout << "Rendered " << s.done << " phrases (" << juce::String(s.audioSeconds, 1) << " s of new audio in " << juce::String(s.workSeconds, 1) << " s, peak memory " << gigabytes(s.peakMemory) << ")\nWrote "
              << target.getFullPathName() << std::endl;
    return s.result.failed() ? fail(s.result.getErrorMessage()) : 0;
}

int main(int argc, char** argv) {
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add(juce::String::fromUTF8(argv[i]));
    if (const auto code = Generation::runWorkerProcess(args))
        return *code;
    const auto command = args[0];
    args.remove(0);

    if (command.isEmpty() || command == "help" || command == "--help") {
        std::cout << usage;
        return 0;
    }
    if (command == "describe") {
        const Arguments given(args, {}, { "--brief" });
        juce::String text;
        if (given.error.isNotEmpty())
            return fail(given.error);
        if (! given.plain.isEmpty()) {
            if (const auto result = Describe::details(given.plain, text); result.failed())
                return fail(result.getErrorMessage());
        } else {
            text = given.has("--brief") ? Describe::brief() : juce::JSON::toString(CommandRegistry::instance().describe());
        }
        std::cout << text << std::endl;
        return 0;
    }
    if (args.isEmpty() || ! juce::StringArray { "run", "inspect", "check", "render", "vocals" }.contains(command)) {
        std::cout << usage;
        return 1;
    }
    FactoryContent::unpack();
    if (command == "run")
        return runScript(args);
    if (command == "vocals")
        return vocalCommand(args);

    const Arguments given(args, command == "inspect" ? juce::StringArray { "--pattern" } : juce::StringArray(),
                          command == "inspect" ? juce::StringArray { "--summary" } : command == "render" ? juce::StringArray { "--stems" } : juce::StringArray());
    if (given.error.isNotEmpty())
        return fail(given.error);
    Project project;
    if (const auto loaded = ProjectFile::load(fileArgument(given.plain[0]), project); loaded.failed())
        return fail(loaded.getErrorMessage());

    if (command == "inspect") {
        if (given.has("--summary")) {
            std::cout << ProjectReport::toText(ProjectReport::summary(project)) << std::endl;
        } else if (given.has("--pattern")) {
            const auto wanted = given.values["--pattern"];
            const auto found = std::find_if(project.patterns.begin(), project.patterns.end(), [&](const Pattern& p) { return p.name == wanted || juce::String(p.id) == wanted; });
            if (found == project.patterns.end())
                return fail("There is no pattern called '" + wanted + "'");
            std::cout << ProjectReport::toText(ProjectReport::notes(project, *found)) << std::endl;
        } else {
            std::cout << juce::JSON::toString(ProjectSerializer::toVar(project)) << std::endl;
        }
        return 0;
    }

    SampleLibrary library;
    PluginHost plugins; // knows what the program found when it last looked for plugins
    if (command == "check") {
        const auto report = ProjectReport::check(project, library, &plugins.offline(), plugins.notInstalled(project));
        std::cout << ProjectReport::toText(report) << std::endl;
        return (bool) report["ok"] ? 0 : 1;
    }
    if (given.plain.size() < 2)
        return fail("Name the file to write");
    juce::StringArray written;
    if (const auto result = render(project, fileArgument(given.plain[1]), given.has("--stems"), library, plugins, written); result.failed())
        return fail(result.getErrorMessage());
    for (const auto& file : written)
        std::cout << "Rendered " << file << std::endl;
    return 0;
}
