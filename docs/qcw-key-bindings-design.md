# QCW Key Bindings, Schemes and Contexts Design

- Status: Phase 1 implemented 2026-11-29; Phase 2 implemented 2026-11-29
- Scope: `workbench` module — `QcwShortcutRegistry`, `QcwKeysPreferencesPage`, `QcwWindow`,
  `QcwCommandPalette`, `QcwWorkbench`, plus the public command metadata docs
- Goal: make command shortcuts user-configurable without changing what a command is, which
  handler answers it, or how `QcwWindow` resolves handlers
- Reference: Eclipse IDE's **General > Keys** page and its command/binding/scheme/context model
- Phases: Phase 1 (core model and Keys page) and Phase 2 (filters, export, key assist, action sets, plugin schemes)
  are listed in §9

---

## 1. Why

Today a command has exactly one shortcut, and that shortcut is a declaration:

- `QcwCommandInfo::defaultShortcut` is the only source — [QcwCommand.h](../src/workbench/QcwCommand.h).
- `QcwWindow::commandAction()` copies it onto the command `QAction` —
  [QcwWindow.cpp](../src/workbench/QcwWindow.cpp) (`commandAction()`, around line 1177).
- `QcwWindowPrivate::createShortcutCommandActions()` creates an action eagerly for every command
  whose default is non-empty; `syncCommandActionLabels()` writes the default back after a command
  is re-registered.
- The command palette reads the action's shortcut, or the catalog's default when no action
  exists — [QcwCommandPalette.cpp](../src/workbench/QcwCommandPalette.cpp).
- The built-in defaults are registered in
  [QcwBuiltinCommands.cpp](../src/workbench/QcwBuiltinCommands.cpp), and applications and plugins
  add their own through `commandRegistry->registerCommand()`.

That model has four gaps:

1. **No user layer.** A user cannot change a key, remove it, or restore it.
2. **One global shortcut per command.** There is no way to say "F2 renames in the project view,
   but does something else in the editor".
3. **No collision handling.** Two commands may carry the same key; Qt then reports an ambiguous
   shortcut and neither fires.
4. **No management surface.** There is no catalog view, no conflict view, no scheme, no export.

A command's catalog entry is a *declaration*: what the command is called, what it does in
principle, and what key the code suggests. A user's key binding is *preference*. They must not be
the same field, and the user layer must survive the language-change re-registration and plugin
reloads that replace catalog entries.

Eclipse's Keys page separates the concepts into three axes — **scheme**, **context** ("When") and
**binding** — and this design adopts those three axes, in a deliberately smaller form.

---

## 2. Goals and non-goals

### 2.1 Goals

1. A process-wide `QcwShortcutRegistry` that stores user overrides and resolves the shortcuts a
   window should apply.
2. Named **key schemes** (`Default` plus user-created schemes) with copy, rename and delete.
3. **Contexts** that scope a binding to `window`, any `view`, or one concrete view type; contexts
   form a chain, and a deeper context wins.
4. **Multiple bindings per command**, including several keys in the same context.
5. A **Keys** preferences page modelled on Eclipse: scheme selector, filterable table, detail
   editor, conflict list, copy/unbind/restore, restore defaults.
6. Persistence in `QcwSettings`, with a human-readable, forward-compatible key layout.
7. Immediate application to every open window; no restart and no Apply button.
8. A public C++ API so an application can set, query and reset bindings without the page.
9. No ABI change to `QcwCommandInfo`, no change to handler resolution, no plugin rebuild.

### 2.2 Non-goals

- **No `enabledWhen` / `visibleWhen` expression engine.** A context only decides whether a key
  binding participates in resolution. Whether a command is enabled, visible or checked remains
  `QcwCommandHandler`'s answer, and which handler answers remains
  `QcwWindow::resolveHandler()`'s scope order. This preserves the non-goal already recorded in
  [`qcw-command-menu-design.md`](qcw-command-menu-design.md).
- **Multi-axis contexts are Phase 2.** `actionSet:*` (Debug mode, for example) is active
  in several branches at once. Phase 1 uses a single chain (`window → view → view:<type>`) so the
  together with the view chain; the same-depth conflict rule covers the second axis.
- **No bindings for arbitrary view-owned `QAction`s.** A command is the unit. A view that wants a
  configurable key exposes the operation as a command and lets its handler answer it; the demo's
  context-menu actions are not part of this design. This includes QCW's own `QcwTableView` and
  `QcwTreeView`: their context-menu actions are local like `QPlainTextEdit`'s, and they do not
  register commands or read this registry. An application that wants one of them in the Keys page
  registers a command and maps its handler to the widget action; see
  [`qcw-table-tree-views-design.md`](qcw-table-tree-views-design.md) §10.1.
- **No per-window or per-perspective bindings.** Bindings are process-wide; context selects the
  active subset per window.
- **No Apply/Cancel.** `QcwPreferencesPage` pages apply as the user edits
  ([QcwPreferencesPage.h](../src/preferences/QcwPreferencesPage.h)). The Keys page follows that
  contract. Only *Restore Defaults* asks for confirmation, because it is destructive.
- **Key assist is Phase 2.** "Show key binding when a command is invoked" uses an application
  event filter to record the last input source and a small non-activating overlay.
- **No CSV import.** Eclipse's export is report-only; the framework's Preferences export/import
  already covers full settings backup.

---

## 3. Model

### 3.1 The three axes

```
scheme (Default, My Keys, ...)
  × context (window, view, view:demo.ProjectView, ...)
  × command (File/save, Edit/rename, ...)
  → an ordered list of QKeySequence
```

A **binding** is one sequence in that list. The page shows one row per binding. A command may
therefore appear several times: once under `Window`, once under `Project View`, and twice under
the same context if the user assigned two keys.

### 3.2 Command declarations stay where they are

`QcwCommandInfo` does not change:

- `defaultShortcut` remains the declaration's suggested default.
- A default is interpreted as a binding in the `window` context.
- The catalog still never holds handlers, and a user binding never changes which handler runs.
- `QcwCommandRegistry::commandsChanged()` keeps its current meaning: metadata was added,
  replaced or removed.

This is why the feature needs a second registry rather than a field on `QcwCommandInfo`. A field
would change the struct layout (an ABI break for every plugin), and re-registration during a
language change would have to merge "declared shortcut" with "user shortcut" on every call.

### 3.3 Contexts

A context is a scope in which a binding is allowed to participate. Phase 1 has one chain:

