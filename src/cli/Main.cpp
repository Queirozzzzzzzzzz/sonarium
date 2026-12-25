#include "ai/Describe.h"
#include "ai/ProjectReport.h"
#include "app/Session.h"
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

int main(int argc, char** argv) {
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add(juce::String::fromUTF8(argv[i]));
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
    if (args.isEmpty() || ! juce::StringArray { "run", "inspect", "check", "render" }.contains(command)) {
        std::cout << usage;
        return 1;
    }
    FactoryContent::unpack();
    if (command == "run")
        return runScript(args);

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
