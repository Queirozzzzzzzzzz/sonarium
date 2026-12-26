#include "TestSupport.h"

#include "project/Presets.h"
#include "project/ProjectFile.h"
#include "project/ProjectSerializer.h"
#include "audio/OfflineRenderer.h"
#include "modules/playlist/ClipSettings.h"
#include "ui/components/TapTempo.h"
#include "ui/layouts/MainWindow.h"

using namespace sonarium;

/** The real main window with simulated mouse input, checked against the project. */
struct UiTests : juce::UnitTest {
    UiTests() : UnitTest("User interface", "Ui") {}

    struct App {
        AeroLookAndFeel look;
        std::unique_ptr<Session> session;
        std::unique_ptr<MainWindow> window;

        App() {
            juce::LookAndFeel::setDefaultLookAndFeel(&look);
            look.setTheme(Theme::create(false, true, 200));
            session = std::make_unique<Session>();
            window = std::make_unique<MainWindow>(*session, look, false);
            window->setBounds(0, 0, 1536, 820);
        }
        ~App() {
            window.reset();
            session.reset();
            juce::LookAndFeel::setDefaultLookAndFeel(nullptr);
        }
        MainComponent& main() { return window->contents(); }
        const Project& project() const { return session->project(); }
        /** Shows one panel and hides the others, so nothing covers it. */
        void showOnly(PanelType type) {
            for (auto t : { PanelType::channelRack, PanelType::pianoRoll, PanelType::playlist, PanelType::mixer, PanelType::vocals })
                main().setPanelVisible(t, t == type);
            main().showPanel(type);
            main().runFrame();
        }
    };

    static juce::Component* findVisible(juce::Component& root, const juce::String& id) {
        for (auto* c : root.getChildren()) {
            if (! c->isVisible())
                continue;
            if (c->getComponentID() == id)
                return c;
            if (auto* inside = findVisible(*c, id))
                return inside;
        }
        return nullptr;
    }

    using Point = juce::Point<float>;
    static constexpr auto left = juce::ModifierKeys::leftButtonModifier, right = juce::ModifierKeys::rightButtonModifier;

