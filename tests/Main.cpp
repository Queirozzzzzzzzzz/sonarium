#include "project/FactoryContent.h"

#include <juce_events/juce_events.h>

#include <iostream>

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
    std::cout << passes << " checks passed, " << failures << " failed" << std::endl;
    return failures == 0 && passes > 0 ? 0 : 1; // an empty category is a mistake too
}
