#pragma once

#include "ai/CommandScript.h"
#include "app/AudioHost.h"
#include "app/ControlRecorder.h"
#include "app/Preferences.h"
#include "app/Recovery.h"
#include "app/Templates.h"
#include "app/VocalJob.h"
#include "audio/plugins/PluginHost.h"
#include "commands/Commands.h"

namespace sonarium {

/** Everything behind the user interface: the open project, playback, selection and preferences.

    Panels read from here, change the project only through `run`, and react to Listener calls.
    Contains no drawing code. Message thread only. */
class Session : private ProjectStore::Listener, private juce::ChangeListener, private juce::Timer {
public:
    struct Listener {
        virtual ~Listener() = default;
        virtual void projectChanged(const Project& /*before*/, const Project& /*now*/) {}
        /** Another project follows, in which every id means something else. */
        virtual void projectClosing() {}
        /** The current pattern, channel or mixer track, or the play mode. */
        virtual void selectionChanged() {}
        virtual void transportChanged() {}
        virtual void samplesChanged() {}
        /** Vocals began or ended to render. */
        virtual void vocalsChanged() {}
        /** Something to tell the user. */
        virtual void messagePosted(const juce::String&, bool /*isError*/) {}
    };

    Session();
    ~Session() override;

    const Project& project() const { return store.project(); }
    Preferences& preferences() { return prefs; }
    SampleLibrary& samples() { return library; }
    Engine& audioEngine() { return engine; }
    AudioHost& audio() { return host; }
    ProjectStore& projectStore() { return store; }
    PluginHost& plugins() { return pluginHost; }

    void addListener(Listener* l) { listeners.add(l); }
    void removeListener(Listener* l) { listeners.remove(l); }

    // ---- Editing ----
    /** Runs a command. Failures are shown to the user. */
    CommandResult run(const juce::String& name, const juce::var& args, const juce::String& mergeKey = {});
    /** Runs a command script (see CommandScript) as one undo step: all of it, or nothing if a command fails.
        `folder` is where relative names of audio files start. */
    CommandScript::Outcome runScript(const juce::var& script, const juce::String& undoLabel, const juce::File& folder = {});
    /** A new merge key, for the duration of one mouse drag. */
    juce::String newGesture() { return "gesture" + juce::String(++gestureCounter); }
    /** Sets anything that can be automated, by the names that automation uses. Plugin parameters are not included. */
    CommandResult setControl(Id target, const juce::String& param, float value, const juce::String& mergeKey = {});
    /** Links the next knob that moves on a MIDI device to a control. Asking again for the same one gives up. */
    void learnController(Id target, const juce::String& param);
    bool isLearningController() const { return learning.has_value(); }
    /** Takes over what was changed in plugin windows. Happens by itself a few times a second. */
    void storePluginStates(bool immediately = true);
    void undo(int steps = 1);
    void redo(int steps = 1);
    void post(const juce::String& message, bool isError = false);

    // ---- Selection ----
    Id currentPattern() const { return pattern; }
    Id currentChannel() const { return channel; }
    Id currentMixerTrack() const { return mixerTrack; }
    void selectPattern(Id);
    void selectChannel(Id);
    void selectMixerTrack(Id);

    // ---- Transport ----
    bool songMode() const { return playback.songMode; }
    void setSongMode(bool);
    bool metronome() const { return playback.metronome; }
    void setMetronome(bool);
    bool isPlaying() const { return engine.isPlaying(); }
    void togglePlay();
    void stop(); // a second stop returns to the start and silences everything
    void silence(); // stops every note and effect tail
    void seek(int tick);
    double position() const { return engine.position(); }

    bool isRecordArmed() const { return armed; }
    void setRecordArmed(bool);
    /** What to capture while armed. */
    enum class RecordSource { notes, audio, controls };
    RecordSource recordSource() const { return source; }
    void setRecordSource(RecordSource);
    bool isRecording() const { return recorder.isRecording() || recordingNotes || recordingControls; }

    void playNote(Id channelId, int key, float velocity, bool on) { engine.playNote({ channelId, key, velocity, on }); }
    void previewSample(const juce::String& path);
    void stopPreview();

