// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

// Checks QcwShortcutRegistry: defaults, overrides, tombstones, context precedence,
// conflicts, schemes, persistence and reload.

#include "QcwCommandRegistry.h"
#include "QcwSettings.h"
#include "QcwShortcutRegistry.h"

#include <QApplication>
#include <QCoreApplication>
#include <QFile>
#include <QProcess>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>

#include <cstdio>
#include <cstring>

namespace
{

int failures = 0;

void check(bool ok, const char* what, const QString& detail = {})
{
    std::fprintf(stderr, "%s %s%s%s\n", ok ? "ok  " : "FAIL", what, detail.isEmpty() ? "" : " - ",
                 detail.isEmpty() ? "" : qUtf8Printable(detail));
    if (!ok)
    {
        ++failures;
    }
}

QKeySequence key(const char* text)
{
    return QKeySequence { QString::fromLatin1(text) };
}

void registerCommand(const char* id, const char* name, const QKeySequence& shortcut)
{
    QcwCommandInfo info;
    info.id = QString::fromLatin1(id);
    info.category = QStringLiteral("Test");
    info.label = QString::fromLatin1(name);
    info.defaultShortcut = shortcut;
    commandRegistry->registerCommand(info);
}

QList<QKeySequence> sequences(const QString& commandId, const QString& contextId)
{
    return shortcutRegistry->bindings(commandId, contextId);
}

void registerTestCommands()
{
    registerCommand("Test/Save", "Save", key("Ctrl+S"));
    registerCommand("Test/SaveAs", "Save As", key("Ctrl+Shift+S"));
    registerCommand("Test/Rename", "Rename", QKeySequence());
}

void registerTestContext()
{
    shortcutRegistry->registerContext(
        { QStringLiteral("view:demo.ProjectView"), QStringLiteral("Project View"), QStringLiteral("view") });
}

/// The child-process half of the restart test: a fresh process has no QSettings cache, so this
/// is where the "saved but not loaded after restart" class of bug shows up.
int readPersistedBinding(const QString& settingsPath)
{
    QcwSettings::initialize([settingsPath]
    {
        return QSettings { settingsPath, QSettings::IniFormat };
    });
    registerTestCommands();
    registerTestContext();
    shortcutRegistry->reload();

    const auto stored = shortcutRegistry->bindings(QStringLiteral("Test/Rename"), QStringLiteral("window"));
    if (stored != QList<QKeySequence> { key("Ctrl+Alt+R") })
    {
        std::fprintf(stderr, "FAIL fresh process did not load the persisted binding (%d value(s))\n",
                     int(stored.size()));
        return 1;
    }

    std::fprintf(stderr, "ok   fresh process loaded the persisted binding\n");
    return 0;
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc == 3 && std::strcmp(argv[1], "--read-binding") == 0)
    {
        QCoreApplication app { argc, argv };
        return readPersistedBinding(QString::fromLocal8Bit(argv[2]));
    }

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

    registerTestCommands();

    check(shortcutRegistry->registerContext(
              { QStringLiteral("view:demo.ProjectView"), QStringLiteral("Project View"), QStringLiteral("view") }),
          "a view context can be registered");
    shortcutRegistry->reload();

    check(shortcutRegistry->activeScheme() == QStringLiteral("default"),
          "the default scheme is active after a fresh load");
    check(shortcutRegistry->schemes().size() == 1 &&
              shortcutRegistry->schemes().first().id == QStringLiteral("default"),
          "only the default scheme exists initially");
    check(shortcutRegistry->defaultShortcut(QStringLiteral("Test/Save")) == key("Ctrl+S"),
          "the declared default is exposed");
    check(sequences(QStringLiteral("Test/Save"), QStringLiteral("window")) == QList<QKeySequence> { key("Ctrl+S") },
          "the default is a window binding");
    check(sequences(QStringLiteral("Test/Rename"), QStringLiteral("window")).isEmpty(),
          "a command without a default has no window binding");

    auto resolved = shortcutRegistry->resolvedShortcuts({ QStringLiteral("window") });
    check(resolved.value(QStringLiteral("Test/Save")) == QList<QKeySequence> { key("Ctrl+S") },
          "resolvedShortcuts includes the default in the window context");

    check(!shortcutRegistry->setBindings(QStringLiteral("Test/Rename"), QStringLiteral("window"), { key("Ctrl+S") }),
          "a same-context duplicate with another command is rejected");
    check(shortcutRegistry->setBindings(QStringLiteral("Test/Rename"), QStringLiteral("view:demo.ProjectView"),
                                        { key("F2") }),
          "a view-scoped binding can be added");
    check(sequences(QStringLiteral("Test/Rename"), QStringLiteral("view:demo.ProjectView")) ==
              QList<QKeySequence> { key("F2") },
          "the view binding is stored");
    check(sequences(QStringLiteral("Test/Rename"), QStringLiteral("window")).isEmpty(),
          "the view binding does not leak into the window context");

