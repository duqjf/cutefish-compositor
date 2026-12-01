// Copyright 2026 Joao <343659563+duqjf@users.noreply.github.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "accelerators/command_shortcuts.h"

#include <algorithm>
#include <limits>

#include <xkbcommon/xkbcommon.h>

#include "accelerators/accelerator.h"
#include "base/json.h"
#include "base/process.h"
#include "core/logging.h"
#include "core/preferences.h"
#include "input/dbus_export.h"

namespace cutefish::accelerators {
namespace {

constexpr auto kService = "org.cutefish.CommandShortcuts1";
constexpr auto kPath = "/org/cutefish/CommandShortcuts1";
constexpr auto kGroup = "CommandShortcuts";

constexpr uint32_t kShortcutModifiers = ShiftDown | ControlDown | AltDown | MetaDown;

// Letters, digits, '.', '-' and '_': it is a settings group and a D-Bus value.
bool isValidName(const std::string &name)
{
    return !name.empty() && name.size() <= 128
            && std::all_of(name.begin(), name.end(), [](unsigned char c) {
                   return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
                           || c == '.' || c == '-' || c == '_';
               });
}

// Keys a command may not take: the modifiers themselves and what the session
// needs to stay usable.
bool isFunctionKey(uint32_t keysym)
{
    return keysym >= XKB_KEY_F1 && keysym <= XKB_KEY_F35;
}

bool isKeyAllowed(uint32_t keysym)
{
    switch (keysym) {
    case XKB_KEY_NoSymbol:
    case XKB_KEY_Shift_L:
    case XKB_KEY_Shift_R:
    case XKB_KEY_Control_L:
    case XKB_KEY_Control_R:
    case XKB_KEY_Alt_L:
    case XKB_KEY_Alt_R:
    case XKB_KEY_Super_L:
    case XKB_KEY_Super_R:
    case XKB_KEY_Meta_L:
    case XKB_KEY_Meta_R:
    case XKB_KEY_ISO_Level3_Shift:
    case XKB_KEY_Caps_Lock:
    case XKB_KEY_Num_Lock:
        return false;
    default:
        return true;
    }
}

// Control+Alt+F1..F12 switches virtual terminals: the input manager takes
// these keys before any accelerator, so a command on them would never run.
bool isReservedBySession(uint32_t keysym, uint32_t modifiers)
{
    if (keysym >= XKB_KEY_XF86Switch_VT_1 && keysym <= XKB_KEY_XF86Switch_VT_12)
        return true;
    return keysym >= XKB_KEY_F1 && keysym <= XKB_KEY_F12
            && (modifiers & (ControlDown | AltDown)) == (ControlDown | AltDown);
}

std::string result(const char *name, const char *conflictKey = nullptr,
                   const std::string &conflict = {})
{
    base::json::Value object = base::json::Value::object();
    object.insert("result", name);
    if (conflictKey)
        object.insert(conflictKey, conflict);
    return object.serialize();
}

} // namespace

CommandShortcuts::CommandShortcuts(const std::string &settingsFile)
    : m_settings(settingsFile.empty() ? preferencesFile("compositor") : settingsFile)
{
    load();
}

CommandShortcuts::~CommandShortcuts() = default;

void CommandShortcuts::load()
{
    m_shortcuts.clear();
    for (const std::string &name : m_settings.childGroups(kGroup)) {
        const std::string prefix = std::string(kGroup) + "/" + name + "/";
        CommandShortcut shortcut;
        shortcut.name = name;
        shortcut.command = m_settings.stringListValue(prefix + "Command");
        const int64_t keysym = m_settings.intValue(prefix + "Keysym", 0);
        const int64_t modifiers = m_settings.intValue(prefix + "Modifiers", 0);
        if (!isValidName(name) || shortcut.command.empty() || shortcut.command.front().empty()
            || keysym <= 0 || keysym > std::numeric_limits<uint32_t>::max() || modifiers < 0
            || modifiers > std::numeric_limits<uint32_t>::max()) {
            CF_WARNING(cfInput) << "Ignoring the malformed command shortcut" << name;
            continue;
        }
        shortcut.keysym = uint32_t(keysym);
        shortcut.modifiers = uint32_t(modifiers) & kShortcutModifiers;
        if (isReservedBySession(shortcut.keysym, shortcut.modifiers)) {
            CF_WARNING(cfInput) << "Ignoring the command shortcut" << name
                                << "on a virtual terminal key";
            continue;
        }
        m_shortcuts.push_back(std::move(shortcut));
    }
}

void CommandShortcuts::save()
{
    for (const std::string &name : m_settings.childGroups(kGroup)) {
        const std::string prefix = std::string(kGroup) + "/" + name + "/";
        for (const std::string &key : m_settings.childKeys(std::string(kGroup) + "/" + name))
            m_settings.remove(prefix + key);
    }
    for (const CommandShortcut &shortcut : m_shortcuts) {
        const std::string prefix = std::string(kGroup) + "/" + shortcut.name + "/";
        m_settings.setValue(prefix + "Command", shortcut.command);
        m_settings.setValue(prefix + "Keysym", int64_t(shortcut.keysym));
        m_settings.setValue(prefix + "Modifiers", int64_t(shortcut.modifiers));
    }
    if (!m_settings.sync())
        CF_WARNING(cfInput) << "Cannot persist command shortcuts to" << m_settings.path();
}

void CommandShortcuts::notify()
{
    changed();
    if (m_object)
        m_object->emitSignal("changed");
}

bool CommandShortcuts::registerService()
{
    if (m_object)
        return true;
    auto exported = input::DBusExport::create(kService, kPath, kService);
    if (!exported) {
        CF_WARNING(cfInput) << "Cannot export command shortcuts: no session bus";
        return false;
    }
    base::dbus::Object &object = exported->object();
    object.addMethod("shortcuts", [this] { return shortcutsJson(); });
    object.addMethod("setShortcut",
                     [this](const std::string &name, const std::vector<std::string> &command,
                            uint32_t keysym, uint32_t modifiers) {
                         return setShortcut(name, command, keysym, modifiers);
                     },
                     base::dbus::ArgumentNames{{"name", "command", "keysym", "modifiers"},
                                               {"result"}});
    object.addMethod("removeShortcut",
                     [this](const std::string &name) { return removeShortcut(name); },
                     base::dbus::ArgumentNames{{"name"}, {"removed"}});
    object.addSignal("changed", "");
    if (!exported->publish("command shortcuts"))
        return false;
    m_object = std::move(exported);
    return true;
}

const CommandShortcut *CommandShortcuts::find(uint32_t keysym, uint32_t modifiers) const
{
    const uint32_t held = modifiers & kShortcutModifiers;
    const uint32_t key = xkb_keysym_to_lower(keysym);
    const auto it = std::find_if(m_shortcuts.begin(), m_shortcuts.end(),
                                 [&](const CommandShortcut &shortcut) {
                                     return shortcut.keysym == key && shortcut.modifiers == held;
                                 });
    return it == m_shortcuts.end() ? nullptr : &*it;
}

bool CommandShortcuts::run(const CommandShortcut &shortcut) const
{
    if (m_launcher)
        return m_launcher(shortcut.command);
    const std::vector<std::string> arguments(shortcut.command.begin() + 1, shortcut.command.end());
    const bool started = base::Process::startDetached(shortcut.command.front(), arguments) > 0;
    if (!started)
        CF_WARNING(cfInput) << "Cannot run the command shortcut" << shortcut.name;
    return started;
}

std::string CommandShortcuts::setShortcut(const std::string &name,
                                          const std::vector<std::string> &command,
                                          uint32_t keysym, uint32_t modifiers)
{
    if (!isValidName(name))
        return result("InvalidName");
    if (command.empty() || command.front().empty())
        return result("InvalidCommand");
    keysym = xkb_keysym_to_lower(keysym);
    if (!isKeyAllowed(keysym))
        return result("KeyNotAllowed");
    modifiers &= kShortcutModifiers;
    if (isReservedBySession(keysym, modifiers))
        return result("ReservedKey");
    // Shift alone would take a character from every text field; a function
    // key types none.
    if (!(modifiers & (ControlDown | AltDown | MetaDown)) && !isFunctionKey(keysym))
        return result("MissingModifier");

    if (m_builtInOwner) {
        if (const auto owner = m_builtInOwner(Accelerator(keysym, modifiers)))
            return result("Conflict", "conflictAction", *owner);
    }
    if (const CommandShortcut *other = find(keysym, modifiers); other && other->name != name)
        return result("Conflict", "conflictShortcut", other->name);

    CommandShortcut shortcut {name, command, keysym, modifiers};
    const auto it = std::find_if(m_shortcuts.begin(), m_shortcuts.end(),
                                 [&](const CommandShortcut &s) { return s.name == name; });
    if (it != m_shortcuts.end()) {
        if (*it == shortcut)
            return result("Success");
        *it = std::move(shortcut);
    } else {
        m_shortcuts.push_back(std::move(shortcut));
    }
    save();
    notify();
    return result("Success");
}

bool CommandShortcuts::removeShortcut(const std::string &name)
{
    const auto it = std::find_if(m_shortcuts.begin(), m_shortcuts.end(),
                                 [&](const CommandShortcut &s) { return s.name == name; });
    if (it == m_shortcuts.end())
        return false;
    m_shortcuts.erase(it);
    save();
    notify();
    return true;
}

std::string CommandShortcuts::shortcutsJson() const
{
    base::json::Value::Array list;
    for (const CommandShortcut &shortcut : m_shortcuts) {
        base::json::Value object = base::json::Value::object();
        object.insert("name", shortcut.name);
        base::json::Value::Array command(shortcut.command.begin(), shortcut.command.end());
        object.insert("command", base::json::Value(std::move(command)));
        object.insert("keysym", int64_t(shortcut.keysym));
        object.insert("modifiers", int64_t(shortcut.modifiers));
        list.push_back(std::move(object));
    }
    return base::json::Value(std::move(list)).serialize();
}

} // namespace cutefish::accelerators