```
window                 "Window"        depth 0; active in every QCW window
└── view               "View"          depth 1; active while a view is current
    ├── view:demo.ProjectView   "Project View"   depth 2
    └── view:demo.TextEditor    "Text Editor"    depth 2
```

Rules:

- `window` is always active. It is where the command's `defaultShortcut` lives.
- `view` is active while the window has a current view.
- `view:<type>` is active while the current view's `QcwView::type()` equals `<type>`.
- Only one `view:<type>` is active at a time, because only one view is current. Two different
  view types therefore never collide with each other; they may reuse the same key freely.
- A binding in a deeper active context wins over the same sequence in an ancestor. This is the
  Eclipse rule "bindings from child contexts override bindings from parent contexts".
- A `view:<type>` context is *activated* by the view type, whether or not it was registered.
  Registration only supplies a display label and a parent, which is what makes it selectable in
  the Keys page. An unregistered `view:<type>` id is treated as a child of `view` (depth 2) for
  resolution purposes.

Context ids are **opaque tokens**, not command-style path ids:

- `window`
- `view`
- `view:<viewType>` — `QcwShortcutRegistry::viewContextId()` produces this form.
- `actionSet:<id>` is active while the current perspective lists that action set; it is a
  second axis next to `view:<type>`.

The parent link is explicit in `QcwShortcutContext::parentId`; it is never parsed out of the id.
This keeps the command id convention ("a dot qualifies, a slash walks a hierarchy") untouched:
contexts have their own namespace and their own registration API. Ids are case-sensitive, must be
non-empty, must not contain whitespace, control characters or `@` (the settings-key separator),
and should not contain `/` (encoded in settings anyway, but discouraged).

Built-in contexts are resolved by id, so their labels can follow the UI language:

| id | label |
|---|---|
| `window` | Window |
| `view` | View |

Application and plugin contexts carry an already-translated label and are re-registered on a
language change by their owner, exactly like command labels.

### 3.4 Schemes

- Scheme `default` always exists and cannot be renamed or deleted.
- The `Default` scheme is editable: its user overrides are stored like any other scheme's.
- A user scheme is a **delta over the command defaults**, not a snapshot. It stores only the
  `(command, context) → sequences` overrides the user made in that scheme.
- `Copy Scheme...` copies the active scheme's override map into a new scheme. It does not copy the
  command catalog, so later plugin defaults still flow into the copy.
- Switching the active scheme changes every window immediately.
- A scheme may name a `parentId`; the effective value walks that chain and stops at the first
  scheme with an entry for the cell. Plugin-declared schemes are read-only and are copied into a
  user scheme before editing.

### 3.5 Bindings, tombstones and defaults

For a `(command, context)` cell:

| Stored state | Meaning | Effective sequences |
|---|---|---|
| no key | follow the declaration | the default, if this context is `window`; otherwise none |
| `["Ctrl+S"]` | user override | `Ctrl+S` |
| `["Ctrl+S","Ctrl+Shift+S"]` | user override, two keys | both |
| `[]` | explicit unbind (tombstone) | none |

A user cell **replaces** the default cell; it does not append to it. To keep the default and add a
second key, the page reads the effective list first and writes `["Ctrl+S","Ctrl+Shift+S"]`. This
matches what the user sees: editing a default row's Binding field changes that binding, while
`Copy Command` adds another row.

### 3.6 Resolution and conflicts

The window computes its active context chain, then asks the registry for the resolved shortcut
list of every command:

```
active = [window]
if current view:
    active += [view]
    if view->type() is not empty:
        active += [view:<type>]
```

For each command:

1. For each context in `active`, take the effective sequence list.
2. Record each sequence with the context's depth; if the same sequence appears at several depths,
   keep the deepest.
3. A command may end up with several sequences, for example `Ctrl+S` from `window` and
   `Ctrl+Shift+S` from `view:demo.TextEditor`.

Across commands:

4. For each sequence, find the maximum depth among all commands that claim it.
5. If exactly one command claims it at that depth, that command gets the sequence.
6. If several commands claim it at the same maximum depth, it is a **hard conflict**: none of them
   gets the sequence while that context chain is active, and the window logs one warning per
   conflicting pair.

Consequences:

| Situation | Result |
|---|---|
| `Save` = `Ctrl+S` in `window`, `Rename` = `F2` in `view:demo.ProjectView` | In Project View both work; elsewhere `Save` works and `Rename` has no key |
| `Save` = `Ctrl+S` in `window`, `Rename` = `Ctrl+S` in `view:demo.ProjectView` | In Project View the deeper `Rename` wins and `Save`'s `Ctrl+S` is shadowed; elsewhere `Save` works |
| `Rename` = `Ctrl+S` in `view:demo.ProjectView`, `Delete` = `Ctrl+S` in `view:demo.TextEditor` | No conflict: the two views are never current together |
| `Save` and `Print` both = `Ctrl+S` in `window` | Hard conflict; neither fires; the page marks both `C` |
| Same command has `Ctrl+S` in `window` and `view:demo.ProjectView` | One sequence ends up on the action; the deeper context wins, no conflict |

A deeper binding shadows an ancestor even when the deeper command's handler happens to be
disabled in that view. That is the same behaviour as Eclipse; the Keys page documents it in the
conflict panel, and the user resolves it by not binding the same key in a narrower context.

The page's conflict rules match the runtime rules:

- Writing a binding that equals a binding of a **different command in the same context** is
  rejected.
- Writing a binding that equals a binding of a different command in an **ancestor or descendant**
  context is allowed, but the page warns that one will shadow the other.
- Contexts in different view branches are independent and produce no warning.

---

## 4. Data structures and public API

### 4.1 Value types

```cpp
struct QCW_EXPORT QcwShortcutContext
{
    QString id;        // "window", "view", "view:demo.ProjectView"
    QString label;     // display label; built-ins may leave it empty
    QString parentId;  // "" for "window"; "window" for "view"; "view" for a view type
};

struct QCW_EXPORT QcwKeyScheme
{
    QString id;        // "default" or a generated user id
    QString name;      // display name; "Default" is supplied by the page, not stored
    QString parentId;  // optional inheritance parent; empty for an independent scheme
};

struct QCW_EXPORT QcwKeyBinding
{
    QString commandId;
    QString contextId;
    QKeySequence sequence;   // empty for an unbound row/tombstone placeholder
    bool userDefined { false };
};
```

`QcwKeyBinding` is a **view row**, not a storage record. It is produced by
`QcwShortcutRegistry::bindings(commandId)`:

