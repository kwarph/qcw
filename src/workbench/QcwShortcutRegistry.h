// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "QcwGlobal.h"

#include <QHash>
#include <QKeySequence>
#include <QList>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QString>

QT_BEGIN_NAMESPACE

/**
 * @struct QcwShortcutContext
 * @brief One scope in which key bindings can participate.
 *
 * @details The built-in contexts form a chain: @c window (depth 0) is active in every window,
 * @c view (depth 1) while a view is current, and @c view:<type> (depth 2) while a view of that
 * type is current. The parent link is explicit: it is never parsed out of @p id.
 *
 * A context id is an opaque token. It must be non-empty, must not contain whitespace, control
 * characters or @c '@', and should contain @c '/' only when an application really needs a path
 * for display. The label is already translated when an application registers the context.
 *
 * @see QcwShortcutRegistry::registerContext(), QcwShortcutRegistry::viewContextId()
 */
struct QCW_EXPORT QcwShortcutContext
{
    /// Stable id, for example @c "window", @c "view" or @c "view:demo.ProjectView".
    QString id;

    /// Display label; the built-in labels are supplied by the registry.
    QString label;

    /// Parent context id; empty for the root @c "window".
    QString parentId;
};

/**
 * @struct QcwKeyScheme
 * @brief A named set of user binding overrides.
 *
 * @details The built-in @c default scheme is always present and cannot be removed or renamed.
 * Its name is supplied by the registry and follows the UI language. A user scheme stores only
 * the overrides the user made; the command declarations remain the fallback for every scheme.
 * A plugin-declared scheme is read-only and stores its bindings in memory; users copy it to a
 * user scheme before editing. A scheme may name a @c parentId; its effective cells walk that
 * chain and stop at the first scheme that has an entry for the cell.
 */
struct QCW_EXPORT QcwKeyScheme
{
    /// Stable scheme id; @c "default" is reserved.
    QString id;

    /// Display name. The built-in scheme's name is translated by the registry.
    QString name;

    /// Parent scheme id, or empty for an independent scheme. The default scheme has no parent.
    QString parentId;
};

/**
 * @struct QcwKeyBinding
 * @brief One effective or overridden binding row, as the Keys page shows it.
 *
 * @details @c bindings(commandId) expands a command into one row per effective sequence, one
 * row with an empty sequence for an explicit unbind, and one placeholder row when the command
 * has no binding at all. @c userDefined distinguishes an override/tombstone from the declared
 * default.
 */
struct QCW_EXPORT QcwKeyBinding
{
    /// The command the row binds.
    QString commandId;

    /// The context (When) of the row.
    QString contextId;

    /// The sequence; empty for an unbound placeholder or tombstone row.
    QKeySequence sequence;

    /// True when this row comes from a user override or tombstone.
    bool userDefined { false };
};

/**
 * @class QcwShortcutRegistry
 * @brief The process-wide key binding store and resolver.
 *
 * @details The registry owns the user layer of the command shortcuts. It stores named schemes,
 * binding overrides and explicit unbinds, persists them under @c general/keys in
 * @c QcwSettings, and resolves the sequences a window should apply for its active context chain.
 * The command catalog itself stays in @c QcwCommandRegistry; the declared
 * @c QcwCommandInfo::defaultShortcut is the @c window binding every scheme starts from.
 *
 * The class is a singleton: a second instance would never be seen because call sites use the
 * @c shortcutRegistry macro. It stores copies of its data, owns no QAction or handler, and is
 * GUI-thread only.
 *
 * @par Loading
 * Stored bindings are read by @c reload(), not by a lazy getter. @c QcwWorkbench::initialize()
 * calls it after installing the settings provider and before plugins and windows are created;
 * @c QcwKeysPreferencesPage::loadSettings() calls it after a preferences import. A host that
 * does not use @c QcwWorkbench and wants stored bindings must call it itself.
 *
 * @par Resolution
 * @c resolvedShortcuts() takes the active context chain and returns, for every catalogued
 * command, the sequences that should be applied. A binding in a deeper active context wins over
 * the same sequence in an ancestor; a same-depth conflict between two commands drops the
 * sequence for both, which mirrors Qt's ambiguous-shortcut behavior. A widget action is not a
 * command and is not resolved here; an application that wants one of those in the Keys page maps
 * it to a command.
 *
 * @note The registry is not thread-safe and belongs to the GUI thread.
 * @see QcwCommandRegistry, QcwCommandInfo, QcwWindow, QcwKeysPreferencesPage
 */
