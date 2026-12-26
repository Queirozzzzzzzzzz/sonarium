#include "vocals/Generation.h"

#include "vocals/AudioCpp.h"

#include <thread>

#include <windows.h>
#include <psapi.h>

namespace sonarium::Generation {

using juce::String;
using juce::var;

static const String argument = "--generate";
static const char* const outcomes[] = { "done", "cancelled", "outOfMemory", "blocked", "failed" };

static var object(std::initializer_list<std::pair<const char*, var>> values) {
    auto* o = new juce::DynamicObject();
    for (const auto& [name, value] : values)
        o->setProperty(name, value);
    return var(o);
}

// ---- Between the processes ------------------------------------------------------------------

static var toVar(const GenerationJob& job) {
    juce::Array<var> requests;
    for (const auto& r : job.requests) {
        auto* options = new juce::DynamicObject();
        auto* lists = new juce::DynamicObject();
        const var optionsHolder(options), listsHolder(lists);
        for (const auto& [key, value] : r.options)
            options->setProperty(key, value);
        for (const auto& [key, list] : r.lists)
            lists->setProperty(key, var(list));
        requests.add(object({ { "target", r.target.getFullPathName() }, { "text", r.text }, { "language", r.language }, { "options", optionsHolder }, { "lists", listsHolder },
                              { "voice", r.voice == juce::File() ? String() : r.voice.getFullPathName() } }));
    }
    return object({ { "runtime", job.runtime.getFullPathName() }, { "backend", job.backend }, { "threads", job.threads }, { "model", job.model.getFullPathName() },
                    { "family", job.family }, { "task", job.task }, { "requests", requests } });
}

static GenerationJob jobFrom(const var& v) {
    GenerationJob job;
    job.runtime = juce::File(v["runtime"].toString());
    job.backend = v["backend"].toString();
    job.threads = std::clamp((int) v["threads"], 1, 64);
    job.model = juce::File(v["model"].toString());
    job.family = v["family"].toString();
    job.task = v["task"].toString();
    if (const auto* list = v["requests"].getArray())
        for (const auto& item : *list) {
            GenerationRequest r;
            r.target = juce::File(item["target"].toString());
            r.text = item["text"].toString();
            r.language = item["language"].toString();
            if (const auto* options = item["options"].getDynamicObject())
                for (const auto& p : options->getProperties())
                    r.options[p.name.toString()] = p.value.toString();
            if (const auto* lists = item["lists"].getDynamicObject())
                for (const auto& p : lists->getProperties())
                    if (const auto* values = p.value.getArray())
                        for (const auto& value : *values)
                            r.lists[p.name.toString()].add(value.toString());
            if (item["voice"].toString().isNotEmpty())
                r.voice = juce::File(item["voice"].toString());
            job.requests.push_back(std::move(r));
        }
    return job;
}

bool isFinished(const juce::File& target) { return target.withFileExtension("json").existsAsFile() && target.existsAsFile(); }

std::optional<GenerationInfo> readInfo(const juce::File& target) {
    if (! isFinished(target))
        return {};
    const auto v = juce::JSON::parse(target.withFileExtension("json"));
    if (v.getDynamicObject() == nullptr)
        return {};
    GenerationInfo info;
    info.workSeconds = v["workSeconds"];
    if (const auto* list = v["words"].getArray())
        for (const auto& w : *list)
            info.words.push_back({ w[0].toString(), w[1], w[2] });
    return info;
}

// ---- The second process ---------------------------------------------------------------------

std::optional<int> runWorkerProcess(const juce::StringArray& arguments) {
    const int at = arguments.indexOf(argument);
    if (at < 0 || at + 2 >= arguments.size())
        return {};
    const juce::File jobFile(arguments[at + 1].unquoted());
    // Playback and everything else come first, and nothing is left running when the program that asked is gone
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    // Without this, Windows saves power by moving such a process to the slow cores, where it takes twice as long
    PROCESS_POWER_THROTTLING_STATE power { PROCESS_POWER_THROTTLING_CURRENT_VERSION, PROCESS_POWER_THROTTLING_EXECUTION_SPEED, 0 };
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &power, sizeof(power));
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    if (const auto parent = OpenProcess(SYNCHRONIZE, FALSE, (DWORD) arguments[at + 2].getLargeIntValue()))
        std::thread([parent] {
            WaitForSingleObject(parent, INFINITE);
            TerminateProcess(GetCurrentProcess(), 9);
        }).detach();