- one row per effective sequence;
- one row with an empty sequence and `userDefined == true` for an effective tombstone, so the
  page can show "unbound (user)" and offer Restore;
- one row with an empty sequence and `userDefined == false` for a command that has no binding at
  all, so the page can offer a place to type one.

### 4.2 `QcwShortcutRegistry`

`QcwShortcutRegistry` is a `QObject` singleton, built with `Q_GLOBAL_STATIC` and reached through
the `shortcutRegistry` macro, like the other registries. It owns no objects; it stores copies of
the context, scheme and binding data and persists through `QcwSettings`. It is GUI-thread only.

```cpp
class QCW_EXPORT QcwShortcutRegistry : public QObject
{
    Q_OBJECT
public:
    QcwShortcutRegistry(QObject* parent = nullptr);  // instance() is the intended access
    static QcwShortcutRegistry* instance();

    // --- contexts ----------------------------------------------------------------
    bool registerContext(const QcwShortcutContext& context);
    QList<QcwShortcutContext> contexts() const;
    QString contextLabel(const QString& contextId) const;
    QString contextParent(const QString& contextId) const;
    int contextDepth(const QString& contextId) const;
    bool isContextAncestor(const QString& ancestor, const QString& descendant) const;
    static QString viewContextId(const QString& viewType);  // "view:" + viewType
    static QString actionSetContextId(const QString& actionSetId);  // "actionSet:" + id

    // --- schemes -----------------------------------------------------------------
    QList<QcwKeyScheme> schemes() const;          // Default first, then by name
    QString activeScheme() const;                 // "default" when nothing else is stored
    bool setActiveScheme(const QString& schemeId);
    QString copyScheme(const QString& sourceId, const QString& name);  // new id, empty on failure
    bool renameScheme(const QString& schemeId, const QString& name);
    bool removeScheme(const QString& schemeId);   // refuses "default" and plugin schemes
    bool registerScheme(const QcwKeyScheme& scheme,
                        const QList<QcwKeyBinding>& bindings = {});  // plugin, read-only
    bool unregisterScheme(const QString& schemeId);
    bool isPluginScheme(const QString& schemeId) const;

    // --- bindings (active scheme) ------------------------------------------------
    QList<QcwKeyBinding> bindings(const QString& commandId) const;
    QList<QKeySequence> bindings(const QString& commandId, const QString& contextId) const;
    QKeySequence defaultShortcut(const QString& commandId) const;
    bool hasOverride(const QString& commandId, const QString& contextId) const;
    bool setBindings(const QString& commandId, const QString& contextId,
                     const QList<QKeySequence>& sequences);
    bool resetBinding(const QString& commandId, const QString& contextId);
    bool resetCommand(const QString& commandId);
    void resetAll();

    // --- resolution and diagnostics ----------------------------------------------
    QHash<QString, QList<QKeySequence>>
    resolvedShortcuts(const QStringList& activeContextIds) const;

    QList<QcwKeyBinding> conflictsFor(const QcwKeyBinding& binding) const;
    QStringList commandsUsing(const QKeySequence& sequence, const QString& contextId,
                              const QString& excludeCommandId = {}) const;

    // --- persistence -------------------------------------------------------------
    void reload();

signals:
    void shortcutsChanged();
    void schemesChanged();
    void contextsChanged();
};
```

### 4.3 Semantics

`registerContext()`:

- Replaces the label and parent of an existing id (last registration wins), so an application can
  re-register translated labels on a language change.
- Rejects an empty id, an id containing whitespace/control characters/`@`, and a parent that does
  not exist. A parent cycle is rejected.
- Built-ins `window` and `view` are registered on first use and cannot be removed.

`setBindings(commandId, contextId, sequences)`:

- Rejects an empty or syntactically invalid command id, and an unknown context. It does not
  require the command to be catalogued yet: an application may stage a binding before the plugin
  that registers the command has loaded, and the binding becomes effective when the command
  appears. Conflict checks can only see catalogued commands; a later registration that introduces
  a same-context conflict is reported by the Keys page and suppressed at runtime.
- Normalises the list: removes duplicates, drops empty sequences.
- If the context is `window` and the list equals the declared default list, the user entry is
  removed (back to "follow the default").
- If the list is empty and the context has a default binding, the empty list is stored as a
  tombstone.
- If the list is empty and the context has no default, the entry is removed.
- Rejects a hard conflict with another command in the same context. It allows shadowing an
  ancestor/descendant; the page pre-checks this and warns.
- Writes the scheme's binding key immediately and emits `shortcutsChanged()`.

`resetBinding()` removes one user entry. `resetCommand()` removes all user entries for one command.
`resetAll()` removes every entry of the active scheme. All three emit `shortcutsChanged()` when
something changed.

`resolvedShortcuts()` does not depend on the scheme object beyond reading the active scheme's
overrides. It never mutates state and is safe to call on every view change. The returned map
contains an entry for every catalogued command; a command with no active binding maps to an empty
list. The caller supplies the complete active context chain, as `QcwWindow` does in §6.1; the
registry does not guess which contexts are active.

`conflictsFor()` returns the other effective bindings whose context is the same as, an ancestor
of, or a descendant of the given binding's context and whose sequence equals the given sequence.
The same command is excluded. This is what fills the Conflicts table and the `C` flag.

`registerScheme()` validates the id and parent, groups the optional bindings by cell and replaces
a previous plugin declaration with the same id. Plugin schemes are not persisted. `reload()`
re-reads the persisted user schemes, re-adds the plugin schemes and emits
`schemesChanged()` followed by `shortcutsChanged()`, so every consumer re-reads the store. It is
**not** called lazily by getters. The explicit call sites are:

- `QcwWorkbench::initialize()`, after `QcwSettings::initialize()` and
  `QcwAppearancePreferencesPage::applyStoredSettings()`, before plugins and windows are created;
- `QcwKeysPreferencesPage::loadSettings()`, which is also what applies settings after a
  preferences import;
- a host that does not use `QcwWorkbench` and wants stored bindings applied.

Without a `reload()` call the registry answers from the declarations only. This is deliberate: a
standalone `QcwWindow` in a test process must not depend on the developer's real
`QcwSettings.ini`.

### 4.4 Signals

| Signal | Meaning |
|---|---|
| `shortcutsChanged()` | The effective binding set of the active scheme changed, or the active scheme changed. Windows re-resolve; the page rebuilds. |
| `schemesChanged()` | The scheme list, a scheme name, or the active scheme id changed. |
| `contextsChanged()` | A context was registered or its label/parent changed. |