class QCW_EXPORT QcwShortcutRegistry : public QObject
{
    Q_OBJECT

public:
    /// Builds the registry; @c instance() is the only intended way to get one.
    QcwShortcutRegistry(QObject* parent = nullptr);

    /// Returns the process-wide registry, creating it on first call.
    static QcwShortcutRegistry* instance();

    // --- contexts ----------------------------------------------------------------

    /**
     * @brief Registers or replaces a context.
     * @return False when @p context has an invalid id, a missing parent or a parent cycle.
     * @details The last registration wins, so an application can re-register translated labels
     *          on a language change. The built-in @c window and @c view contexts are created
     *          eagerly and cannot be removed.
     */
    bool registerContext(const QcwShortcutContext& context);

    /// Every registered context, ordered by depth, then label/id.
    QList<QcwShortcutContext> contexts() const;

    /// The display label of @p contextId; the id itself when it is unknown.
    QString contextLabel(const QString& contextId) const;

    /// The parent of @p contextId; empty for an unknown context or the root.
    QString contextParent(const QString& contextId) const;

    /// The depth of @p contextId; 0 for an unknown context.
    int contextDepth(const QString& contextId) const;

    /// True when @p ancestor is @p descendant or one of its ancestors.
    bool isContextAncestor(const QString& ancestor, const QString& descendant) const;

    /// The context id for a view type: @c "view:" + @p viewType.
    static QString viewContextId(const QString& viewType);

    /// The context id for an action set: @c "actionSet:" + @p actionSetId.
    static QString actionSetContextId(const QString& actionSetId);

    // --- schemes -----------------------------------------------------------------

    /// Every scheme; @c default comes first, then user schemes by name.
    QList<QcwKeyScheme> schemes() const;

    /// The active scheme id; @c "default" when nothing else is stored.
    QString activeScheme() const;

    /// Switches the active scheme; false for an unknown id.
    bool setActiveScheme(const QString& schemeId);

    /// Copies @p sourceId's overrides into a new scheme; returns the new id, or empty on failure.
    QString copyScheme(const QString& sourceId, const QString& name);

    /// Renames a user scheme; false for @c default, an unknown id or a duplicate name.
    bool renameScheme(const QString& schemeId, const QString& name);

    /// Removes a user scheme; false for @c default, an unknown or a plugin-declared scheme.
    bool removeScheme(const QString& schemeId);

    /**
     * @brief Declares an in-memory plugin scheme, optionally with its initial bindings.
     * @return False for an invalid id, the reserved @c default id, a missing/cyclic parent, or
     *         an invalid binding context.
     *
     * @details Re-registering the same id replaces the scheme and its bindings, so a plugin can
     * re-register translated names on a language change. Plugin schemes survive
     * @c reload() (which only replaces the persisted user schemes) and are read-only in the
     * Keys page: a user copies one before editing it. Call @c unregisterScheme() from tests or
     * when a plugin is unloaded.
     */
    bool registerScheme(const QcwKeyScheme& scheme, const QList<QcwKeyBinding>& bindings = {});

    /// Removes a plugin-declared scheme; false for a user or unknown scheme. Intended for tests
    /// and plugin teardown; production plugins usually live for the whole process.
    bool unregisterScheme(const QString& schemeId);

    /// True when @p schemeId was declared through registerScheme().
    bool isPluginScheme(const QString& schemeId) const;

    // --- bindings ----------------------------------------------------------------

    /// The effective rows for @p commandId, including defaults and unbound placeholders.
    QList<QcwKeyBinding> bindings(const QString& commandId) const;

    /// The effective sequences for one @p commandId and @p contextId.
    QList<QKeySequence> bindings(const QString& commandId, const QString& contextId) const;

