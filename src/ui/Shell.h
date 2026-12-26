#pragma once

#include "app/Session.h"
#include "ui/layouts/AppCommands.h"
#include "ui/themes/Backdrop.h"
#include "ui/themes/Icons.h"
#include "ui/themes/Paint.h"

namespace sonarium {

enum class PanelType { channelRack, pianoRoll, playlist, mixer, browser, vocals };

/** What panels need from the main window. */
class Shell {
public:
    virtual ~Shell() = default;

    virtual Session& session() = 0;
    virtual const Backdrop& backdrop() const = 0;
    virtual juce::Component& component() = 0;

    virtual void showPanel(PanelType) = 0;
    /** Opens the editor of an instrument or effect. */
    virtual void editDevice(Id device) = 0;
    /** Text for the hint area, such as the value being dragged. */
    virtual void setHint(const juce::String&) = 0;
    /** Creates an automation clip for a parameter and shows it. */
    virtual void automate(Id target, const juce::String& param) = 0;
    /** Adds what every control that can be automated offers: automation and linking to a MIDI device. */
    void addControlItems(juce::PopupMenu&, Id target, const juce::String& param);
    /** Opens a project after offering to save the current one. An empty file opens the demo song. */
    virtual void openProjectFile(const juce::File&) = 0;
    /** Lists the hosted plugins of one kind, to add to a menu. Empty when none were scanned. */
    struct PluginChoice { juce::String id, name; };
    virtual std::vector<PluginChoice> plugins(bool instruments) = 0;

    /** The list of sample folders, or the available plugins, changed. */
    virtual void browserFoldersChanged() = 0;
    virtual juce::ApplicationCommandManager& commands() = 0;

    /** The shell that contains a component, or nullptr. */
    static Shell* of(const juce::Component& c) { return c.findParentComponentOfClass<Shell>(); }
};

/** Base of everything that shows part of the project: subscribes to the session and is told when to
    draw the next animation frame. */
class Panel : public juce::Component, public Session::Listener {
public:
    explicit Panel(Shell& s) : shell(s), session(s.session()) { session.addListener(this); }
    ~Panel() override { session.removeListener(this); }

    /** Called at the display rate while visible, for meters and playheads. */
    virtual void frame() {}
    virtual bool canEdit(EditAction) const { return false; }
    virtual void edit(EditAction) {}
    /** The title for the window that contains it. */
    virtual juce::String panelTitle() const { return getName(); }

protected:
    const Theme& theme() const { return Theme::of(*this); }

    Shell& shell;
    Session& session;
};

} // namespace sonarium