`setActiveScheme()` emits both `schemesChanged()` and `shortcutsChanged()`; deleting the active
scheme emits `schemesChanged()` and `shortcutsChanged()` after switching to `default`.

### 4.5 Singleton and ownership notes

- This is the single global instance; a second one would never be seen because call sites use the
  `shortcutRegistry` macro.
- It stores copies; it never owns a `QAction`, handler or window.
- It is not thread-safe and belongs to the GUI thread.
- It must be documented next to the other registries in [`AGENTS.md`](../AGENTS.md), as the
  twelfth singleton and under the "Copies — owns nothing" ownership model.

---

## 5. Persistence

### 5.1 Layout

All data lives below the `general/keys` store group. The page itself is registered under the
top-level `keys` group, so moving it out of the General branch does not move existing bindings:

```ini
[general/keys]
scheme=default

[general/keys/schemes/default/bindings]
File%2Fsave@window=["Ctrl+S"]
File%2Fsave@view%3Ademo.TextEditor=["Ctrl+Shift+S"]
Edit%2Fcopy@window=[]

[general/keys/schemes/my-keys]
name=My Keys
parent=default

[general/keys/schemes/my-keys/bindings]
Edit%2Frename@view%3Ademo.ProjectView=["F2","Shift+F2"]
```

- `scheme` is the active scheme id; absent means `default`.
- `schemes/<id>/name` is a user scheme's display name. The built-in `default` scheme has no name
  record; its label is translated by the page.
- `schemes/<id>/parent` is optional; it names the scheme whose entries fill in cells this scheme
  does not override. Plugin schemes are in-memory and never write this group.
- `schemes/<id>/bindings` holds one key per `(command, context)` cell.
- A missing binding key means "follow the declaration".
- `[]` is a tombstone.
- A non-empty JSON array is the user list, in display order.

### 5.2 Encoding

The settings key of a cell is

```
encode(commandId) + "@" + encode(contextId)
```

- `encode()` is percent-encoding (`QUrl::toPercentEncoding`), so `/`, `:`, `%` and any other
  reserved character are reversible and the key stays flat in INI.
- `@` is not produced by `encode()` and is rejected in context ids; command ids cannot contain it
  (`QcwIdUtils` allows letters, digits, `.`, `/`, `_`, `-`). Splitting a stored key at the first
  `@` is therefore unambiguous.
- Example: `File/save` + `window` → `File%2Fsave@window`;
  `Edit/rename` + `view:demo.ProjectView` → `Edit%2Frename@view%3Ademo.ProjectView`.
- A flat key set is what lets `childKeys()` enumerate a scheme's bindings in one pass. Storing
  the raw command id would make QSettings treat its `/` as subgroup separators.

### 5.3 Value format

A value is a JSON array of `QKeySequence::PortableText` strings, for example `["Ctrl+S"]`.
Portable text is platform-independent and survives a shared or hand-edited file; the UI displays
`QKeySequence::NativeText`.

Why not a list of settings sub-keys? A JSON array keeps one cell in one value, preserves the order
the user chose, and supports the "Copy Command" case without inventing stable binding ids. The
implementation uses `QJsonDocument` from Qt Core; no new dependency.

### 5.4 Scheme ids

- `default` is reserved.
- A user scheme id is generated from its name: lowercase ASCII letters, digits and `-`, prefixed
  with `scheme-`; an existing id gets a numeric suffix. If the name yields no usable characters,
  `scheme-<n>` is used.
- The display name is stored separately, so renaming a scheme only rewrites `name`, not the
  binding keys.
- `copyScheme()` creates a user scheme whose `parentId` is the source scheme and copies the
  source's own binding map into the new group. The copy therefore starts with the same effective
  bindings and Reset Command falls back to the source. It does not copy the active-scheme key; the
  caller decides whether to switch.
- Plugin schemes are declared with `registerScheme()` and are read-only; `removeScheme()` refuses
  them and `unregisterScheme()` removes only a plugin scheme. `reload()` replaces the persisted
  user schemes but keeps the plugin maps.

### 5.5 Corruption and forward compatibility

- A missing group/key is normal, not an error.
- Invalid JSON, a non-array value, an entry that is not a string, or an unparsable portable
  sequence is ignored with one `qWarning` per key; the rest of the scheme still loads and the
  affected cell falls back to the declaration.
- Unknown schemes, unknown commands and unknown contexts are kept in memory but not shown by the
  page. A command that is registered later picks its binding up; a context that is registered
  later becomes selectable.
- `reload()` must not rewrite or delete data it does not understand.
- Writes use a fresh `QcwSettings::get()` object per operation and never cache it, following the
  settings convention in [`AGENTS.md`](../AGENTS.md).

### 5.6 Scope

Bindings are process-wide, like themes and language, because they modify the command actions of
every window. The Keys page therefore reads and writes `QcwSettings::get()` directly and ignores
the provider installed by `QcwPreferencesWidget`, exactly like
`QcwAppearancePreferencesPage`. A project-scoped preferences dialog must not include this page:
its edits would still change the global configuration.

---

## 6. `QcwWindow` integration

### 6.1 Active contexts

`QcwWindowPrivate::activeShortcutContexts()` returns:

```cpp
QStringList contexts { QStringLiteral("window") };
if (auto* view = owner->currentView())
{
    contexts.append(QStringLiteral("view"));
    if (!view->type().isEmpty())
    {
        contexts.append(QcwShortcutRegistry::viewContextId(view->type()));
    }
}
return contexts;
```

No perspective or action-set context is added in Phase 1.

### 6.2 One resolution pass per sync

`QcwWindowPrivate::syncCommandShortcuts()`:

1. calls `shortcutRegistry->resolvedShortcuts(activeShortcutContexts())` once;
2. iterates `commandRegistry->commands()`;
3. for every command with a non-empty resolved list:
   - gets the existing `QAction*` from `commandQactions`, creating it through `commandAction()`
     only when needed;
   - calls `action->setShortcuts(list)`;
   - ensures the action is in the window's own action list (see §6.3);
4. for every command with an empty list:
   - clears the action's shortcuts;
   - removes it from the window's action list, without removing it from menus or tool bars.

`QAction::setShortcuts()` takes the list; an empty list is applied as
`setShortcut(QKeySequence())` to be explicit across Qt versions.

The pass is O(number of commands) and runs on every current-view change and on every binding or
scheme change. That is cheap for the catalog sizes QCW expects. It also makes the resolution
single-sourced: `commandAction()`, the page's action preview and the palette all read the same
result.

