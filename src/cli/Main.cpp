#include "ai/CommandScript.h"
#include "audio/AudioExport.h"
#include "audio/plugins/PluginHost.h"
#include "project/FactoryContent.h"
#include "project/ProjectFile.h"
#include "project/ProjectSerializer.h"

#include <iostream>

using namespace sonarium;

static const char* const usage = R"(SonariumCli: create, inspect and render projects without the user interface.

  SonariumCli describe
      Prints every command and device as JSON (for AI agents and tools).
  SonariumCli run <script.json> [--project <in.sonarium>] [--save <out.sonarium>] [--render <out.wav>]
      Applies a command script to a project, or to an empty one.
  SonariumCli inspect <project.sonarium>
      Prints a project as JSON.
  SonariumCli render <project.sonarium> <out.wav|flac|mp3> [--stems]
      Renders the arrangement.
)";

static int fail(const juce::String& message) {
    std::cerr << "Error: " << message << std::endl;
    return 1;
}

static juce::File fileArgument(const juce::String& path) { return juce::File::getCurrentWorkingDirectory().getChildFile(path.unquoted()); }

static juce::Result render(const Project& project, const juce::File& target, bool stems) {
    using Format = ExportOptions::Format;
    ExportOptions options;
    options.stems = stems;
    options.format = target.hasFileExtension("flac") ? Format::flac24 : target.hasFileExtension("mp3") ? Format::mp3 : Format::wav24;
    SampleLibrary library;
    PluginHost plugins; // knows what the program found when it last looked for plugins
    for (const auto& name : plugins.notInstalled(project))
        std::cerr << "Warning: the plugin " << name << " is not installed and stays silent" << std::endl;
    AudioExport exporter(project, options, target, library, &plugins.offline());
    if (const auto result = exporter.run(nullptr); result.failed())
        return result;
    for (const auto& file : exporter.files())
        std::cout << "Rendered " << file.getFullPathName() << std::endl;
    return juce::Result::ok();
}

int main(int argc, char** argv) {
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add(juce::String::fromUTF8(argv[i]));
    const auto option = [&](const char* name) {
        const int index = args.indexOf(name);
        return index >= 0 && index + 1 < args.size() ? args[index + 1] : juce::String();
    };
    const auto command = args[0];

    if (command == "describe") {
        std::cout << juce::JSON::toString(CommandRegistry::instance().describe()) << std::endl;
        return 0;
    }
    if (args.size() < 2) {
        std::cout << usage;
        return command.isEmpty() || command == "help" ? 0 : 1;
    }
    FactoryContent::unpack();

    if (command == "run") {
        ProjectStore store;
        auto project = createEmptyProject();
        if (option("--project").isNotEmpty())
            if (const auto loaded = ProjectFile::load(fileArgument(option("--project")), project); loaded.failed())
                return fail(loaded.getErrorMessage());
        store.reset(std::move(project));

        juce::var script;
        if (const auto parsed = juce::JSON::parse(fileArgument(args[1]).loadFileAsString(), script); parsed.failed())
            return fail("The script is not valid JSON: " + parsed.getErrorMessage());
        const auto outcome = CommandScript::run(store, script, "Script");
        if (outcome.status.failed())
            return fail(outcome.status.getErrorMessage());
        std::cout << "Applied " << outcome.executed << " commands" << std::endl;
        if (option("--save").isNotEmpty())
            if (const auto saved = ProjectFile::save(store.project(), fileArgument(option("--save"))); saved.failed())
                return fail(saved.getErrorMessage());
        if (option("--render").isNotEmpty())
            if (const auto rendered = render(store.project(), fileArgument(option("--render")), false); rendered.failed())
                return fail(rendered.getErrorMessage());
        return 0;
    }

    Project project;
    if (command == "inspect" || command == "render") {
        if (const auto loaded = ProjectFile::load(fileArgument(args[1]), project); loaded.failed())
            return fail(loaded.getErrorMessage());
        if (command == "inspect") {
            std::cout << juce::JSON::toString(ProjectSerializer::toVar(project)) << std::endl;
            return 0;
        }
        if (args.size() < 3)
            return fail("Name the audio file to write");
        const auto result = render(project, fileArgument(args[2]), args.contains("--stems"));
        return result.wasOk() ? 0 : fail(result.getErrorMessage());
    }
    std::cout << usage;
    return 1;
}