    // ---- Files ----
    const juce::File& file() const { return projectFile; }
    juce::String displayName() const;
    bool hasUnsavedChanges() const { return store.isModified(); }
    void newProject(bool empty);
    juce::Result open(const juce::File&);
    juce::Result save(const juce::File&, bool withSamples = false);
    juce::Result openDemo();
    juce::Result newFromTemplate(const Templates::Template&);
    juce::Result saveTemplate(const juce::String& name);
    std::optional<Recovery::Found> findRecovery() const { return recovery.find(); }
    void restore(Recovery::Found);
    void discardRecovery() { recovery.discardAbandoned(); }
    /** Saves a recovery copy now if there is unsaved work. */
    void autosave();
    /** Where recordings go. */
    juce::File recordingFolder() const;

    // ---- Import helpers used by several panels ----
    Id addSampleChannel(const juce::String& path);
    /** Adds the notes to the current pattern that play a slicer's loop, stretched to whole beats. */
    void sliceToPattern(Id channel);
    /** Adds a slicer with this file and a pattern that plays it. */
    void sliceFile(const juce::String& path);
    /** Renders clips with their instruments and effects to a file, places it as one audio clip and mutes
        the originals. Leaves out the master track, which the new clip goes through. Works in the background. */
    void renderClips(const std::vector<Id>& clips);
    bool isRenderingClips() const { return clipRender != nullptr; }
    /** The first playlist track without clips in this range, and with this output if given; adds one if necessary. */
    Id freeTrack(int start, int length, const juce::String& nameIfNew = {}, Id mixerTrack = 0);
    juce::Result importMidi(const juce::File&);

    // ---- Vocals ----
    /** Renders phrases in the background, as the preferences say, and places their takes one after the other. */
    void renderVocals(const std::vector<Id>& phrases);
    void cancelVocals();
    /** The job that is running, or nullptr. */
    const VocalJob* vocalJob() const { return vocals.get(); }

private:
    void updateVocals();
    void addSliceNotes(Id channel);
    void finishClipRender();
    void cancelClipRender();
    void projectChanged(const Project& before, const Project& now) override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void replaceProject(Project, const juce::File&);
    void reportMissing();
    void validateSelection();
    void applyPlayback();
    void startRecording();
    void finishRecording();
    void finishControls();
    /** Makes room for a take: the older curves of this control go on before and after it. */
    void clearAutomation(Id target, const juce::String& param, int start, int end);
    void followControllers();
    void recordPitchWheel();
    void collectRecordedNotes();
    void storeRecordedNote(RecordedNote started, double endTick);
    void notifySelection() { listeners.call([](Listener& l) { l.selectionChanged(); }); }
    void notifyTransport() { listeners.call([](Listener& l) { l.transportChanged(); }); }

    Preferences prefs;
    PluginHost pluginHost;
    ProjectStore store;
    CommandDispatcher dispatcher { store };
    SampleLibrary library;
    Engine engine;
    Recorder recorder;
    AudioHost host;
    Recovery recovery;
    PlaybackSettings playback;
    juce::File projectFile;
    Id pattern = 0, channel = 0, mixerTrack = 0;
    int gestureCounter = 0;

    RecordSource source = RecordSource::notes;
    bool armed = false, recordingNotes = false, recordingControls = false;
    ControlRecorder controls;
    Id wheelChannel = 0; // which channel the pitch wheel bent last, and how far
    float wheelBend = 0.0f;
    int recordStartTick = 0, recordLatency = 0;
    juce::String recordGesture, pendingPreview;
    std::map<std::pair<Id, int>, RecordedNote> heldNotes;

    struct ClipRender;
    std::unique_ptr<ClipRender> clipRender;
    std::unique_ptr<VocalJob> vocals;

    juce::int64 autosavedRevision = 0;
    juce::uint32 lastAutosave = 0, lastPluginCheck = 0, lastPluginChange = 0;
    juce::String pluginGesture, controllerGesture;
    std::optional<std::pair<Id, juce::String>> learning;
    juce::uint32 lastController = 0;
    int pluginLatency = 0;
    juce::ListenerList<Listener> listeners;
};

} // namespace sonarium