    const auto job = jobFrom(juce::JSON::parse(jobFile));
    double loadSeconds = 0.0;
    const auto finish = [&](Outcome outcome, const String& message) {
        PROCESS_MEMORY_COUNTERS memory {};
        GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory));
        const juce::TemporaryFile result(jobFile.withFileExtension("result")); // never seen half written
        result.getFile().replaceWithText(juce::JSON::toString(object({ { "outcome", outcomes[(int) outcome] }, { "message", message }, { "loadSeconds", loadSeconds }, { "peakMemory", (juce::int64) memory.PeakWorkingSetSize } })));
        result.overwriteTargetFileWithTemporary();
        // Straight out: the clean-up of graphics drivers can hang or crash, and the files are complete
        TerminateProcess(GetCurrentProcess(), outcome == Outcome::done ? 0 : 1);
        return 1;
    };
    AudioCpp library;
    const auto started = juce::Time::getMillisecondCounterHiRes();
    try {
        if (const auto failed = library.open(job))
            return finish(failed->outcome, failed->message);
        loadSeconds = (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0;
        for (const auto& r : job.requests)
            if (const auto failed = library.run(r))
                return finish(failed->outcome, failed->message);
    } catch (const std::bad_alloc&) {
        return finish(Outcome::outOfMemory, "not enough memory");
    } catch (const std::exception& e) {
        return finish(Outcome::failed, e.what());
    }
    return finish(Outcome::done, {});
}

// ---- The program that asks ------------------------------------------------------------------

Result run(const GenerationJob& job, const std::function<void(int)>& finished, const std::function<bool()>& cancelled) {
    const juce::TemporaryFile jobFile(".json");
    const auto resultFile = jobFile.getFile().withFileExtension("result");
    const juce::ScopeGuard cleanUp { [&] { resultFile.deleteFile(); } };
    if (! jobFile.getFile().replaceWithText(juce::JSON::toString(toVar(job))))
        return { Outcome::failed, "Could not write temporary files" };

    juce::ChildProcess process;
    const auto program = juce::File::getSpecialLocation(juce::File::currentExecutableFile).getFullPathName();
    if (! process.start(juce::StringArray { program, argument, jobFile.getFile().getFullPathName(), String((juce::int64) GetCurrentProcessId()) }, 0))
        return { Outcome::blocked, "Could not start the second process. Windows or a virus scanner may be blocking it" };

    std::vector<bool> told(job.requests.size());
    const auto look = [&] {
        for (size_t i = 0; i < told.size(); ++i)
            if (! told[i] && isFinished(job.requests[i].target)) {
                told[i] = true;
                finished((int) i);
            }
    };
    while (process.isRunning()) {
        if (cancelled()) {
            process.kill();
            process.waitForProcessToFinish(5000);
            return { Outcome::cancelled, "Cancelled" };
        }
        look();
        juce::Thread::sleep(40);
    }
    look();

    Result result;
    const auto v = juce::JSON::parse(resultFile);
    result.loadSeconds = v["loadSeconds"];
    result.peakMemory = (juce::int64) v["peakMemory"];
    const auto detail = v["message"].toString();
    int outcome = (int) Outcome::failed;
    for (int i = 0; i < 5; ++i)
        if (v["outcome"].toString() == outcomes[i])
            outcome = i;
    result.outcome = (Outcome) outcome;
    if (v.getDynamicObject() == nullptr)
        result.message = "The engine stopped unexpectedly (code " + String::toHexString((int) process.getExitCode()) + ")";
    else if (result.outcome == Outcome::outOfMemory)
        result.message = "There was not enough memory (" + detail + ")";
    else if (result.outcome == Outcome::blocked)
        result.message = "Windows does not allow the engine to run (" + detail + ")";
    else if (result.outcome != Outcome::done)
        result.message = "The engine reported: " + detail;
    else if (std::find(told.begin(), told.end(), false) != told.end())
        result = { Outcome::failed, "The engine left files out" };
    return result;
}

} // namespace sonarium::Generation
