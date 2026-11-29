// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

// Checks that QcwWindow applies the shortcut registry's effective sequences to its command
// actions: default, override, multiple sequences, tombstone and scheme switch.

#include "QcwCommandRegistry.h"
#include "QcwSettings.h"
#include "QcwShortcutRegistry.h"
#include "QcwPerspective.h"
#include "QcwTabFolder.h"
#include "QcwView.h"
#include "QcwWindow.h"

#include <QAction>
#include <QApplication>
#include <QSettings>
#include <QTemporaryDir>

#include <cstdio>

namespace
{

int failures = 0;

void check(bool ok, const char* what, const QString& detail = {})
{
    std::fprintf(stderr, "%s %s%s\n", ok ? "ok  " : "FAIL", what, detail.isEmpty() ? "" : qUtf8Printable(detail));
    if (!ok)
    {
        ++failures;
    }
}

class TestWindow : public QcwWindow
{
public:
    QcwTabFolder* createSharedFolder() override
    {
        return new QcwTabFolder { this };
    }
};

void settle()
{
    for (int i = 0; i < 5; ++i)
    {
        QCoreApplication::processEvents();
    }
}

QKeySequence key(const char* text)
{
    return QKeySequence { QString::fromLatin1(text) };
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app { argc, argv };

    QTemporaryDir directory;
    if (!directory.isValid())
    {
        std::fprintf(stderr, "FAIL no temporary directory\n");
        return 1;
    }

    const auto settingsPath = directory.filePath(QStringLiteral("QcwSettings.ini"));
    QcwSettings::initialize([settingsPath]
    {
        return QSettings { settingsPath, QSettings::IniFormat };
    });

    const QString commandId = QStringLiteral("Test/WindowShortcut");
    const QString viewOnlyId = QStringLiteral("Test/ViewOnly");
    QcwCommandInfo info;
    info.id = commandId;
    info.category = QStringLiteral("Test");
    info.label = QStringLiteral("Window Shortcut");
    info.defaultShortcut = key("Ctrl+Alt+T");
    commandRegistry->registerCommand(info);

    QcwCommandInfo viewOnlyInfo;
    viewOnlyInfo.id = viewOnlyId;
    viewOnlyInfo.category = QStringLiteral("Test");
    viewOnlyInfo.label = QStringLiteral("View Only");
    commandRegistry->registerCommand(viewOnlyInfo);

    check(shortcutRegistry->registerContext(
              { QStringLiteral("view:demo.ProjectView"), QStringLiteral("Project View"), QStringLiteral("view") }),
          "the view context registers");
    check(shortcutRegistry->registerContext(
              { QStringLiteral("actionSet:debug"), QStringLiteral("Debug"), QStringLiteral("window") }),
          "the action-set context registers");
    shortcutRegistry->reload();

    TestWindow window;
    window.setId(QStringLiteral("window-shortcut-test"));
    window.setupUi();
    settle();

    auto* action = window.commandAction(commandId);
    check(action != nullptr, "the window creates the command action");
    check(action->shortcut() == key("Ctrl+Alt+T"), "the action starts with the declared default");
    check(window.actions().contains(action), "a command with a shortcut is in the window action list");

    check(shortcutRegistry->setBindings(commandId, QStringLiteral("window"), { key("Ctrl+Alt+Y") }),
          "a window override can be set");
    settle();
    check(action->shortcut() == key("Ctrl+Alt+Y"), "the action follows the override immediately");

    check(shortcutRegistry->setBindings(commandId, QStringLiteral("window"), { key("Ctrl+Alt+Y"), key("Ctrl+Alt+U") }),
          "a second sequence can be added");
    settle();
    const auto actualShortcuts = action->shortcuts();
    check(actualShortcuts.size() == 2 && actualShortcuts.contains(key("Ctrl+Alt+Y")) &&
              actualShortcuts.contains(key("Ctrl+Alt+U")),
          "the action carries every active sequence");

    check(shortcutRegistry->setBindings(commandId, QStringLiteral("window"), {}),
          "a tombstone can be set over the default");
    settle();
    check(action->shortcut().isEmpty(), "the tombstone clears the action's sequence");
    check(!window.actions().contains(action), "the action leaves the window action list with the tombstone");

    check(shortcutRegistry->resetBinding(commandId, QStringLiteral("window")), "the tombstone can be reset");
    settle();
    check(action->shortcut() == key("Ctrl+Alt+T"), "the default returns after the reset");
    check(window.actions().contains(action), "the action returns to the window action list");

    const auto schemeId = shortcutRegistry->copyScheme(QStringLiteral("default"), QStringLiteral("Window Test"));
    check(!schemeId.isEmpty() && shortcutRegistry->setActiveScheme(schemeId), "a user scheme can be activated");
    check(shortcutRegistry->setBindings(commandId, QStringLiteral("window"), { key("F9") }),
          "the user scheme can override the command");
    settle();
    check(action->shortcut() == key("F9"), "the action follows the user scheme");
    check(shortcutRegistry->setActiveScheme(QStringLiteral("default")), "the default scheme can be restored");
    settle();
    check(action->shortcut() == key("Ctrl+Alt+T"), "the action follows the default scheme again");

    // A binding that only exists in a view-type context creates its action while that view is
    // current and withdraws the shortcut when another view takes over.
    check(shortcutRegistry->setBindings(viewOnlyId, QStringLiteral("view:demo.ProjectView"), { key("F2") }),
          "a view-scoped binding can be set");
    auto* projectView = new QcwView;
    projectView->setType(QStringLiteral("demo.ProjectView"));
    projectView->setDefaultTitle(QStringLiteral("Project"));
    const int tabIndex = window.sharedFolder()->addTab(projectView, QStringLiteral("Project"));
    settle();
    check(window.currentView() == projectView, "the added view becomes current");
    auto* viewOnlyAction = window.commandAction(viewOnlyId);
    check(viewOnlyAction && viewOnlyAction->shortcut() == key("F2"),
          "the view-scoped binding supplies the active shortcut");
    check(viewOnlyAction && window.actions().contains(viewOnlyAction),
          "the action is in the window action list while the view is current");

    window.sharedFolder()->removeTab(tabIndex);
    settle();
    check(window.currentView() == nullptr, "removing the only view leaves no current view");
    check(viewOnlyAction && viewOnlyAction->shortcut().isEmpty(),
          "the view-scoped shortcut is withdrawn with the view");

    // Action-set contexts activate with the current perspective's visible set list.
    check(shortcutRegistry->setBindings(viewOnlyId, QStringLiteral("actionSet:debug"), { key("F3") }),
          "an action-set binding can be set");
    auto* perspective = window.currentPerspective();
    check(perspective != nullptr, "the window has a current perspective");
    if (perspective)
    {
        perspective->setVisibleActionSetIds({ QStringLiteral("debug") });
        settle();
        check(viewOnlyAction && viewOnlyAction->shortcut() == key("F3"),
              "the action-set binding becomes active with the set");
        check(viewOnlyAction && window.actions().contains(viewOnlyAction),
              "the action-set action is in the window action list");

        perspective->setVisibleActionSetIds({});
        settle();
        check(viewOnlyAction && viewOnlyAction->shortcut().isEmpty(),
              "the action-set binding is withdrawn with the set");
    }

    shortcutRegistry->resetAll();
    commandRegistry->unregisterCommand(commandId);
    commandRegistry->unregisterCommand(viewOnlyId);

    std::fprintf(stderr, "%s (%d failure(s))\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