### 6.3 Action lifecycle

The window keeps a `QSet<QString> shortcutActions` in its private, recording which command actions
it has added to its own `QWidget::actions()` list.

- A command `QAction` may be in a menu or tool bar without being in the window's action list.
  Qt does not activate the shortcut of an action that is only in a hidden menu, which is why the
  window adds a shortcut action explicitly.
- When a binding becomes effective, `owner->addAction(action)` is called once and the id is added
  to the set.
- When the last binding goes away, `owner->removeAction(action)` is called and the id is removed
  from the set. The action stays in its menus and tool bars; only the window-level shortcut
  registration is withdrawn.
- The action itself stays cached in `commandQactions` for the window's lifetime (or until the
  command is unregistered), exactly as today. This avoids churn when the user switches views back
  and forth.

`commandAction()` must use the current resolution for the command. It can either read the cached
result of the last sync or compute the per-command list from `resolvedShortcuts()`; either way it
must not call into `syncCommandShortcuts()` recursively.

### 6.4 When to sync

| Trigger | Why |
|---|---|
| `shortcutRegistry->shortcutsChanged()` | A binding or the active scheme changed |
| `shortcutRegistry->schemesChanged()` | The scheme list/name changed; the active scheme may have changed with `shortcutsChanged()` |
| `QcwWindow::currentViewChanged` path | The active `view:<type>` context changed |
| `commandRegistry->commandsChanged()` | A command was added/replaced/removed; new commands may need actions |
| Language change | Command labels are re-registered; shortcuts themselves do not change, but the sync path already refreshes the actions |

Perspective switches that also change the current view are covered by the current-view path. If
Phase 2 adds action-set contexts, the perspective path must call the sync as well.

### 6.5 Conflicts at runtime

`resolvedShortcuts()` already drops same-depth conflicts. `QcwWindow` adds one `qWarning()` per
conflicting sequence (with the command ids in sorted order) the first time it sees it, so a
misconfigured plugin does not flood the log on every view switch. The Keys page shows the same
conflicts as `C` rows.

A deeper binding that shadows an ancestor is not a runtime conflict; it is the intended precedence
and produces no warning. The page presents it as a shadowing note in the Conflicts table.

### 6.6 Command palette

`QcwCommandPalette` currently stores one `QKeySequence` per entry and displays it. It changes to:

- read `action->shortcuts()` when the action exists, otherwise the resolved list for the window's
  current contexts;
- display all sequences joined with `", "`;
- include every sequence in the search text.

The palette is built when it opens, and it is window-modal, so it cannot be open while the Keys
page is being edited. No live signal connection is needed.

### 6.7 Late registration and language changes

- A plugin that registers a command after the window exists triggers `commandsChanged()`; the
  window's existing handler calls `createShortcutCommandActions()` / refresh. The new sync path
  creates an action when the new command's resolved list is non-empty.
- `QcwBuiltinCommands::registerCommands()` re-registers the built-in labels on a language change,
  which replaces catalog entries but does not touch the shortcut registry. The user's scheme and
  bindings survive.
- A view type whose context was never registered still activates its `view:<type>` context; only
  the Keys page's `When` list is missing it until the owner registers it.

---

## 7. Keys preferences page

### 7.1 Registration

New class `QcwKeysPreferencesPage` in `src/workbench/`:

- `settingsGroup()` → `"keys"` (the tree/registration identity; storage stays under `general/keys`)
- `name()` → translated `"Keys"`
- registered by `QcwWorkbench::registerPreferencesPages()` by default, after the Appearance and
  Notifications pages; an override that calls the base gets it, an override that replaces the
  base can leave it out.
- The page is process-wide and uses `QcwSettings::get()`, not `QcwPreferencesPage::settings()`.

The page is registered as a top-level **Keys** page, next to Appearance; it does not create a
`General` parent. This deviates from the Eclipse reference deliberately.

### 7.2 Layout

```
Scheme: [Default ▼] [Manage Schemes... ▼]

[ type filter text                                      ]

┌ Command              │ Binding     │ When         │ Category │ User ┐
│ Save                 │ Ctrl+S      │ Window       │ File     │      │
│ Rename...            │ F2          │ Project View │ Edit     │ U    │
│ Rename...            │ Shift+F2    │ Project View │ Edit     │ U    │
│ Copy                 │ Ctrl+C      │ Window       │ Edit     │      │
│ ...                  │ —           │ Window       │ ...      │      │
└──────────────────────────────────────────────────────────────────────┘

[Copy Command] [Unbind Command] [Restore Command]     [Filters...] [Export CSV...]

Name:         Rename...                         Conflicts:
Description:  Rename the selected item          ┌ Command       │ When          ┐
Binding:      [ F2                    ]         │ ...           │ ...           │
When:         [ Project View ▼        ]         └───────────────────────────────┘

[ ] Show key assist for keyboard commands
[ ] Show key assist for mouse commands
```

`Filters...` opens the advanced filter dialog; `Export CSV...` writes the active scheme's report.
The table's context menu carries the built-in column filters plus **Quick Filter...**,
**Advanced Filters...** and **Clear Filters**. The command buttons sit below the table, and the
Conflicts table is beside the detail fields so the page uses the horizontal space.

### 7.3 Table model

The table is a `QTableView` over a private `QAbstractTableModel` (not `QStandardItemModel`),
because a row's identity is `(commandId, contextId, sequence)` and the `U`/`C` flags are computed.
Columns:

| Column | Content |
|---|---|
| Command | `QcwCommandInfo::label` (or id when the label is empty), with the command icon |
| Binding | `QKeySequence::NativeText`, or `—` for an empty row |
| When | `contextLabel(contextId)` |
| Category | `QcwCommandInfo::category`, or translated "Application" when empty |
| User | `U` for a user override/tombstone, `C` for a conflict; both may appear; tooltip explains |

Rows are built from `shortcutRegistry->bindings(info.id)` for every catalogued command, sorted by
category, then label, then context depth, then sequence. The model also stores the searchable
text used by the quick filter and by `matchesFilter()`: label, command id, binding text, context
label and category.

The `C` flag is computed from `conflictsFor()`; the Conflicts pane uses the same data. The `U`
flag comes from `QcwKeyBinding::userDefined`.

The quick filter is a `QLineEdit` above the table; matching is case-insensitive over the
searchable text. The table restores the previous selection by `(commandId, contextId, sequence)`
after a rebuild when possible.

