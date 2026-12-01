// Copyright 2026 Joao <343659563+duqjf@users.noreply.github.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_ACCELERATORS_COMMAND_SHORTCUTS_H_
#define CUTEFISH_ACCELERATORS_COMMAND_SHORTCUTS_H_

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/settings.h"
#include "base/signal.h"

namespace cutefish::input {
class DBusExport;
}

namespace cutefish::accelerators {

class Accelerator;

// A key that runs a program, for applications that need a global shortcut of
// their own, such as a launcher toggled from anywhere. The built-in actions
// have org.cutefish.Shortcuts1; these are added by the applications
// themselves over org.cutefish.CommandShortcuts1.
struct CommandShortcut {
    std::string name;
    // argv; the program is looked up in PATH when it has no slash.
    std::vector<std::string> command;
    // The unshifted keysym, as the accelerator filter sees it.
    uint32_t keysym = 0;
    // ShiftDown | ControlDown | AltDown | MetaDown.
    uint32_t modifiers = 0;

    bool operator==(const CommandShortcut &) const = default;
};

// Kept in compositor.conf [CommandShortcuts], one subgroup per name.
class CommandShortcuts
{
public:
    // The name of the built-in action an accelerator belongs to, if any.
    using BuiltInOwner = std::function<std::optional<std::string>(const Accelerator &)>;
    // Starts the command; the default runs it detached.
    using Launcher = std::function<bool(const std::vector<std::string> &)>;

    explicit CommandShortcuts(const std::string &settingsFile = {});
    ~CommandShortcuts();

    bool registerService();

    void setBuiltInOwner(BuiltInOwner owner) { m_builtInOwner = std::move(owner); }
    void setLauncher(Launcher launcher) { m_launcher = std::move(launcher); }

    const std::vector<CommandShortcut> &shortcuts() const { return m_shortcuts; }

    // The shortcut a key press with these modifiers runs.
    const CommandShortcut *find(uint32_t keysym, uint32_t modifiers) const;

    // Runs the shortcut's command; false when it could not start.
    bool run(const CommandShortcut &shortcut) const;

    // Adds or replaces `name`. Answers {"result": "Success" | "InvalidName" |
    // "InvalidCommand" | "KeyNotAllowed" | "MissingModifier" | "ReservedKey" |
    // "Conflict"}, with "conflictAction" (a built-in action) or
    // "conflictShortcut" (another command shortcut) for a conflict.
    // "ReservedKey" is Control+Alt+F1..F12, which switches virtual terminals.
    std::string setShortcut(const std::string &name, const std::vector<std::string> &command,
                            uint32_t keysym, uint32_t modifiers);
    bool removeShortcut(const std::string &name);

    // [{"name", "command": [...], "keysym", "modifiers"}].
    std::string shortcutsJson() const;

    base::Signal<> changed;

private:
    void load();
    void save();
    void notify();

    base::Settings m_settings;
    std::vector<CommandShortcut> m_shortcuts;
    BuiltInOwner m_builtInOwner;
    Launcher m_launcher;
    std::unique_ptr<input::DBusExport> m_object;
};

} // namespace cutefish::accelerators

#endif // CUTEFISH_ACCELERATORS_COMMAND_SHORTCUTS_H_
