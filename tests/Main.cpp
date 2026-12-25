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
} // namespace sonarium::test

/** Runs all tests, or only the categories given as arguments. */
int main(int argc, char** argv) {
    const juce::ScopedJuceInitialiser_GUI juceInitialiser;
    struct Runner : juce::UnitTestRunner {
        void logMessage(const juce::String& message) override {
            if (! message.startsWith("Completed tests in") && ! message.startsWith("Starting tests in") && ! message.startsWith("Random seed")
                && ! message.startsWithChar('-') && ! message.startsWith("All tests completed") && message.trim().isNotEmpty())
                std::cout << message << std::endl;
        }
    } runner;
    runner.setAssertOnFailure(false);

    // Settings and recovery copies go to a folder of their own, never to the user's
    const auto data = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("SonariumTestData-" + juce::Uuid().toString());
    _wputenv_s(L"SONARIUM_DATA", data.getFullPathName().toWideCharPointer());
    sonarium::FactoryContent::unpack();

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