    static juce::MouseEvent event(juce::Component& c, Point at, Point down, int modifiers, int clicks = 1) {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), at, modifiers, 0.5f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, down, now, clicks, at != down };
    }
    /** Presses, moves through the given points and releases. Fails if something covers the component. */
    void drag(App& app, const juce::String& id, std::vector<Point> path, int modifiers = left) {
        auto* c = findVisible(*app.window, id);
        expect(c != nullptr, "missing component " + id);
        if (c == nullptr)
            return;
        const auto inWindow = app.main().getLocalPoint(c, path.front());
        auto* top = app.main().getComponentAt(inWindow);
        expect(top == c, id + " is covered at " + path.front().toString() + " by " + (top != nullptr ? top->getName() + top->getComponentID() : juce::String("nothing")));
        juce::Component::SafePointer<juce::Component> alive(c);
        c->mouseDown(event(*c, path.front(), path.front(), modifiers));
        for (size_t i = 1; i < path.size() && alive != nullptr; ++i)
            c->mouseDrag(event(*c, path[i], path.front(), modifiers));
        if (alive != nullptr)
            c->mouseUp(event(*c, path.back(), path.front(), modifiers));
    }
    void click(App& app, const juce::String& id, Point at, int modifiers = left) { drag(app, id, { at }, modifiers); }

    /** A vocal track with two phrases; the first one begins with the song. */
    static Id addVocals(App& app) {
        const auto vocal = app.session->run("vocal.addTrack", makeArgs({})).id();
        const auto line = [](int bar, const char* text, const char* melody) { return makeArgs({ { "bar", bar }, { "text", text }, { "notes", melody } }); };
        app.session->run("vocal.write", makeArgs({ { "vocal", vocal }, { "phrases", juce::Array<juce::var> { line(1, "Pha-raoh's le-ga-cy", "A4:4 Bb4 A4 G4 F4"), line(3, "gold in my veins", "A4:4 G4 F4 D4:8") } } }));
        return vocal;
    }
    static const NoteList& notes(App& app) { return app.project().findPattern(app.session->currentPattern())->notesFor(app.session->currentChannel()); }

    /** Random clicks, drags and keys in all panels. What a menu offers is left out, as some of it opens Windows dialogs. */
    void randomInput(int seed, int steps) {
        App app;
        auto& s = *app.session;
        juce::Random random(seed);
        const auto below = [&](int n) { return random.nextInt(juce::jmax(1, n)); };
        s.openDemo();
        addVocals(app);
        s.audioEngine().prepare(48000.0);
        juce::AudioBuffer<float> out(2, 512);
        const int commands[] = { app::undo, app::undo, app::redo, app::cut, app::copy, app::paste, app::paste, app::duplicate, app::remove, app::selectAll, app::quantize, app::playPause, app::stop, app::toggleMode,
                                 app::loop, app::rewind, app::addPattern, app::duplicatePattern, app::nextPattern, app::previousPattern, app::removePattern, app::addTrack, app::addMixerTrack, app::addAutomation, app::closePanel };
        const PanelType types[] = { PanelType::channelRack, PanelType::pianoRoll, PanelType::playlist, PanelType::mixer, PanelType::vocals };
        const int modifiers[] = { left, left, left, left, right, left | juce::ModifierKeys::shiftModifier, left | juce::ModifierKeys::ctrlModifier, left | juce::ModifierKeys::altModifier, juce::ModifierKeys::middleButtonModifier };
        PanelType front = types[2];
        std::set<juce::String> done;
        for (int step = 0; step < steps; ++step) {
            const auto context = "seed " + juce::String(seed) + ", step " + juce::String(step);
            const int kind = below(100);
            if (kind < 8 || step == 0) {
                app.showOnly(front = types[below((int) std::size(types))]);
            } else if (kind < 25) {
                app.main().perform(commands[below((int) std::size(commands))]);
            } else if (kind < 28) {
                const auto& channels = app.project().channels;
                const auto& effects = app.project().mixer[(size_t) below((int) app.project().mixer.size())].effects;
                if (const Id device = ! effects.empty() && random.nextBool() ? effects[(size_t) below((int) effects.size())].id : channels.empty() ? 0 : channels[(size_t) below((int) channels.size())].instrument.id; device != 0)
                    app.main().editDevice(device);
            } else if (kind == 28 && below(6) == 0) {
                random.nextBool() ? s.newProject(random.nextBool()) : (void) s.openDemo();
                addVocals(app);
            } else {
                const juce::Point<int> from(below(app.main().getWidth()), 100 + below(app.main().getHeight() - 100));
                auto* c = app.main().getComponentAt(from);
                const bool inPanel = c != nullptr && c->findParentComponentOfClass<Panel>() != nullptr;
                const bool opensFiles = c != nullptr && dynamic_cast<juce::Button*>(c) != nullptr && ! app.main().windowFor(front)->isParentOf(c);
                if (inPanel && ! opensFiles && c->isEnabled()) {
                    const auto down = c->getLocalPoint(&app.main(), from.toFloat());
                    const int mods = modifiers[below((int) std::size(modifiers))], clicks = below(8) == 0 ? 2 : 1;
                    juce::Component::SafePointer<juce::Component> alive(c);
                    c->mouseMove(event(*c, down, down, 0));
                    c->mouseDown(event(*c, down, down, mods, clicks));
                    auto at = down;
                    for (int i = below(5); --i >= 0 && alive != nullptr;) {
                        at += { (random.nextFloat() - 0.5f) * 300.0f, (random.nextFloat() - 0.5f) * 160.0f };
                        c->mouseDrag(event(*c, at, down, mods));
                        if (below(12) == 0)
                            app.main().perform(app::undo); // in the middle of it
                    }
                    if (alive != nullptr)
                        c->mouseUp(event(*c, at, down, mods, clicks));
                    if (alive != nullptr && clicks == 2)
                        c->mouseDoubleClick(event(*c, down, down, mods, clicks));
                }
            }
            done.insert(s.projectStore().undoLabel());
            juce::PopupMenu::dismissAllActiveMenus();
            juce::ModalComponentManager::getInstance()->cancelAllModalComponents();
            s.audioEngine().process(out.getArrayOfWritePointers(), 2, 512);
            app.main().runFrame();
            if (step % 10 == 0) {
                test::runMessages(1);
                app.window->createComponentSnapshot(app.window->getLocalBounds(), false, 0.5f);
                Project again;
                const auto read = ProjectSerializer::fromVar(ProjectSerializer::toVar(app.project()), again);
                expect(read.wasOk() && again == app.project(), context + ": the project is sound");
                expect(! s.projectStore().inTransaction(), context + ": every edit is complete");
                expect(s.audioEngine().invalidBlocks() == 0, context + ": the sound is valid");
            }
        }
        expect((int) done.size() > 8, "many kinds of edits were made: " + juce::String((int) done.size()));
        if (juce::SystemStats::getEnvironmentVariable("SONARIUM_MONKEY", {}).isNotEmpty())
            for (const auto& d : done)
                logMessage(d);
        while (s.projectStore().undoLabel().isNotEmpty())
            s.undo(50);
        app.main().runFrame();
        test::runMessages(20);
    }

    void runTest() override {
        beginTest("Step grid");
        {
            App app;
            app.showOnly(PanelType::channelRack);
            const auto channel = app.project().channels.front().id;
            const auto grid = "steps" + juce::String(channel);
            const float width = (float) findVisible(*app.window, grid)->getWidth() / 16.0f;
            const auto count = [&] { return (int) app.project().patterns.front().notesFor(channel).size(); };
            click(app, grid, { 10.0f, 12.0f });
            expectEquals(count(), 1);
            expectEquals(app.session->currentChannel(), channel);
            click(app, grid, { 10.0f, 12.0f });
            expectEquals(count(), 0, "a second click removes the step");
            drag(app, grid, { { 10.0f, 12.0f }, { width * 2.0f, 12.0f }, { width * 4.0f, 12.0f }, { width * 6.0f, 12.0f } });
            expect(count() >= 3, "dragging paints steps");
            app.session->undo();
            expectEquals(count(), 0, "one stroke is one undo step");
        }

        beginTest("Piano roll");
        {
            App app;
            app.main().perform(app::newEmptyProject);
            app.main().perform(app::addSynth);
            app.showOnly(PanelType::pianoRoll);
            app.main().windowFor(PanelType::pianoRoll)->setSnap(PanelWindow::Snap::maximised);
            app.main().runFrame();
            click(app, "pianoGrid", { 200.0f, 200.0f });
            expectEquals((int) notes(app).size(), 1);
            const auto first = notes(app).front();
            drag(app, "pianoGrid", { { 205.0f, 200.0f }, { 260.0f, 200.0f }, { 400.0f, 170.0f } });
            const auto moved = notes(app).front();
            expect(moved.start > first.start && moved.key > first.key && moved.length == first.length && moved.id == first.id);
            app.session->undo();
            expect(notes(app).front().start == first.start && notes(app).front().key == first.key, "a drag is one undo step");
            click(app, "pianoGrid", { 500.0f, 300.0f });
            expectEquals((int) notes(app).size(), 2);
            drag(app, "pianoVelocities", { { 0.0f, 40.0f }, { 900.0f, 40.0f } });
            const float softer = notes(app).back().velocity;
            drag(app, "pianoVelocities", { { 0.0f, 10.0f }, { 900.0f, 10.0f } });
            expectGreaterThan(notes(app).back().velocity, softer);
            app.main().perform(app::selectAll);
            click(app, "pianoGrid", { 205.0f, 200.0f }, right);
            expectEquals((int) notes(app).size(), 1, "the right button deletes");
        }

        beginTest("The piano roll shows and sets the scale of the song");
        {
            App app;
            app.showOnly(PanelType::pianoRoll);
            const auto box = [&](const char* id) { return dynamic_cast<juce::ComboBox*>(findVisible(*app.window, id)); };
            auto *scale = box("pianoScale"), *root = box("pianoScaleRoot");
            expect(scale != nullptr && root != nullptr);
            if (scale != nullptr && root != nullptr) {
                expectEquals(scale->getSelectedId(), 1, "off at first");
                app.session->run("project.set", makeArgs({ { "key", "D" }, { "scale", "Phrygian dominant" } }));
                expect(scale->getText() == "Phrygian dominant" && root->getText() == "D");
                scale->setSelectedId(3, juce::sendNotificationSync);
                expect(app.project().scale == "Minor" && app.project().key == 2);
                app.session->undo();
                expect(scale->getText() == "Phrygian dominant" && app.project().scale == "Phrygian dominant");
                scale->setSelectedId(1, juce::sendNotificationSync);
                expect(app.project().scale.isEmpty() && scale->getSelectedId() == 1);
            }
        }

        beginTest("Playlist");
        {
            App app;
            app.main().perform(app::newEmptyProject);
            app.showOnly(PanelType::playlist);
            app.main().windowFor(PanelType::playlist)->setSnap(PanelWindow::Snap::maximised);
            app.main().runFrame();
            const auto& clips = [&]() -> const auto& { return *app.project().clips; };
            click(app, "playlistGrid", { 300.0f, 60.0f });
            expectEquals((int) clips().size(), 1);
            const auto first = clips().front();
            drag(app, "playlistGrid", { { 310.0f, 60.0f }, { 360.0f, 60.0f }, { 420.0f, 100.0f } });
            expect(clips().front().start > first.start && clips().front().track != first.track);
            app.session->undo();
            expect(clips().front().start == first.start && clips().front().track == first.track);
            click(app, "playlistGrid", { 310.0f, 60.0f }, right);
            expectEquals((int) clips().size(), 0);
        }

        beginTest("Playlist tracks are reordered by dragging their names");
        {
            App app;
            app.showOnly(PanelType::playlist);
            const auto first = app.project().tracks[0].id, second = app.project().tracks[1].id;
            const auto* tracks = findVisible(*app.window, "playlistTracks");
            const auto* grid = findVisible(*app.window, "playlistGrid");
            expect(tracks != nullptr && grid != nullptr);
            drag(app, "playlistTracks", { { 20.0f, 10.0f }, { 20.0f, 60.0f }, { 20.0f, 130.0f } });
            expect(app.project().tracks[0].id == second && app.project().tracks[0].id != first);
            app.session->undo();
            drag(app, "playlistTracks", { { 20.0f, 10.0f }, { 20.0f, 13.0f } });
            expect(app.project().tracks[0].id == first, "a click moves nothing");
        }

        beginTest("Audio clips: fades, settings and speed");
        {
            App app;
            app.main().perform(app::newEmptyProject);
            const auto sample = app.session->run("sample.add", makeArgs({ { "path", app.project().samples.empty() ? juce::String("factory:Drums/Kick Deep.wav") : app.project().samples.front().path } })).id();
            const auto track = app.project().tracks.front().id;
            const auto clip = (Id) (int) app.session->run("clips.add", makeArgs({ { "clips", juce::Array<juce::var> { makeArgs({ { "kind", "audio" }, { "source", sample }, { "track", track }, { "start", 0 }, { "length", 7680 } }) } } })).output["ids"][0];
            const auto now = [&] { return *app.project().findClip(clip); };
            app.showOnly(PanelType::playlist);
            app.main().windowFor(PanelType::playlist)->setSnap(PanelWindow::Snap::maximised);
            app.main().runFrame();
            drag(app, "playlistGrid", { { 5.0f, 18.0f }, { 30.0f, 18.0f }, { 60.0f, 18.0f } });
            expect(now().fadeIn > 0 && now().start == 0 && now().length == 7680, "dragging the handle makes a fade");
            app.session->undo();
            expectEquals(now().fadeIn, 0);

            // The settings window, placed in the main window here
            auto settings = createClipSettings(*app.session, clip);
            app.main().addAndMakeVisible(*settings);
            settings->setTopLeftPosition(600, 300);
            const auto toggle = [&](const char* id, bool on) {
                auto* button = dynamic_cast<juce::ToggleButton*>(findVisible(*settings, id));
                expect(button != nullptr, id);
                if (button != nullptr)
                    button->setToggleState(on, juce::sendNotificationSync);
            };
            drag(app, "clipPitch", { { 20.0f, 20.0f }, { 20.0f, 0.0f }, { 20.0f, -20.0f } });
            expectGreaterThan(now().pitch, 0.0f);
            drag(app, "clipSpeed", { { 20.0f, 20.0f }, { 20.0f, 0.0f }, { 20.0f, -20.0f } });
            const auto faster = now();
            expect(faster.speed > 1.01);
            expectWithinAbsoluteError((double) faster.length, 7680.0 / faster.speed, 1.0, "the clip holds the same audio");
            app.session->undo();
            expect(now().length == 7680 && now().speed == 1.0, "one gesture is one undo step");
            toggle("clipReverse", true);
            expect(now().reverse);
            toggle("clipKeepPitch", false);
            expect(! now().keepPitch);
            toggle("clipFollow", true);
            expect(now().tempo > 0.0 && findVisible(*settings, "clipTempo") != nullptr);
            toggle("clipFollow", false);
            expect(now().tempo == 0.0 && findVisible(*settings, "clipTempo") == nullptr);
            app.session->run("clips.remove", makeArgs({ { "ids", juce::Array<juce::var> { (int) clip } } }));
            app.main().runFrame(); // the window copes with its clip going away
        }

        beginTest("Sampler: dragging the markers over the waveform");
        {
            App app;
            app.main().perform(app::newEmptyProject);
            const auto channel = app.session->run("channel.add", makeArgs({ { "instrument", "sampler" }, { "sample", "factory:Melodic/Choir Air C5.wav" } })).id();
            const auto device = app.project().findChannel(channel)->instrument.id;
            const auto value = [&](int param) { return app.project().findDevice(device)->params[(size_t) param]; };
            app.session->samples().getNow("factory:Melodic/Choir Air C5.wav");
            app.main().editDevice(device);
            app.main().runFrame();
            auto* display = findVisible(*app.window, "deviceDisplay");
            const float width = (float) display->getWidth() - 10.0f;
            drag(app, "deviceDisplay", { { 5.0f + width, 40.0f }, { 5.0f + width * 0.9f, 40.0f }, { 5.0f + width * 0.8f, 40.0f } });
            expectWithinAbsoluteError(value(sampler::end), 0.8f, 0.01f);
            drag(app, "deviceDisplay", { { 5.0f, 40.0f }, { 5.0f + width * 0.1f, 40.0f }, { 5.0f + width * 0.95f, 40.0f } });
            expect(value(sampler::start) > 0.7f && value(sampler::start) < value(sampler::end), "the start stays before the end");
            app.session->undo();
            expect(value(sampler::start) == 0.0f && value(sampler::end) < 0.9f, "one drag is one step");
            app.session->run("device.set", makeArgs({ { "device", device }, { "params", makeArgs({ { "loop", 1 } }) } }));
            drag(app, "deviceDisplay", { { 5.0f + width * 0.5f, 40.0f }, { 5.0f + width * 0.3f, 40.0f } });
            expectWithinAbsoluteError(value(sampler::loopStart), 0.3f, 0.01f);
        }

        beginTest("Stepping through presets shows their names and is one undo step");
        {
            App app;
            app.main().perform(app::newEmptyProject);
            const auto channel = app.session->run("channel.add", makeArgs({ { "instrument", "synth" } })).id();
            const auto device = app.project().findChannel(channel)->instrument.id;
            const auto original = app.project().findDevice(device)->params;
            app.main().editDevice(device);
            app.main().runFrame();
            const auto name = [&] { return dynamic_cast<juce::Button*>(findVisible(*app.window, "presets"))->getButtonText(); };
            expectEquals(name(), juce::String("Presets"), "none in use yet");
            const auto all = Presets::list("synth");
            for (size_t i = 0; i < 3; ++i) {
                click(app, "nextPreset", { 5.0f, 5.0f });
                expectEquals(name(), all[i].name);
            }
            app.session->run("device.set", makeArgs({ { "device", device }, { "params", makeArgs({ { "cutoff", 1234 } }) } }));
            expectEquals(name(), juce::String("Presets"), "changed by hand");
            click(app, "nextPreset", { 5.0f, 5.0f });
            expectEquals(name(), all[3].name, "goes on from the last one");
            app.session->undo(3);
            expect(app.project().findDevice(device)->params == original);
        }

        beginTest("Mixer");
        {
            App app;
            app.showOnly(PanelType::mixer);
            const auto track = app.project().mixer[1].id;
            const auto volume = [&] { return app.project().findMixerTrack(track)->volume; };
            const float before = volume();
            auto* fader = findVisible(*app.window, "trackVolume" + juce::String(track));
            expect(fader != nullptr);
            const Point middle = fader->getLocalBounds().getCentre().toFloat();
            drag(app, "trackVolume" + juce::String(track), { middle, middle.translated(0.0f, 15.0f), middle.translated(0.0f, 40.0f) });
            expect(volume() < before);
            app.session->undo();
            expectEquals(volume(), before, "a fader move is one undo step");
            drag(app, "trackPan" + juce::String(track), { { 12.0f, 12.0f }, { 12.0f, -10.0f }, { 12.0f, -30.0f } });
            expect(app.project().findMixerTrack(track)->pan > 0.0f);
            click(app, "trackMute" + juce::String(track), { 9.0f, 9.0f });
            expect(app.project().findMixerTrack(track)->mute);
        }

        beginTest("The whole workflow: load, compose, arrange, play, mix, save, reopen");
        {
            App app;
            const test::TemporaryFolder folder;
            auto& session = *app.session;
            app.main().perform(app::newEmptyProject);
            // Instruments
            const auto kick = session.addSampleChannel("factory:Drums/Kick Deep.wav");
            app.main().perform(app::addSynth);
            const auto synth = session.currentChannel();
            expect(kick != 0 && synth != 0 && kick != synth);
            // A beat
            app.showOnly(PanelType::channelRack);
            auto* grid = findVisible(*app.window, "steps" + juce::String(kick));
            expect(grid != nullptr);
            const float step = 28.0f < (float) grid->getWidth() / 16.0f ? 28.0f : (float) (grid->getWidth() / 16);
            for (int i = 0; i < 16; i += 4)
                click(app, "steps" + juce::String(kick), { step * ((float) i + 0.5f), 12.0f });
            const auto pattern = session.currentPattern();
            expectEquals((int) app.project().findPattern(pattern)->notesFor(kick).size(), 4);
            // A melody
            session.selectChannel(synth);
            app.showOnly(PanelType::pianoRoll);
            for (int i = 0; i < 3; ++i)
                click(app, "pianoGrid", { 40.0f + 70.0f * (float) i, 100.0f + 20.0f * (float) i });
            expectEquals((int) app.project().findPattern(pattern)->notesFor(synth).size(), 3);
            // The song
            app.showOnly(PanelType::playlist);
            click(app, "playlistGrid", { 5.0f, 20.0f });
            click(app, "playlistGrid", { 205.0f, 20.0f });
            expectEquals((int) app.project().clips->size(), 2);
            // The mix
            app.showOnly(PanelType::mixer);
            const auto master = app.project().master().id;
            drag(app, "trackVolume" + juce::String(master), { { 15.0f, 60.0f }, { 15.0f, 80.0f } });
            const float level = app.project().master().volume;

            // Playback, driven by hand as an audio device would
            session.setSongMode(true);
            auto& engine = session.audioEngine();
            engine.prepare(48000.0);
            for (const auto& s : app.project().samples)
                session.samples().getNow(s.path);
            engine.refresh();
            session.togglePlay();
            expect(session.isPlaying());
            juce::AudioBuffer<float> out(2, 512);
            float peak = 0.0f;
            for (int i = 0; i < 100; ++i) {
                float* channels[] = { out.getWritePointer(0), out.getWritePointer(1) };
                engine.process(channels, 2, 512);
                peak = juce::jmax(peak, out.getMagnitude(0, 512));
            }
            expectGreaterThan(peak, 0.05f);
            expectGreaterThan(session.position(), 100.0);
            app.main().runFrame();
            session.stop();

            // Save, start another project, reopen
            const auto file = folder.file("Song.sonarium");
            expect(session.save(file).wasOk());
            expect(! session.hasUnsavedChanges());
            const auto saved = ProjectSerializer::toJson(app.project());
            app.main().perform(app::newProject);
            expect(ProjectSerializer::toJson(app.project()) != saved);
            app.main().openProjectFile(file);
            expect(ProjectSerializer::toJson(app.project()) == saved, "reopening gives the same project");
            expectEquals(app.project().master().volume, level);
            RenderOptions options;
            OfflineRenderer renderer(app.project(), options, session.samples());
            expectGreaterThan(renderer.renderToBuffer().getMagnitude(0, 44100), 0.05f);
        }

        beginTest("A right click on a button opens its menu and does not press it");
        {
            App app;
            juce::Component holder;
            ToolButton button("Test", Icon::plus, "Test");
            holder.addAndMakeVisible(button);
            button.setBounds(0, 0, 40, 20);
            int presses = 0, menus = 0;
            button.onClick = [&] { ++presses; };
            const auto click = [&](int modifiers) {
                auto& b = static_cast<juce::Component&>(button);
                b.mouseEnter(event(b, { 5.0f, 5.0f }, { 5.0f, 5.0f }, 0));
                b.mouseDown(event(b, { 5.0f, 5.0f }, { 5.0f, 5.0f }, modifiers));
                b.mouseDrag(event(b, { 6.0f, 5.0f }, { 5.0f, 5.0f }, modifiers));
                b.mouseUp(event(b, { 6.0f, 5.0f }, { 5.0f, 5.0f }, modifiers));
            };
            click(right); // without a menu nothing happens
            button.onMenu = [&] { ++menus; };
            click(right);
            expect(presses == 0 && menus == 1);
        }

        beginTest("Tapping finds the tempo");
        {
            TapCounter counter;
            std::optional<double> bpm;
            for (int i = 0; i < 8; ++i)
                bpm = counter.tap(i * 0.5 + (i % 2) * 0.01);
            expectWithinAbsoluteError(bpm.value_or(0.0), 120.0, 1.0);
            expect(! counter.tap(100.0) && ! counter.tap(100.4), "a pause starts again");
            expectWithinAbsoluteError(counter.tap(100.8).value_or(0.0), 150.0, 0.1);
        }

        beginTest("The top bar never overlaps itself");
        {
            App app;
            for (int width = 1120; width <= 1920; width += 10) {
                app.window->setBounds(0, 0, width, 700);
                for (auto* bar : app.main().getChildren()) {
                    if (dynamic_cast<TopBar*>(bar) == nullptr)
                        continue;
                    const auto& children = bar->getChildren();
                    for (int a = 0; a < children.size(); ++a)
                        for (int b = a + 1; b < children.size(); ++b)
                            if (children[a]->isVisible() && children[b]->isVisible() && (children[a]->getBounds().intersects(children[b]->getBounds()) || ! bar->getLocalBounds().contains(children[a]->getBounds())))
                                expect(false, "overlap at width " + juce::String(width) + ": " + children[a]->getBounds().toString() + " / " + children[b]->getBounds().toString());
                }
            }
        }

        beginTest("A held shortcut acts once, except where repeating helps");
        {
            App app;
            auto& keys = app.main().keys();
            auto& shortcuts = *app.main().commands().getKeyMappings();
            const auto press = [&](const juce::KeyPress& key) { return keys.keyPressed(key, &app.main()) || shortcuts.keyPressed(key, &app.main()); }; // in the order of the window
            const auto release = [&] { keys.keyStateChanged(false, &app.main()); };
            const auto isOpen = [&] { return app.main().windowFor(PanelType::mixer)->isVisible(); };
            app.main().setPanelVisible(PanelType::mixer, false);
            const juce::KeyPress f9(juce::KeyPress::F9Key), control_z('z', juce::ModifierKeys::ctrlModifier, 0);
            for (int i = 0; i < 6; ++i)
                expect(press(f9));
            expect(isOpen());
            release();
            press(f9);
            expect(! isOpen(), "pressed again");
            app.main().runFrame(); // released while another window had the keyboard
            press(f9);
            expect(isOpen(), "a release that was not seen");
            release();
            const auto channel = app.project().channels.front().id;
            for (float volume : { 0.1f, 0.2f, 0.3f })
                app.session->setControl(channel, "volume", volume, app.session->newGesture());
            for (int i = 0; i < 2; ++i)
                press(control_z);
            expectEquals(app.project().findChannel(channel)->volume, 0.1f, "undo goes on while held");
        }

        beginTest("A take that is still being recorded is asked about before the project is replaced");
        {
            App app;
            auto& s = *app.session;
            s.audioEngine().prepare(48000.0);
            juce::AudioBuffer<float> out(2, 512);
            const auto run = [&] { for (int i = 0; i < 20; ++i) s.audioEngine().process(out.getArrayOfWritePointers(), 2, 512); };
            s.setRecordSource(Session::RecordSource::notes);
            s.setRecordArmed(true);
            s.togglePlay();
            run();
            s.playNote(s.currentChannel(), 64, 0.7f, true); // and the key stays down
            run();
            expect(s.isRecording() && ! s.hasUnsavedChanges());
            bool gone = false;
            app.main().confirmDiscard([&] { gone = true; });
            expect(! gone && ! s.isRecording() && s.hasUnsavedChanges());
            expectEquals((int) notes(app).size(), 1);
            juce::ModalComponentManager::getInstance()->cancelAllModalComponents();
            test::runMessages(50);
            expect(! gone, "cancelled");
        }

        beginTest("Nothing of a project stays when another one is opened, although its ids are used again");
        {
            App app;
            auto& s = *app.session;
            const auto device = s.project().channels.back().instrument.id; // a synthesizer
            app.main().editDevice(device);
            app.showOnly(PanelType::playlist);
            click(app, "playlistGrid", { 5.0f, 20.0f });
            app.main().perform(app::copy);
            auto other = s.project();
            other.channels.back().instrument.id = other.newId();
            other.mixer[1].effects.push_back(other.channels.front().instrument);
            auto& limiter = other.mixer[1].effects.back();
            limiter.id = device;
            limiter.type = "limiter";
            limiter.params = findDeviceType("limiter")->defaults();
            other.patterns.front().notes[other.channels.front().id].edit().push_back({ other.newId(), 0, 240, 30, 0.8f });
            const test::TemporaryFolder folder;
            const auto file = folder.file("Other.sonarium");
            expect(ProjectFile::save(other, file).wasOk());
            const auto clips = other.clips->size();
            expect(s.open(file).wasOk());
            expectEquals(app.project().findDevice(device)->type, juce::String("limiter"));
            app.main().runFrame();
            app.window->createComponentSnapshot(app.window->getLocalBounds()); // draws every window
            app.main().perform(app::paste);
            expectEquals(app.project().clips->size(), clips, "a clip of the other project cannot be pasted");
            app.main().perform(app::remove);
            expectEquals(app.project().clips->size(), clips, "nothing is selected");
            app.showOnly(PanelType::pianoRoll);
            const auto* grid = findVisible(*app.window, "pianoGrid");
            click(app, "pianoGrid", { 300.0f, (float) grid->getHeight() * 0.5f });
            expect(std::abs(notes(app).back().key - 30) <= 2, "the piano roll shows the notes of the new project, not " + juce::String(notes(app).back().key));
        }

        beginTest("Names typed without an extension never overwrite another file unasked");
        {
            const test::TemporaryFolder folder;
            folder.file("Song.sonarium").replaceWithText("x");
            const auto name = [&](const juce::String& typed) { return withExtension(folder.file(typed), ".sonarium").getFileName(); };
            expectEquals(name("Song.sonarium"), juce::String("Song.sonarium"), "Windows has asked");
            expectEquals(name("Other"), juce::String("Other.sonarium"));
            expectEquals(name("Song.wav"), juce::String("Song.wav.sonarium"));
            expect(name("Song") != "Song.sonarium" && name("Song").endsWith(".sonarium"));
        }

        beginTest("Syllables and words are edited in the vocals panel");
        {
            App app;
            app.session->newProject(true);
            app.main().perform(app::addVocals);
            expect(app.main().windowFor(PanelType::vocals)->isVisible() && app.project().vocals.size() == 1);
            app.session->undo();
            addVocals(app);
            app.showOnly(PanelType::vocals);
            const auto phrase = [&]() -> const VocalPhrase& { return app.project().vocals[0].phrases->front(); };
            const auto* lane = findVisible(*app.window, "syllables");
            expect(lane != nullptr);
            if (lane == nullptr)
                return;
            // Six and a half beats and 15 keys from D#5 down are in view
            const auto at = [&](int tick, int key) { return Point(34.0f + (float) ((lane->getWidth() - 34) * tick) / 6240.0f, ((float) (63 - key) + 0.5f) * (float) lane->getHeight() / 15.0f); };
            const auto before = phrase();
            drag(app, "syllables", { at(4000, 53), at(4200, 55), at(4480, 54) });
            expectEquals(phrase().syllables[4].start, 4320);
            expectEquals(phrase().syllables[4].key, 54);
            expectEquals(phrase().syllables[3].length, before.syllables[3].length);
            app.session->undo();
            expect(phrase() == before, "one drag is one step");
            app.main().runFrame();
            drag(app, "syllables", { at(4790, 53), at(5270, 53) });
            expectEquals(phrase().syllables[4].length, 1440);
            app.session->undo();
            app.main().runFrame();
            drag(app, "syllables", { at(100, 57), at(100, 58) }, left | juce::ModifierKeys::shiftModifier);
            expectEquals(phrase().syllables[0].key, 58);
            expectEquals(phrase().syllables[4].key, 54);
            app.session->undo();
            app.main().runFrame();

            auto* words = dynamic_cast<juce::TextEditor*>(findVisible(*app.window, "words"));
            auto* sounds = dynamic_cast<juce::TextEditor*>(findVisible(*app.window, "sounds"));
            expect(words != nullptr && sounds != nullptr);
            if (words == nullptr || sounds == nullptr)
                return;
            expectEquals(words->getText(), juce::String("Pha-raoh's le-ga-cy"));
            words->setText("Pha-raoh's gold", false);
            words->onFocusLost();
            expectEquals((int) phrase().syllables.size(), 3);
            sounds->setText("f ey1 r ow0 z", false);
            sounds->onFocusLost();
            expectEquals(phrase().syllables[0].phonemes, juce::String("F EY1 R OW0 Z"));
            sounds->setText({}, false);
            sounds->onFocusLost();
            expect(phrase().syllables[0].phonemes.isEmpty() && sounds->getText().isNotEmpty(), "back to the dictionary");
            app.session->run("vocal.removeTrack", makeArgs({ { "vocal", app.project().vocals[0].id } }));
            app.main().runFrame();
            expect(words->getText().isEmpty() && ! words->isEnabled());
        }

        beginTest("Random clicks, drags and keys do no harm");
        {
            // Longer runs: set SONARIUM_MONKEY to "<steps> <first seed> <number of seeds>"
            const auto setting = juce::StringArray::fromTokens(juce::SystemStats::getEnvironmentVariable("SONARIUM_MONKEY", "400 1 2"), false);
            for (int seed = setting[1].getIntValue(), last = seed + setting[2].getIntValue(); seed < last; ++seed)
                randomInput(seed, setting[0].getIntValue());
        }

        beginTest("The black theme can be switched on and off");
        {
            App app;
            auto& prefs = app.session->preferences();
            const auto info = [&](int command) {
                juce::ApplicationCommandInfo i(command);
                static_cast<Shell&>(app.main()).commands().getTargetForCommand(command, i);
                return i.flags;
            };
            constexpr int ticked = juce::ApplicationCommandInfo::isTicked, disabled = juce::ApplicationCommandInfo::isDisabled;
            app.main().perform(app::settings);
            app.main().perform(app::blackMode);
            expect(app.look.theme().black && app.look.theme().dark && ! app.look.theme().aero);
            expect((info(app::blackMode) & ticked) != 0 && (info(app::aeroMode) & ticked) == 0);
            expect((info(app::darkMode) & ticked) != 0 && (info(app::darkMode) & disabled) != 0);
            app.main().perform(app::blackMode);
            expect(app.look.theme().aero && ! app.look.theme().dark && ! app.look.theme().black, "back to the look from before");

            prefs.setAero(false);
            app.main().perform(app::blackMode);
            app.main().perform(app::aeroMode);
            expect(app.look.theme().aero && ! prefs.black(), "choosing Aero leaves the black look");
            expect((info(app::darkMode) & disabled) == 0);
        }

        beginTest("Every theme and panel draws at the smallest window size");
        for (int variant = 0; variant < 5; ++variant) {
            App app;
            app.look.setTheme(variant == 4 ? Theme::createBlack(200) : Theme::create((variant & 1) != 0, (variant & 2) != 0, 200));
            app.window->setBounds(0, 0, 1120, 600);
            app.session->openDemo();
            addVocals(app);
            app.main().perform(app::vocalSettings);
            for (auto t : { PanelType::browser, PanelType::channelRack, PanelType::pianoRoll, PanelType::playlist, PanelType::mixer, PanelType::vocals })
                app.main().setPanelVisible(t, true);
            for (const auto& c : app.project().channels)
                app.main().editDevice(c.instrument.id);
            for (const auto& t : app.project().mixer)
                for (const auto& e : t.effects)
                    app.main().editDevice(e.id);
            app.main().runFrame();
            expect(app.window->createComponentSnapshot(app.window->getLocalBounds()).isValid());
            // Editors must survive their device disappearing
            while (! app.project().channels.empty())
                app.session->run("channel.remove", makeArgs({ { "channel", app.project().channels.front().id } }));
            app.main().perform(app::newEmptyProject);
            app.session->undo();
            app.main().runFrame();
            expect(app.window->createComponentSnapshot(app.window->getLocalBounds()).isValid());
        }
    }
};
static UiTests uiTests;