    resolved = shortcutRegistry->resolvedShortcuts(
        { QStringLiteral("window"), QStringLiteral("view"), QStringLiteral("view:demo.ProjectView") });
    check(resolved.value(QStringLiteral("Test/Rename")) == QList<QKeySequence> { key("F2") },
          "resolvedShortcuts includes the deeper view binding");
    check(resolved.value(QStringLiteral("Test/Save")) == QList<QKeySequence> { key("Ctrl+S") },
          "the window default still resolves in the view chain");

    // A deeper binding for another command shadows the window default with the same sequence.
    check(shortcutRegistry->setBindings(QStringLiteral("Test/Rename"), QStringLiteral("view:demo.ProjectView"),
                                        { key("Ctrl+S") }),
          "a child-context binding may shadow a window binding");
    resolved = shortcutRegistry->resolvedShortcuts(
        { QStringLiteral("window"), QStringLiteral("view"), QStringLiteral("view:demo.ProjectView") });
    check(resolved.value(QStringLiteral("Test/Rename")) == QList<QKeySequence> { key("Ctrl+S") },
          "the deeper command wins the shadowed sequence");
    check(resolved.value(QStringLiteral("Test/Save")).isEmpty(),
          "the shallow command loses the shadowed sequence in that context");
    resolved = shortcutRegistry->resolvedShortcuts({ QStringLiteral("window") });
    check(resolved.value(QStringLiteral("Test/Save")) == QList<QKeySequence> { key("Ctrl+S") },
          "the shallow command keeps its sequence outside the deeper context");

    // Canonicalize an override equal to the default back to no override.
    check(shortcutRegistry->setBindings(QStringLiteral("Test/Save"), QStringLiteral("window"), { key("Ctrl+Alt+S") }),
          "a window override can be set");
    check(shortcutRegistry->hasOverride(QStringLiteral("Test/Save"), QStringLiteral("window")),
          "the override is recorded");
    check(shortcutRegistry->setBindings(QStringLiteral("Test/Save"), QStringLiteral("window"), { key("Ctrl+S") }),
          "setting the default again is accepted");
    check(!shortcutRegistry->hasOverride(QStringLiteral("Test/Save"), QStringLiteral("window")),
          "setting the default removes the override");

    // Tombstone and reset.
    check(shortcutRegistry->setBindings(QStringLiteral("Test/Save"), QStringLiteral("window"), {}),
          "an empty list is accepted");
    check(shortcutRegistry->hasOverride(QStringLiteral("Test/Save"), QStringLiteral("window")),
          "an empty list over a default is a tombstone");
    check(sequences(QStringLiteral("Test/Save"), QStringLiteral("window")).isEmpty(),
          "a tombstone suppresses the default");
    check(shortcutRegistry->resetBinding(QStringLiteral("Test/Save"), QStringLiteral("window")),
          "resetBinding removes the tombstone");
    check(sequences(QStringLiteral("Test/Save"), QStringLiteral("window")) == QList<QKeySequence> { key("Ctrl+S") },
          "the default returns after a reset");

    check(shortcutRegistry->resetCommand(QStringLiteral("Test/Rename")),
          "resetCommand removes every override of a command");
    check(sequences(QStringLiteral("Test/Rename"), QStringLiteral("view:demo.ProjectView")).isEmpty(),
          "the command is back to no binding");

    // Schemes.
    const auto myKeysId = shortcutRegistry->copyScheme(QStringLiteral("default"), QStringLiteral("My Keys"));
    check(!myKeysId.isEmpty(), "copyScheme creates a user scheme");
    check(shortcutRegistry->schemes().size() == 2, "the user scheme is listed");
    check(shortcutRegistry->setActiveScheme(myKeysId), "the user scheme can be activated");
    check(shortcutRegistry->setBindings(QStringLiteral("Test/Rename"), QStringLiteral("view:demo.ProjectView"),
                                        { key("F3") }),
          "a binding can be added to the user scheme");
    check(shortcutRegistry->setActiveScheme(QStringLiteral("default")), "the default scheme can be activated again");
    check(sequences(QStringLiteral("Test/Rename"), QStringLiteral("view:demo.ProjectView")).isEmpty(),
          "the user scheme binding is not active in the default scheme");
    check(shortcutRegistry->setActiveScheme(myKeysId), "the user scheme can be reactivated");
    check(sequences(QStringLiteral("Test/Rename"), QStringLiteral("view:demo.ProjectView")) ==
              QList<QKeySequence> { key("F3") },
          "the user scheme binding is active again");