    /// The command's declared default shortcut; empty when it has none or is not catalogued.
    QKeySequence defaultShortcut(const QString& commandId) const;

    /// True when the active scheme has a user entry for @p commandId in @p contextId.
    bool hasOverride(const QString& commandId, const QString& contextId) const;

    /**
     * @brief Replaces the user list of one @p commandId/@p contextId cell.
     * @return False for an invalid id, an unknown context or a same-context conflict with
     *         another command.
     *
     * @details The list is normalized (duplicates and empty sequences removed). A list equal to
     * the declared default removes the override; an empty list over a non-empty default stores a
     * tombstone; an empty list over no default removes the override. A list that shadows a
     * binding in an ancestor context is allowed; a same-context duplicate is rejected.
     */
    bool setBindings(const QString& commandId, const QString& contextId, const QList<QKeySequence>& sequences);

    /// Removes one user entry; false when there is none. Emits @c shortcutsChanged() on change.
    bool resetBinding(const QString& commandId, const QString& contextId);

    /// Removes every user entry of @p commandId in the active scheme.
    bool resetCommand(const QString& commandId);

    /// Removes every user entry of the active scheme.
    void resetAll();

    // --- resolution and diagnostics ----------------------------------------------

    /**
     * @brief Resolves the active context chain into the sequences of every catalogued command.
     * @param activeContextIds The active contexts, normally @c window plus @c view plus
     *        @c view:&lt;type&gt;. Ancestors are added by the registry.
     * @return One entry per catalogued command; commands with no active binding map to an empty
     *         list. A same-depth conflict is dropped from both commands and logged once.
     */
    QHash<QString, QList<QKeySequence>> resolvedShortcuts(const QStringList& activeContextIds) const;

    /// The other rows that share @p binding's sequence in a comparable context.
    QList<QcwKeyBinding> conflictsFor(const QcwKeyBinding& binding) const;

    /// The catalogued commands whose effective binding at @p contextId uses @p sequence.
    QStringList
    commandsUsing(const QKeySequence& sequence, const QString& contextId, const QString& excludeCommandId = {}) const;

    // --- persistence -------------------------------------------------------------

    /// Re-reads every scheme and the active scheme's bindings from @c QcwSettings.
    void reload();

signals:
    /// The effective binding set or the active scheme changed.
    void shortcutsChanged();

    /// The scheme list or a scheme name/active id changed.
    void schemesChanged();

    /// A context was registered or its label/parent changed.
    void contextsChanged();

private:
    static QString bindingKey(const QString& commandId, const QString& contextId);

    QList<QKeySequence> effectiveBindings(const QString& commandId, const QString& contextId) const;
    QList<QKeySequence>
    effectiveBindingsForScheme(const QString& commandId, const QString& contextId, const QString& schemeId) const;
    QList<QKeySequence> declaredDefaultList(const QString& commandId) const;
    void insertBuiltinContexts();
    QString makeSchemeId(const QString& name) const;
    bool schemeNameExists(const QString& name, const QString& excludeId = {}) const;
    QString schemeParent(const QString& schemeId) const;
    void persistBindings(const QString& schemeId,
                         const QString& commandId,
                         const QString& contextId,
                         const QList<QKeySequence>& sequences,
                         bool remove);
    void persistSchemeName(const QString& schemeId, const QString& name);
    void persistSchemeParent(const QString& schemeId, const QString& parentId);
    void removeSchemeGroup(const QString& schemeId);

    QMap<QString, QcwShortcutContext> mContexts;
    QMap<QString, QcwKeyScheme> mSchemes;
    QMap<QString, QMap<QString, QList<QKeySequence>>> mSchemeBindings;
    QMap<QString, QcwKeyScheme> mPluginSchemes;
    QMap<QString, QMap<QString, QList<QKeySequence>>> mPluginBindings;
    QString mActiveScheme { QStringLiteral("default") };
    mutable QSet<QString> mWarnedConflicts;
};

/// Shorthand for QcwShortcutRegistry::instance().
#ifndef shortcutRegistry
#define shortcutRegistry QcwShortcutRegistry::instance()
#endif

QT_END_NAMESPACE
