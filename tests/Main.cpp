#include "TestSupport.h"

#include "app/Session.h"
#include "project/FactoryContent.h"

#include <juce_events/juce_events.h>

#include <iostream>
#include <windows.h>

namespace sonarium::test {
void runMessages(int milliseconds) { // JUCE offers no nested loop when modal loops are off
    for (const auto end = GetTickCount64() + (ULONGLONG) milliseconds; GetTickCount64() < end; Sleep(1))
        for (MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE);)
            DispatchMessageW(&m);
}
bool takeScreenshot(const juce::StringArray&);
void printSpeed();
bool writeIcon(const juce::String&);
} // namespace sonarium::test

/** Runs all tests, or only the categories given as arguments. */
int main(int argc, char** argv) {
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;
    if (const auto code = sonarium::PluginHost::runScanProcess(juce::StringArray(argv + 1, argc - 1)))
        return *code;
    if (const auto code = sonarium::Generation::runWorkerProcess(juce::StringArray(argv + 1, argc - 1)))
        return *code;
    struct Runner : juce::UnitTestRunner {
        void logMessage(const juce::String& message) override {
            if (! message.startsWith("Completed tests in") && ! message.startsWith("Starting tests in") && ! message.startsWith("Random seed")
                && ! message.startsWithChar('-') && ! message.startsWith("All tests completed") && message.trim().isNotEmpty())
                std::cout << message << std::endl;
        }
    } runner;
    runner.setAssertOnFailure(false);

    if (argc > 1 && juce::String(argv[1]) == "--crash") { // for the recovery test, which sets the data folder
        sonarium::Session session;
        session.run("project.set", sonarium::makeArgs({ { "title", "Killed" } }));
        session.autosave();
        TerminateProcess(GetCurrentProcess(), 3);
    }

    // Settings and recovery copies go to a folder of their own, never to the user's
    const auto data = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("SonariumTestData-" + juce::Uuid().toString());
    _wputenv_s(L"SONARIUM_DATA", data.getFullPathName().toWideCharPointer());
    // Tests delete the engine folder, so the real one is out of reach except where InstalledEngines asks for it
    sonarium::test::InstalledEngines::folder = juce::SystemStats::getEnvironmentVariable("SONARIUM_VOCALS", {});
    _wputenv_s(L"SONARIUM_VOCALS", L"");
    sonarium::FactoryContent::unpack();

    const juce::StringArray args(argv + 1, argc - 1);
    if (args.contains("--screenshot") || args[0] == "--write-icon") {
        const bool written = args[0] == "--write-icon" ? sonarium::test::writeIcon(args[1]) : sonarium::test::takeScreenshot(args);
        data.deleteRecursively();
        return written ? 0 : 1;
    }

    if (args[0] == "--speed") {
        sonarium::test::printSpeed();
        data.deleteRecursively();
        return 0;
    }

    int failures = 0, passes = 0;
    const auto collect = [&] {
        for (int i = 0; i < runner.getNumResults(); ++i) {
            failures += runner.getResult(i)->failures;
            passes += runner.getResult(i)->passes;
        }
    };
    if (argc < 2) {
        runner.runAllTests();
        collect();
    }
    for (int i = 1; i < argc; ++i) {
        runner.runTestsInCategory(argv[i]);
        collect();
    }
    data.deleteRecursively();
    std::cout << passes << " checks passed, " << failures << " failed" << std::endl;
    return failures == 0 && passes > 0 ? 0 : 1; // an empty category is a mistake too
}
