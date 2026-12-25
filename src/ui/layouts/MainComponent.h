#pragma once

#include "modules/browser/Browser.h"
#include "modules/plugins/PluginWindow.h"
#include "ui/layouts/TopBar.h"
#include "ui/layouts/Workspace.h"

namespace sonarium {

/** The contents of the main window: top bar, browser and workspace. Implements the menus and shortcuts. */
class MainComponent : public juce::Component,
                      public Shell,
                      public juce::DragAndDropContainer,
                      public juce::FileDragAndDropTarget,
                      private juce::MenuBarModel,
                      private juce::ApplicationCommandTarget,
                      private juce::KeyListener,
                      private juce::Timer,
                      private juce::ChangeListener,
                      private Session::Listener {
public:
    MainComponent(Session&, AeroLookAndFeel&);
    ~MainComponent() override;

    /** Registers shortcuts with the window that contains it. */
    void attachTo(juce::TopLevelWindow&);
    void saveLayout();
    /** Offers to save unsaved work, then continues unless the user cancels. */
    void confirmDiscard(std::function<void()> proceed);
    /** Shows the choice to restore work from a crash, if there is any. */
    void offerRecovery();
    void applyTheme();
    juce::String windowTitle() const;
    std::function<void()> onTitleChanged, onQuit;

    PanelWindow* windowFor(PanelType) const;
    void setPanelVisible(PanelType, bool);
    void perform(int commandId) { manager.invokeDirectly(commandId, false); }

    /** What sees keys before the shortcuts do. */
    juce::KeyListener& keys() { return *this; }

    /** Animates once, for tests and screenshots without a display. */
    void runFrame() { lastFrame = 0; onFrame(); }

    // Shell
    Session& session() override { return owner; }
    const Backdrop& backdrop() const override { return scenery; }
    juce::Component& component() override { return *this; }
    void showPanel(PanelType) override;
    void editDevice(Id device) override;
    void setHint(const juce::String&) override;
    void automate(Id target, const juce::String& param) override;
    void openProjectFile(const juce::File&) override;
    /** Asks about unsaved changes, runs `load` and reports failure. */
    void replaceProject(std::function<juce::Result()> load);
    juce::PopupMenu templateMenu();
    std::vector<PluginChoice> plugins(bool instruments) override;
    void browserFoldersChanged() override { browser.refresh(); }
    juce::ApplicationCommandManager& commands() override { return manager; }

    void paint(juce::Graphics&) override;
    void resized() override;
    void lookAndFeelChanged() override;

    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray&, int, int) override;

private:
    struct Splitter; // between browser and workspace

    // Session
    void projectChanged(const Project&, const Project&) override;
    void projectClosing() override;
    void transportChanged() override { manager.commandStatusChanged(); }
    void selectionChanged() override { updateTitles(); }
    void messagePosted(const juce::String&, bool isError) override;

    // Menus and commands
    juce::StringArray getMenuBarNames() override { return { "File", "Edit", "Add", "View", "Options", "Help" }; }
    juce::PopupMenu getMenuForIndex(int index, const juce::String&) override;
    void menuItemSelected(int, int) override {}
    juce::ApplicationCommandTarget* getNextCommandTarget() override { return nullptr; }
    void getAllCommands(juce::Array<juce::CommandID>&) override;
    void getCommandInfo(juce::CommandID, juce::ApplicationCommandInfo&) override;
    bool perform(const InvocationInfo&) override;
    bool keyPressed(const juce::KeyPress&, juce::Component*) override;
    bool keyStateChanged(bool, juce::Component*) override;
    void releaseTypedKeys();

    void timerCallback() override;
    /** Stores changed shortcuts and audio settings. */
    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    void onFrame();
    void applyDefaultLayout();
    void restoreLayout();
    void updateTitles();
    void updateBackdrop();
    void saveProject(bool as, bool withSamples, std::function<void()> then = {});
    void writeProject(const juce::File&, bool withSamples, const std::function<void()>& then);
    void chooseFile(const juce::String& title, const juce::File& start, const juce::String& pattern, bool save, std::function<void(juce::File)>);
    void showPluginWindow(const Device&);
    /** A window with a single dialog-like panel; brings an existing one of the same name forward. */
    void showUtility(const juce::String& name, Icon, std::function<std::unique_ptr<Panel>()>, bool resizable = false);
    void closeWindow(PanelWindow&);
    juce::Rectangle<int> centred(int w, int h) const;

    Session& owner;
    AeroLookAndFeel& look;
    Backdrop scenery;
    juce::ApplicationCommandManager manager;
    TopBar topBar;
    Browser browser;
    std::unique_ptr<Splitter> splitter;
    Workspace workspace { *this };
    std::map<PanelType, PanelWindow*> panels;
    std::map<Id, PanelWindow*> devices;
    std::map<juce::String, PanelWindow*> utilities;
    std::map<Id, std::unique_ptr<PluginWindow>> pluginWindows;
    juce::TooltipWindow tooltips { nullptr, 900 };
    juce::VBlankAttachment vblank;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::uint32 lastFrame = 0, hintUntil = 0;
    int browserWidth = 212;
    bool browserVisible = true, layoutReady = false;
    struct TypedKey { Id channel; int note; };
    std::map<int, TypedKey> typedKeys; // by key code
    juce::KeyPress heldKey; // Windows repeats a key that is held; most commands should happen once
};

} // namespace sonarium