    check(shortcutRegistry->renameScheme(myKeysId, QStringLiteral("My Other Keys")), "a user scheme can be renamed");
    check(!shortcutRegistry->renameScheme(QStringLiteral("default"), QStringLiteral("Nope")),
          "the default scheme cannot be renamed");
    check(!shortcutRegistry->removeScheme(QStringLiteral("default")), "the default scheme cannot be removed");
    check(shortcutRegistry->removeScheme(myKeysId), "a user scheme can be removed");
    check(shortcutRegistry->activeScheme() == QStringLiteral("default"),
          "removing the active scheme falls back to default");

    // Action-set contexts are a second axis next to view types.
    check(shortcutRegistry->registerContext(
              { QStringLiteral("actionSet:debug"), QStringLiteral("Debug"), QStringLiteral("window") }),
          "an action-set context can be registered");
    check(shortcutRegistry->contextParent(QStringLiteral("actionSet:debug")) == QStringLiteral("window"),
          "an action-set context is a child of window");
    check(shortcutRegistry->contextDepth(QStringLiteral("actionSet:debug")) == 1,
          "an action-set context has depth one");
    check(
        shortcutRegistry->setBindings(QStringLiteral("Test/Rename"), QStringLiteral("actionSet:debug"), { key("F4") }),
        "a binding can live in an action-set context");
    resolved = shortcutRegistry->resolvedShortcuts({ QStringLiteral("window"), QStringLiteral("actionSet:debug") });
    check(resolved.value(QStringLiteral("Test/Rename")) == QList<QKeySequence> { key("F4") },
          "the action-set binding is active while the set is visible");
    check(shortcutRegistry->setBindings(QStringLiteral("Test/Save"), QStringLiteral("view:demo.ProjectView"),
                                        { key("F4") }),
          "a view binding can share a sequence with an action-set binding");
    const auto crossAxisConflicts = shortcutRegistry->conflictsFor(
        { QStringLiteral("Test/Rename"), QStringLiteral("actionSet:debug"), key("F4"), false });
    check(std::any_of(crossAxisConflicts.cbegin(), crossAxisConflicts.cend(),
                      [](const QcwKeyBinding& row)
    {
        return row.commandId == QStringLiteral("Test/Save") && row.contextId == QStringLiteral("view:demo.ProjectView");
    }),
          "conflictsFor sees the other axis");
    check(shortcutRegistry->resetBinding(QStringLiteral("Test/Save"), QStringLiteral("view:demo.ProjectView")),
          "the cross-axis view binding can be removed");

    // Plugin-declared schemes are read-only, survive reload, and can be used as a parent for a
    // user scheme; the copy's Reset Command falls back to the plugin's binding.
    QcwKeyScheme pluginScheme { QStringLiteral("plugin-emacs"), QStringLiteral("Plugin Emacs"),
                                QStringLiteral("default") };
    check(shortcutRegistry->registerScheme(
              pluginScheme,
              { QcwKeyBinding { QStringLiteral("Test/Rename"), QStringLiteral("window"), key("F6"), false } }),
          "a plugin scheme can be registered with bindings");
    check(shortcutRegistry->isPluginScheme(QStringLiteral("plugin-emacs")),
          "the plugin scheme is marked as plugin-defined");
    check(shortcutRegistry->setActiveScheme(QStringLiteral("plugin-emacs")), "the plugin scheme can be activated");
    check(sequences(QStringLiteral("Test/Rename"), QStringLiteral("window")) == QList<QKeySequence> { key("F6") },
          "the plugin scheme binding is active");
    check(!shortcutRegistry->setBindings(QStringLiteral("Test/Rename"), QStringLiteral("window"), { key("F7") }),
          "a plugin scheme is read-only");
    check(!shortcutRegistry->renameScheme(QStringLiteral("plugin-emacs"), QStringLiteral("Renamed")),
          "a plugin scheme cannot be renamed");
    check(!shortcutRegistry->removeScheme(QStringLiteral("plugin-emacs")),
          "a plugin scheme cannot be removed through removeScheme()");

