// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

// Checks QcwShortcutRegistry: defaults, overrides, tombstones, context precedence,
// conflicts, schemes, persistence and reload.

#include "QcwCommandRegistry.h"
#include "QcwSettings.h"
#include "QcwShortcutRegistry.h"

#include <QApplication>
#include <QFile>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>

#include <cstdio>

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

    registerCommand("Test/Save", "Save", key("Ctrl+S"));
    registerCommand("Test/SaveAs", "Save As", key("Ctrl+Shift+S"));
    registerCommand("Test/Rename", "Rename", QKeySequence());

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
