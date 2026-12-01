// Copyright 2026 Joao <343659563+duqjf@users.noreply.github.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <xkbcommon/xkbcommon-keysyms.h>

#include "accelerators/accelerator.h"
#include "accelerators/command_shortcuts.h"
#include "base/json.h"
#include "base/settings.h"
#include "input_test_util.h"

using namespace cutefish::accelerators;

namespace {

std::string resultOf(const std::string &json)
{
    const auto value = cutefish::base::json::Value::parse(json);
    return value ? (*value)["result"].toString() : std::string();
}

const std::vector<std::string> kToggle {"/usr/bin/launcher", "toggle"};

TEST(CommandShortcutsTest, KeepsShortcutsInTheSettingsFile)
{
    input_test::TemporaryDirectory dir;
    ASSERT_TRUE(dir.isValid());
    const std::string file = dir.filePath("compositor.conf");
    {
        CommandShortcuts shortcuts(file);
        EXPECT_TRUE(shortcuts.shortcuts().empty());
        EXPECT_EQ(resultOf(shortcuts.setShortcut("launcher", kToggle, XKB_KEY_space, AltDown)),
                  "Success");
    }
    CommandShortcuts reloaded(file);
    ASSERT_EQ(reloaded.shortcuts().size(), 1u);
    EXPECT_EQ(reloaded.shortcuts().front(),
              (CommandShortcut {"launcher", kToggle, XKB_KEY_space, AltDown}));

    EXPECT_TRUE(reloaded.removeShortcut("launcher"));
    EXPECT_FALSE(reloaded.removeShortcut("launcher"));
    CommandShortcuts empty(file);
    EXPECT_TRUE(empty.shortcuts().empty());
}

TEST(CommandShortcutsTest, FindsAPressWithExactlyItsModifiers)
{
    input_test::TemporaryDirectory dir;
    CommandShortcuts shortcuts(dir.filePath("compositor.conf"));
    // Letters are kept lowercase, as the filter's unshifted keysym is.
    shortcuts.setShortcut("upper", kToggle, XKB_KEY_K, ControlDown | AltDown);
    shortcuts.setShortcut("launcher", kToggle, XKB_KEY_space, AltDown);

    ASSERT_TRUE(shortcuts.find(XKB_KEY_space, AltDown));
    EXPECT_EQ(shortcuts.find(XKB_KEY_space, AltDown)->name, "launcher");
    EXPECT_FALSE(shortcuts.find(XKB_KEY_space, AltDown | ShiftDown));
    EXPECT_FALSE(shortcuts.find(XKB_KEY_space, NoModifier));
    ASSERT_TRUE(shortcuts.find(XKB_KEY_k, ControlDown | AltDown));
    EXPECT_EQ(shortcuts.find(XKB_KEY_k, ControlDown | AltDown)->name, "upper");
    // AltGr is not one of a shortcut's modifiers.
    EXPECT_TRUE(shortcuts.find(XKB_KEY_space, AltDown | AltGrDown));
}

TEST(CommandShortcutsTest, RejectsWhatCannotBeAShortcut)
{
    input_test::TemporaryDirectory dir;
    CommandShortcuts shortcuts(dir.filePath("compositor.conf"));
    EXPECT_EQ(resultOf(shortcuts.setShortcut("", kToggle, XKB_KEY_space, AltDown)), "InvalidName");
    EXPECT_EQ(resultOf(shortcuts.setShortcut("a/b", kToggle, XKB_KEY_space, AltDown)),
              "InvalidName");
    EXPECT_EQ(resultOf(shortcuts.setShortcut("x", {}, XKB_KEY_space, AltDown)), "InvalidCommand");
    EXPECT_EQ(resultOf(shortcuts.setShortcut("x", kToggle, XKB_KEY_space, NoModifier)),
              "MissingModifier");
    EXPECT_EQ(resultOf(shortcuts.setShortcut("x", kToggle, XKB_KEY_a, ShiftDown)),
              "MissingModifier");
    EXPECT_EQ(resultOf(shortcuts.setShortcut("x", kToggle, XKB_KEY_Alt_L, AltDown)),
              "KeyNotAllowed");
    // Control+Alt+F1..F12 switches virtual terminals before any accelerator.
    EXPECT_EQ(resultOf(shortcuts.setShortcut("x", kToggle, XKB_KEY_F3, ControlDown | AltDown)),
              "ReservedKey");
    EXPECT_EQ(resultOf(shortcuts.setShortcut("x", kToggle, XKB_KEY_F12,
                                             ControlDown | AltDown | ShiftDown)),
              "ReservedKey");
    EXPECT_EQ(resultOf(shortcuts.setShortcut("x", kToggle, XKB_KEY_XF86Switch_VT_2, NoModifier)),
              "ReservedKey");
    EXPECT_TRUE(shortcuts.shortcuts().empty());
    // A function key needs no modifier.
    EXPECT_EQ(resultOf(shortcuts.setShortcut("x", kToggle, XKB_KEY_F5, NoModifier)), "Success");
}

TEST(CommandShortcutsTest, ReportsConflicts)
{
    input_test::TemporaryDirectory dir;
    CommandShortcuts shortcuts(dir.filePath("compositor.conf"));
    shortcuts.setBuiltInOwner([](const Accelerator &accelerator) -> std::optional<std::string> {
        if (accelerator.keysym() == XKB_KEY_l && accelerator.modifiers() == MetaDown)
            return "lock-screen";
        return std::nullopt;
    });
    const std::string builtIn = shortcuts.setShortcut("x", kToggle, XKB_KEY_l, MetaDown);
    EXPECT_EQ(resultOf(builtIn), "Conflict");
    EXPECT_NE(builtIn.find("\"conflictAction\":\"lock-screen\""), std::string::npos);

    EXPECT_EQ(resultOf(shortcuts.setShortcut("first", kToggle, XKB_KEY_space, AltDown)), "Success");
    const std::string other = shortcuts.setShortcut("second", kToggle, XKB_KEY_space, AltDown);
    EXPECT_EQ(resultOf(other), "Conflict");
    EXPECT_NE(other.find("\"conflictShortcut\":\"first\""), std::string::npos);
    // A shortcut can be set again to its own key.
    EXPECT_EQ(resultOf(shortcuts.setShortcut("first", {"/bin/true"}, XKB_KEY_space, AltDown)),
              "Success");
    EXPECT_EQ(shortcuts.shortcuts().front().command, (std::vector<std::string> {"/bin/true"}));
}

TEST(CommandShortcutsTest, RunsThroughTheLauncher)
{
    input_test::TemporaryDirectory dir;
    CommandShortcuts shortcuts(dir.filePath("compositor.conf"));
    std::vector<std::vector<std::string>> ran;
    shortcuts.setLauncher([&ran](const std::vector<std::string> &command) {
        ran.push_back(command);
        return true;
    });
    int changes = 0;
    auto subscription = shortcuts.changed.connect([&changes] { ++changes; });
    shortcuts.setShortcut("launcher", kToggle, XKB_KEY_space, AltDown);
    EXPECT_EQ(changes, 1);
    ASSERT_TRUE(shortcuts.find(XKB_KEY_space, AltDown));
    EXPECT_TRUE(shortcuts.run(*shortcuts.find(XKB_KEY_space, AltDown)));
    EXPECT_EQ(ran, (std::vector<std::vector<std::string>> {kToggle}));
    EXPECT_NE(shortcuts.shortcutsJson().find("\"command\":[\"/usr/bin/launcher\",\"toggle\"]"),
              std::string::npos);
}

} // namespace