### 7.4 Detail editor

The detail panel edits the selected row:

- **Name / Description** — read-only, from the catalog.
- **Binding** — `QKeySequenceEdit`, seeded with the row's sequence. Editing writes
  `setBindings(command, context, ...)` for that cell, replacing the row's sequence. Clearing the
  field (Backspace, the × button, or an empty sequence) removes the sequence; if that empties a
  cell that has a default, a tombstone is stored.
- **When** — a `QComboBox` of registered contexts, indented by depth. Changing it moves the
  selected sequence from the old context's list to the new one. The page warns before moving a
  default binding out of `window`, because the command then has no binding outside that context.
- **Conflicts** — a small table of `conflictsFor(row)` rows: command, When, and whether the row is
  shadowed by the selected binding, shadows it, or is a same-depth conflict.
- A double-click on the Binding cell opens the same editor focus; Backspace in the field unbinds,
  matching Eclipse's gesture.

Edits apply immediately. There is no Apply button.

### 7.5 Toolbar actions

| Button | Behaviour |
|---|---|
| **Copy Command** | Adds another row for the selected command. If the selected row's context already has a user list, the new empty row is appended there; otherwise it is added in the same context. The row is transient until a sequence is entered; the new row is selected and the Binding field gets focus. This is Eclipse's way to bind a second key. |
| **Unbind Command** | Removes the selected sequence. If the cell's effective list becomes empty and the cell has a default, stores a tombstone; the row remains as `—` with `U`. |
| **Restore Command** | Removes every user entry for the selected command in the active scheme, restoring its declared defaults. |
| **Restore Defaults** | In the preferences dialog's action row; the page's `restoreDefaults()` clears every user entry of the active scheme after a confirmation. This is the destructive "remove all user changes" action. |
| **Filters...** | Opens the advanced filter dialog. |
| **Export CSV...** | Writes a report of the active scheme. |

`Restore Defaults` must ask for confirmation because it affects every window and cannot be undone
from the page.

### 7.6 Scheme management

- The header combo lists `Default` first, then user schemes by name.
- Switching the combo calls `setActiveScheme()`; every window updates immediately.
- The gear button opens a small menu:
  - `Copy Scheme...` asks for a name, calls `copyScheme(activeScheme(), name)`, optionally switches
    to the copy;
  - `Rename Scheme...` asks for a new name; disabled for `Default`;
  - `Delete Scheme...` confirms, removes the scheme and switches to `Default` if it was active;
    disabled for `Default`.
- The page shows the active scheme name in the detail area's title or header so a screenshot always
  says which scheme is being edited.

### 7.7 Filters and export

The advanced filter dialog:

- command name contains;
- binding text contains;
- When contexts: a checkbox tree, where checking a parent includes its children;
- categories: a checkbox list;
- `Include unbound commands` (default on);
- `Only conflicts`;
- `Only user-modified`;
- `Reset`, `OK`, `Cancel`.

The quick filter and the advanced filter combine with AND. The filter state is kept in the page
instance for the session; it is not persisted in `QcwSettings`.

`Export CSV...` writes every effective row of the active scheme (the report is independent of the
quick/advanced filter) with UTF-8 BOM and quoted fields:

`Command`, `Command ID`, `Binding`, `When`, `Category`, `Scheme`, `User`, `Conflict`.

It is a report only. Full backup/restore stays with the Preferences export/import of the whole
store.

### 7.8 Language changes

- New page strings are translated; the page rebuilds on `QEvent::LanguageChange`.
- Command labels and categories come from `QcwCommandRegistry`, which the application/window
  re-registers on a language change.
- Built-in context labels (`Window`, `View`) are translated by the registry/page by id.
- Application and plugin context labels are re-registered by their owner on a language change,
  like command labels; the page rebuilds on `contextsChanged()`.

New strings go into `translations/qcw_zh_CN.ts` and `qcw_zh_TW.ts`; the phase-1 change updates
both catalogs.

### 7.9 Registering view contexts

An application registers a friendly context for a view type before the Keys page is first shown:

```cpp
shortcutRegistry->registerContext({
    QcwShortcutRegistry::viewContextId(QStringLiteral("demo.ProjectView")),
    tr("Project View"),
    QStringLiteral("view")
});
```

Without registration the `view:demo.ProjectView` context still activates for that view; it simply
does not appear in the `When` combo. The demo registers `demo.ProjectView` and `demo.TextEditor`
in its startup path so the feature is visible.

### 7.10 Key assist

Eclipse's "Show key binding when command is invoked" shows a small overlay with the command name,
description and binding when a command runs from the keyboard or the mouse. It is not part of
Phase 1 because:

- `QAction::triggered` does not report whether the keyboard or the mouse caused it;
- a reliable implementation needs an application event filter that remembers the last input
  source and a small overlay window;
- it is a learning aid, not part of the binding model.

It is implemented with a frameless overlay near the bottom-right of the active window, settings
under `general/keys/keyAssist/keyboard` and `.../mouse` (both default off), and an event filter on
`qApp` that records the last `KeyPress`/`MouseButtonPress` before `executeCommand()` runs. The Keys
page owns the two checkboxes; `QcwKeyAssist` owns the overlay.

---

## 8. Compatibility and versioning

- `QcwCommandInfo` is unchanged; `defaultShortcut` keeps its type and meaning.
- `QcwCommandRegistry` is unchanged.
- Phase 1 added only new classes and structs. Phase 2 adds `parentId` to `QcwKeyScheme`, so code
  built against the old struct layout must be rebuilt; the plugin interfaces themselves are
  unchanged.
- With no user data, resolution returns exactly the declared defaults and behaviour is identical
  to today.
- `QcwWorkbench::initialize()` gains a `shortcutRegistry->reload()` call; this does not change the
  public contract.
- `QcwWorkbench::registerPreferencesPages()` gains the Keys page; an override that wants the
  built-in pages still calls the base implementation, as documented there.
- Phase 1 shipped as the **minor** release 2.5.0. Phase 2 ships as 2.6.0: it adds public API
  (action-set context ids, plugin scheme registration and inheritance, and `QcwKeyAssist`) and
  changes the layout of `QcwKeyScheme` by adding `parentId`, so dependent code must be rebuilt.
- The public headers to install are `QcwShortcutRegistry.h`, `QcwKeysPreferencesPage.h` and
  `QcwKeyAssist.h`, added to the `headers_workbench` file set in `src/CMakeLists.txt`.

---

## 9. Phases