    const auto childId = shortcutRegistry->copyScheme(QStringLiteral("plugin-emacs"), QStringLiteral("Plugin Child"));
    check(!childId.isEmpty(), "a plugin scheme can be copied into a user scheme");
    check(shortcutRegistry->setActiveScheme(childId), "the copied child scheme can be activated");
    check(shortcutRegistry->setBindings(QStringLiteral("Test/Rename"), QStringLiteral("window"), { key("F7") }),
          "the child scheme can override the plugin binding");
    check(sequences(QStringLiteral("Test/Rename"), QStringLiteral("window")) == QList<QKeySequence> { key("F7") },
          "the child override is active");
    check(shortcutRegistry->resetCommand(QStringLiteral("Test/Rename")), "Reset Command clears the child override");
    check(sequences(QStringLiteral("Test/Rename"), QStringLiteral("window")) == QList<QKeySequence> { key("F6") },
          "the child falls back to the plugin parent");
    check(shortcutRegistry->removeScheme(childId), "the copied child scheme can be removed");
    check(shortcutRegistry->setActiveScheme(QStringLiteral("plugin-emacs")),
          "the plugin scheme can be active across a reload");
    shortcutRegistry->reload();
    check(shortcutRegistry->isPluginScheme(QStringLiteral("plugin-emacs")), "reload preserves a plugin scheme");
    check(sequences(QStringLiteral("Test/Rename"), QStringLiteral("window")) == QList<QKeySequence> { key("F6") },
          "reload preserves the plugin scheme bindings");
    check(shortcutRegistry->unregisterScheme(QStringLiteral("plugin-emacs")), "a plugin scheme can be unregistered");
    check(shortcutRegistry->activeScheme() == QStringLiteral("default"),
          "unregistering the active plugin scheme falls back to default");

    // Persistence: write a binding, reload and observe it.
    check(shortcutRegistry->setBindings(QStringLiteral("Test/Rename"), QStringLiteral("window"), { key("Ctrl+Alt+R") }),
          "a window binding can be persisted");
    shortcutRegistry->reload();
    check(shortcutRegistry->bindings(QStringLiteral("Test/Rename"), QStringLiteral("window")) ==
              QList<QKeySequence> { key("Ctrl+Alt+R") },
          "reload restores the persisted binding");
    {
        QSettings settings { settingsPath, QSettings::IniFormat };
        const auto keys = settings.allKeys();
        bool found = false;
        for (const auto& settingsKey : keys)
        {
            if (settingsKey.contains(QStringLiteral("Test%2FRename@window")))
            {
                found = true;
                break;
            }
        }
        check(found, "the stored key is percent-encoded and flat", keys.join(QStringLiteral(", ")));
        check(settings.value(QStringLiteral("keys/schemes/default/bindings/Test%2FRename@window"))
                  .toString()
                  .contains(QStringLiteral("Ctrl+Alt+R")),
              "the stable keys group holds the binding");
    }

    // QSettings' in-process cache can make a write look durable without proving a restarted
    // process reads it. Verify the restart path in a child process instead of trusting the cache.
    {
        QProcess reader;
        reader.start(QCoreApplication::applicationFilePath(),
                     { QStringLiteral("--read-binding"), settingsPath });
        const bool started = reader.waitForStarted(10000);
        const bool finished = started && reader.waitForFinished(30000);
        const QString output = QString::fromLocal8Bit(reader.readAllStandardError());
        check(finished && reader.exitStatus() == QProcess::NormalExit && reader.exitCode() == 0,
              "a fresh process reloads the persisted binding", output.trimmed());
    }

    check(shortcutRegistry->setBindings(QStringLiteral("Test/Save"), QStringLiteral("window"), {}),
          "a tombstone can be persisted");
    shortcutRegistry->reload();
    check(shortcutRegistry->hasOverride(QStringLiteral("Test/Save"), QStringLiteral("window")) &&
              shortcutRegistry->bindings(QStringLiteral("Test/Save"), QStringLiteral("window")).isEmpty(),
          "reload keeps an explicit unbind");

    shortcutRegistry->resetAll();
    check(!shortcutRegistry->hasOverride(QStringLiteral("Test/Save"), QStringLiteral("window")),
          "resetAll clears the active scheme");

    // Context diagnostics.
    check(shortcutRegistry->contextLabel(QStringLiteral("window")) == QStringLiteral("Window"),
          "the built-in window context has a label");
    check(shortcutRegistry->contextParent(QStringLiteral("view:unknown.Type")) == QStringLiteral("view"),
          "an unregistered view context falls back to the view parent");
    check(shortcutRegistry->contextDepth(QStringLiteral("view:unknown.Type")) == 2,
          "an unregistered view context has view depth two");
    check(shortcutRegistry->isContextAncestor(QStringLiteral("window"), QStringLiteral("view:demo.ProjectView")),
          "window is an ancestor of a view context");
    check(shortcutRegistry->registerContext(
              { QStringLiteral("view:cycle"), QStringLiteral("Cycle"), QStringLiteral("view") }),
          "the cycle test context can be registered");
    check(!shortcutRegistry->registerContext(
              { QStringLiteral("view:cycle"), QStringLiteral("Cycle"), QStringLiteral("view:cycle") }),
          "a context cycle is rejected");

    std::fprintf(stderr, "%s (%d failure(s))\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