### Implementation status (2026-11-29)

| Item | Status |
|---|---|
| `QcwShortcutRegistry` (contexts, schemes, bindings, resolution, persistence) | Done |
| `QcwWindow` dynamic shortcut application and action add/remove | Done |
| `QcwCommandPalette` plural shortcuts | Done |
| `QcwKeysPreferencesPage` on `QcwTableView` | Done |
| `QcwWorkbench::initialize()` reload and page registration | Done |
| `shortcut_registry_test`, `window_shortcut_test`, `keys_preferences_page_test` | Done; all pass |
| Translations for the new strings | Done |
| Demo view contexts (`demo.ProjectView` / `demo.TextEditor`) | Done |
| Advanced Filters dialog and session filter state | Done |
| CSV export report | Done |
| Key assist overlay, settings and Keys-page switches | Done |
| Action-set (`actionSet:<id>`) contexts and cross-axis conflicts | Done |
| Plugin schemes and scheme inheritance (`parentId`) | Done |
| `key_assist_test` and Phase 2 assertions in the existing tests | Done |

Implementation notes:

- The Keys page reuses `QcwTableView` for its table and hides that widget's standard actions,
  which are local actions and unrelated to command bindings.
- The registry additionally exposes `defaultShortcut()`, `hasOverride()`,
  `commandsUsing()` and `isContextAncestor()`; they are the diagnostics the page and the
  conflict tests use.
- The stored scheme/context/binding format is exactly §5: `general/keys/scheme`,
  `general/keys/schemes/<id>/name`, optional `.../parent`, and
  `.../bindings/<encoded command>@<encoded context>` with a
  JSON array value.
- A view type still activates its `view:<type>` context when an application has not registered
  a label; registration is needed only for the `When` combo and a friendly name.

### 9.1 Phase 1 — core model and Keys page (2.5.0 in the current plan)

Deliverables:

1. `src/workbench/QcwShortcutRegistry.{h,cpp}` with contexts, schemes, bindings, resolution,
   conflicts, persistence and `reload()`.
2. `src/workbench/QcwKeysPreferencesPage.{h,cpp}` with the scheme combo, table, detail editor,
   conflicts, Copy/Unbind/Restore, quick filter and Restore Defaults.
3. `QcwWindow` sync integration, action add/remove tracking, palette plural-shortcut display.
4. `QcwWorkbench::initialize()` reload and `registerPreferencesPages()` registration.
5. Demo: register `demo.ProjectView` and `demo.TextEditor` contexts; show a view-scoped shortcut.
6. Tests (§10), Doxygen comments, README section, AGENTS update, translations.
7. Documentation: this document; update
   [`qcw-command-menu-design.md`](qcw-command-menu-design.md) §9 and
   [`qcw-id-naming-conventions.md`](qcw-id-naming-conventions.md) with the context-id namespace.

Acceptance criteria:

- With no user data, every command behaves exactly as before.
- A user can open **Keys**, see every catalogued command, change, clear, restore and
  duplicate a binding, switch the `When` context, and see `U`/`C` flags and conflicts.
- Changes reach every open window immediately.
- Bindings survive a restart and a language change.
- Two view types can use the same key independently.
- A view-type-specific binding only fires while that view is current.
- A same-context duplicate is rejected; a parent/child duplicate shadows by depth.
- `Restore Defaults` resets the active scheme after confirmation.
- The full test suite passes, including the existing command, palette and window tests under
  `QCW_TEST_AUTOCLOSE`.

Phase 1 shipped in QCW 2.5.0; Phase 2 ships in QCW 2.6.0.

### 9.2 Phase 2 — management and learning features (shipped in 2.6.0)

1. Advanced `Filters...` dialog and the filter state.
2. `Export CSV...`.
3. Key assist, if it is still wanted after Phase 1.
4. Multi-axis contexts: `actionSet:<id>` active while the current perspective lists the action
   set, with a conflict rule for contexts that can be active simultaneously (different branches).
5. Plugin-declared key schemes and scheme inheritance (`parentId`), if applications need to ship
   Emacs/VS-style maps.
6. Optional: CSV import and per-project binding stores. Application views that want their own
   actions configurable map them to commands rather than adding a second action-binding layer.

Phase 2 must not change the Phase 1 storage format; new context ids and scheme records are
additive.

---

## 10. Tests

### 10.1 `shortcut_registry_test`

- Defaults resolve from the catalog in `window`.
- `setBindings()` overrides, appends a second sequence, canonicalises a list equal to the default,
  and stores a tombstone for an empty list over a default.
- `resetBinding()`, `resetCommand()`, `resetAll()` restore the expected state and emit on change.
- Persistence: percent-encoded keys, JSON arrays, absent/`[]`/list states, a `reload()` round trip.
- Corrupt JSON, a non-string entry and an invalid sequence are ignored with a warning; the rest
  survives.
- Contexts: registration, duplicate/label replacement, parent depth, unknown context fallback,
  cycle rejection.
- Schemes: `Default` cannot be renamed/deleted; copy copies the delta; rename keeps bindings;
  delete-active falls back to `Default`; active scheme persists.
- Resolution: window/view/type precedence, same sequence at two depths, same command multiple
  sequences, sibling view types independent, same-context hard conflict, tie suppression.
- `conflictsFor()` returns ancestor/descendant/same-context rows and excludes the same command.
- A binding set before command registration becomes effective when the command is registered, and
  survives unregister/re-register.
- `setBindings()` rejects an empty or syntactically invalid command id, an unknown context and a
  same-context hard conflict; it accepts a valid command id that is not catalogued yet.
- Action-set contexts have the implicit `window` parent and depth one; `conflictsFor()` reports
  view ↔ action-set and action-set ↔ action-set rows as comparable.
- A plugin scheme can be registered with bindings, is read-only, survives `reload()`, and a copied
  child scheme falls back to it after Reset Command.

### 10.2 `window_shortcut_test`

- A window applies the active scheme's override to its command action immediately.
- Clearing the last shortcut removes the action from `window.actions()`; restoring adds it back.
- A command with no default but a view-specific binding gets an action only while that view is
  current; switching views adds/removes the shortcut without destroying the action.
- A deeper view binding shadows the window binding for the same sequence while the view is current.
- Two sibling view types can bind the same key; each wins in its own view.
- A scheme switch updates every command action.
- Language re-registration does not lose user bindings.
- A command registered after the window opens gets its binding.
- The palette shows all active sequences and searches on them.
- A binding in `actionSet:<id>` is installed only while the current perspective lists the set.

### 10.3 `keys_preferences_page_test` (headless)

- Rows and columns for a small catalog; `U`/`C` flags; unbound placeholder.
- Quick filter narrows rows; `matchesFilter()` finds a command by id, binding and When.
- Selecting a row populates the detail editor; editing a binding writes the registry.
- Copy Command adds a row; Unbind writes a tombstone; Restore Command clears the command.
- Scheme combo switching and copy/rename/delete update the model.
- Restore Defaults asks for confirmation (or is covered by calling `restoreDefaults()` directly).
- The advanced Filters dialog writes the page filter; the proxy narrows on command, context,
  category, conflicts and user-modified rows.
- CSV export writes the BOM, header and quoted rows.
- The key-assist checkboxes persist the two settings.
- The When combo lists a registered action-set context.

### 10.4 `key_assist_test`

- Both switches default off and are read back by `reload()`.
- A keyboard event followed by `showFor()` shows the overlay with the label and sequence.
- A mouse event respects the mouse switch; disabling it suppresses the overlay.
- `QcwWindow::executeCommand()` shows the overlay for a keyboard-invoked command.
- `hide()` clears visibility.

### 10.5 Regression

The existing `command_action_test`, `command_palette_test`, `window_command_menu_test`,
`builtin_commands_test` and `language_change_test` must pass unchanged. They are the proof that
the declaration-only behaviour is unchanged when no scheme data exists. New tests install a
temporary `QcwSettings` provider and call `reload()` explicitly, so the developer's real settings
never leak in.

---

## 11. Alternatives considered

| Alternative | Why it was rejected |
|---|---|
| Add `userShortcut` to `QcwCommandInfo` | ABI break for every plugin; conflates declaration with preference; every re-registration would need to re-merge user state. |
| Put overrides inside `QcwCommandRegistry` | The catalog would stop being "what a command is"; `commands()` would return user state, and the registry's replacement/copy semantics would get a second responsibility. |
| One global unique binding per command | Cannot express "F2 in the project view only"; forces the user to invent global keys and makes conflicts global. |
| Per-window or per-perspective storage | Users expect one key map; duplicating it per window makes the Keys page unable to show a single truth. |
| Only `QShortcut` objects, no registry | `QShortcut` is per widget and cannot drive the command `QAction`, the palette or a process-wide page; the framework already centralizes on the command QAction. |
| Lazy loading from `QSettings` on first getter | A standalone window or test would silently read the developer's real configuration; the explicit `reload()` call sites are easier to document and test. |
| Apply/Cancel in the Keys page | Contradicts the page contract and would require a staging layer in `QcwPreferencesPage`; live apply is cheap because the registry writes one key per edit. |
| Full Eclipse expression engine for `When` | Out of scope and explicitly a non-goal; Phase 1 contexts are a closed chain, not conditions. |

---

## 12. Risks and open issues

1. **Dynamic action shortcuts.** Changing a `QAction`'s shortcuts on every view switch can confuse
   open menus and platform shortcut maps. The sync is deferred to the existing current-view path,
   after the view change is complete, and the action objects are never destroyed; the window only
   adds/removes them from its own action list. Tests cover the add/remove sequence.
2. **Shadowing a disabled command.** A deeper binding shadows an ancestor even if the deeper
   command's handler is disabled there. This matches Eclipse, but it can look like "the key stopped
   working". The Conflicts panel explains it; a future version could resolve per enabled handler.
3. **Context registration timing.** A `view:<type>` binding is usable without registration, but
   the Keys page cannot offer the context in `When` until the application registers it. The demo
   and the README show the registration call; unregistered view types are documented as a
   limitation, not silently guessed.
4. **Performance.** `resolvedShortcuts()` walks every catalogued command on each view change.
   With the current catalog (dozens of commands) this is negligible; a catalog with thousands of
   plugin commands would need a per-context index. Phase 1 accepts the simple pass and leaves the
   index as a later optimisation.
5. **Translations.** New page strings and context labels have catalog entries; a missing
   translation still falls back to English, as elsewhere.
6. **Action-set/multi-axis contexts.** `actionSet:*` is active together with the view chain;
   `conflictsFor()` treats the action-set axis as comparable even when neither context is an
   ancestor. Two action sets visible at once are a same-depth conflict.
7. **Key assist trigger source.** `QcwKeyAssist` records the last key/mouse press; a programmatic
   command execution shows nothing.
8. **CSV import.** Not planned; the Preferences export/import is the supported backup path.

---

## Appendix A — Worked example

Commands:

```
File/save       default Ctrl+S       window
File/saveAs     default Ctrl+Shift+S window
Edit/rename     no default
View/refresh    no default
```

Scheme `default` overrides:

```
Edit/rename @ view:demo.ProjectView = ["F2"]
Edit/rename @ view:demo.ProjectView = ["Shift+F2"]   (same cell, second entry)
View/refresh @ view = ["F5"]
```

Active context in a `demo.ProjectView` window: `window`, `view`, `view:demo.ProjectView`.

| Command | Resolved sequences | Why |
|---|---|---|
| `File/save` | `Ctrl+S` | window default |
| `File/saveAs` | `Ctrl+Shift+S` | window default |
| `Edit/rename` | `F2`, `Shift+F2` | view-type override |
| `View/refresh` | `F5` | view override |

In a `demo.TextEditor` window: `Edit/rename` has no key, `View/refresh` still has `F5` (the `view`
context is active for any view), and `File/save` is unchanged.

If `demo.TextEditor` adds `Edit/rename = Ctrl+S`, then in that view `Edit/rename` shadows
`File/save` for `Ctrl+S`; `File/save` still works in the project view and in windows with no view.

---

## Appendix B — Glossary

| Term | Meaning |
|---|---|
| **Binding** | One key sequence assigned to one command in one context, in one scheme. |
| **Context / When** | A scope in which a binding participates: `window`, `view`, `view:<type>`. |
| **Scheme** | A named set of user overrides on top of the declared defaults. |
| **Default** | The shortcut declared in `QcwCommandInfo::defaultShortcut`, interpreted in `window`. |
| **Override** | A user cell that replaces the default for one `(command, context)`. |
| **Tombstone** | An explicit empty user cell (`[]`) that suppresses the default. |
| **Shadowing** | A binding in a deeper active context replacing the same sequence from an ancestor. |
| **Hard conflict** | Two commands with the same sequence at the same depth; neither gets it. |
| **User row** | A binding row that comes from an override or tombstone (`U`). |
