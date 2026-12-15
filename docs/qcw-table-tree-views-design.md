# QCW Table and Tree Views Design

- Status: QCW model layer and both views implemented 2026-11-29 — gusu wrapper migration pending
- Scope: `widgets` module — `QcwTableView`, `QcwTreeView`, and the table model/proxy/column
  support classes extracted from gusu's `SuTableView` / `SuTreeView`
- Goal: give QCW reusable plain `QTableView` / `QTreeView` widgets with the table/tree chrome
  (filter bar, context menu, standard actions, state, CSV) without pulling in `QcwView`, the
  command registry or the key binding registry
- Consumer: gusu's `SuTableView` / `SuTreeView` become thin `QcwView` wrappers around these
  widgets and decide themselves which widget actions become gusu commands
- Reference: gusu `core/views`, and the action-id/menu/state pattern of `QcwTabFolder`

---

## 1. Why

`SuTableView` and `SuTreeView` are not `QTableView` / `QTreeView` subclasses. They are
`QcwView` facades that own an internal Qt view:

- [SuTableView.h](../../gusu/core/views/SuTableView.h) — `class SuTableView : public QcwView`
- [SuTreeView.h](../../gusu/core/views/SuTreeView.h) — `class SuTreeView : public QcwView`
- `QcwView` is `QWidget + QcwPersistable` — [QcwView.h](../src/workbench/QcwView.h)

They contain a large, reusable layer that has nothing to do with the workbench view lifecycle:

- table/tree models, filtering proxies, column metadata and the column-configuration dialog;
- the context menu and its standard actions (copy, CSV, column width, goto line, filter,
  expand/collapse, show filter bar);
- the tree filter bar and its expand-to-match behavior;
- header/column state and tree expansion state.

Today that layer is only available to gusu. Extracting it gives QCW-based projects a table/tree
widget pair that works in any `QWidget` application, and it lets gusu keep its `QcwView`
integration as a thin wrapper.

The extraction is also deliberately **decoupled** from the key binding feature. The widgets are
like `QPlainTextEdit`: their context-menu actions and local shortcuts are ordinary `QAction`s.
They do not register commands, do not know `QcwShortcutRegistry`, and do not appear in the Keys
page by themselves. When gusu wraps a widget, gusu decides whether a widget action becomes a
gusu command (and therefore appears in the Keys page), or stays a local action.

---

## 2. Goals and non-goals

### 2.1 Goals

1. Add `QcwTableView : public QTableView` and `QcwTreeView : public QTreeView` to
   `src/widgets`, exported and usable without a workbench.
2. Move the generic table support classes: `QcwTableModel`, `QcwTableProxyModel`,
   `QcwTableDataType`, `QcwColumnMeta` and `QcwViewConfigureDialog`.
3. Move the context menu, its standard actions and their implementations into the widgets.
4. Expose the menu and actions through a stable API modelled on `QcwTabFolder`:
   action-id structs, `contextMenu()`, `action(id)`, `setActionState()` / `actionState()`.
5. Keep the table/tree state formats compatible with gusu's saved sessions
   (`columnInfo`, `headerState`, `expandedPaths`, `fillTableWidth`,
   `adjustColumnWidthByHeader`, `showLineNumber`).
6. Keep the widgets independent of `QcwView`, `QcwCommandRegistry`, `QcwCommandHandler`,
   `QcwShortcutRegistry` and the command palette.
7. Let gusu replace its duplicated implementation with a wrapper that composes the new widget.

### 2.2 Non-goals

- **No `QcwView` inheritance or dependency.** No view identity, tab title, topic subscription,
  top-right toolbar, status-bar widget, perspective integration, `saveExtraState()` override or
  command handlers inside these widgets.
- **No command/handler/key-binding coupling.** The widgets do not register anything with
  `commandRegistry`, do not look up handlers, and do not read or write shortcut overrides.
  Their actions and default shortcuts are local, exactly like a text editor's context menu.
- **No business models.** `QcwTableModel` is a column-schema base; a subclass supplies rows and
  cells. No gusu data type (`SuProblem`, `SuBreakpoint`, ...) moves.
- **No docking/theme-manager dependency beyond the three tree icons.** The widgets do not touch
  perspectives, folders or the window styler.
- **No new gusu behavior.** The extraction preserves the existing menu entries, shortcuts,
  object names, state keys and action semantics; gusu's wrapper keeps its business hooks.

---

## 3. Class structure

### 3.1 Placement

All new files live under `src/widgets/` and compile into `qcommonworkbench`:

| File | Purpose |
|---|---|
| `QcwTableView.h/.cpp` | `QcwTableView : QTableView` |
| `QcwTreeView.h/.cpp` | `QcwTreeView : QTreeView` |
| `QcwTableModel.h/.cpp` | abstract column-schema table model |
| `QcwTableProxyModel.h/.cpp` | per-column include/exclude filter + typed sorting |
| `QcwTableDataType.h` | the cell data-type enum (`Q_NAMESPACE` / `Q_ENUM_NS`) |
| `QcwColumnMeta.h/.cpp` | column name/type/alias record and its serialization |
| `QcwViewConfigureDialog.h/.cpp` | column visibility/order dialog |
| `QcwActionState.h` | `qcw::ActionState` (`Enabled` / `Disabled` / `Hidden`) |

The public headers are added to `headers_widgets` in `src/CMakeLists.txt` and installed under
`include/qcw`.

`QcwTableView` and `QcwTreeView` use pimpl: they are exported classes with a real amount of
private state, and keeping the private out of the header follows
[`qcw-pimpl-conventions.md`](qcw-pimpl-conventions.md).

### 3.2 `QcwTableView`

```cpp
class QCW_EXPORT QcwTableView : public QTableView
{
    Q_OBJECT
public:
    explicit QcwTableView(QWidget* parent = nullptr);
    ~QcwTableView() override;

    /// Installs the source model/proxy pair. Both are borrowed; the caller owns them.
    void setModels(QcwTableModel* source, QcwTableProxyModel* proxy,
                   bool sortable = true);

    QcwTableModel* sourceModel() const;
    QcwTableProxyModel* proxyModel() const;

    /// The menu built by the widget; applications may insert their own actions.
    QMenu* contextMenu() const;

    /// The standard action with @p actionId, or nullptr.
    QAction* action(const QLatin1String& actionId) const;

    /// Persistent state override for a standard action, like QcwTabFolder::setTabActionState().
    bool setActionState(const QLatin1String& actionId, qcw::ActionState state);
    qcw::ActionState actionState(const QLatin1String& actionId) const;

    void copySelection();
    void exportToCsv(const QString& fileName) const;

    void setFillTableWidth(bool fill);
    void adjustColumnsWidth();

    /// The current header/column state, for QcwView::saveExtraState().
    /// Route the Filter action to the composing view's own row-exclusion code.
    void setFilterHandler(std::function<void()> handler);
    /// Runs the handler, or excludeRows() when none is installed.
    void runFilter();

    QVariantMap saveState() const;
    void restoreState(const QVariantMap& state);

protected:
    void changeEvent(QEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
};

struct QCW_EXPORT QcwTableActionIds
{
    static constexpr QLatin1String Copy { "QcwTableView/copy" };
    static constexpr QLatin1String ConfigView { "QcwTableView/configView" };
    static constexpr QLatin1String AdjustColumnsWidth { "QcwTableView/adjustColumnsWidth" };
    static constexpr QLatin1String GotoLine { "QcwTableView/gotoLine" };
    static constexpr QLatin1String FilterByColumn { "QcwTableView/filterByColumn" };
    static constexpr QLatin1String ClearFilterOnColumn { "QcwTableView/clearFilterOnColumn" };
    static constexpr QLatin1String ClearAllFilters { "QcwTableView/clearAllFilters" };
    static constexpr QLatin1String ExportToCSV { "QcwTableView/exportToCSV" };
    static constexpr QLatin1String AdjustColumnWidthByHeader { "QcwTableView/adjustColumnWidthByHeader" };
    static constexpr QLatin1String FillTableWidth { "QcwTableView/fillTableWidth" };
    static constexpr QLatin1String ShowLineNumber { "QcwTableView/showLineNumber" };
};
```

### 3.3 `QcwTreeView`

```cpp
class QCW_EXPORT QcwTreeView : public QTreeView
{
    Q_OBJECT
public:
    explicit QcwTreeView(QWidget* parent = nullptr);
    ~QcwTreeView() override;

    /// Installs the model pair; both are borrowed. The old selection model is released.
    bool setModels(QAbstractItemModel* source, QcwTreeProxyModel* proxy);
    bool setModel(QcwTreeProxyModel* proxy);   // `using QTreeView::setModel;` keeps the base overload

    QAbstractItemModel* sourceModel() const;
    QcwTreeProxyModel* proxyModel() const;

    QLineEdit* filterEdit() const;
    void setFilterBarVisible(bool visible);
    bool isFilterBarVisible() const;

    QMenu* contextMenu() const;
    QAction* action(const QLatin1String& actionId) const;
    bool setActionState(const QLatin1String& actionId, qcw::ActionState state);
    qcw::ActionState actionState(const QLatin1String& actionId) const;

    QVariantMap saveState() const;
    void restoreState(const QVariantMap& state);

protected:
    void changeEvent(QEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

    /// Hides the selected rows through the proxy; overridden by gusu views.
    virtual void excludeRows();
};

struct QCW_EXPORT QcwTreeActionIds
{
    static constexpr QLatin1String ExpandAll { "QcwTreeView/expandAll" };
    static constexpr QLatin1String CollapseAll { "QcwTreeView/collapseAll" };
    static constexpr QLatin1String Filter { "QcwTreeView/filter" };
    static constexpr QLatin1String ShowFilterBar { "QcwTreeView/showFilterBar" };
};
```

---

## 4. Actions and context menu

### 4.1 The `QcwTabFolder` pattern

The widgets follow the action API already used by `QcwTabFolder` in qcw-docking:

- a struct of stable `QLatin1String` action ids;
- one `QMenu` built by the widget and returned by `contextMenu()`;
- `setContextMenu(menu)` lets a composing view lend the widget its own menu, so view-specific
  entries added later and their `QMenu::aboutToShow` handlers still apply; the widget appends
  its standard actions after the host's actions and `setContextMenu(nullptr)` restores the
  widget-owned menu;
- `action(id)` for the standard `QAction`s;
- `setActionState(id, state)` / `actionState(id)` for a persistent enable/hide override;
- custom actions inserted through `contextMenu()` are left alone by the widget's per-click
  state update.

The ids stay stable across translations. Action texts and the menu are retranslated by the
widget's `changeEvent(QEvent::LanguageChange)`.

### 4.2 Table actions

| id | Action |
|---|---|
| `QcwTableView/copy` | Copy the selection, same text/selection semantics as today |
| `QcwTableView/configView` | Open `QcwViewConfigureDialog` for column visibility/order |
| `QcwTableView/adjustColumnsWidth` | Resize all columns to their contents |
| `QcwTableView/gotoLine` | Jump to a row number |
| `QcwTableView/filterByColumn` | Filter the current column by value |
| `QcwTableView/clearFilterOnColumn` | Clear the current column's filter |
| `QcwTableView/clearAllFilters` | Clear every column filter |
| `QcwTableView/exportToCSV` | Export the visible table to CSV |
| `QcwTableView/adjustColumnWidthByHeader` | Size columns from the header text |
| `QcwTableView/fillTableWidth` | Checkable: stretch the last column to fill the view |
| `QcwTableView/showLineNumber` | Checkable: show/hide the vertical header |

The widget applies the same per-selection visibility/enabled rules the gusu view has today:
copy needs a selection, filter-by-column needs a current column, clear-filter entries appear only
when filters exist, and so on. `setActionState()` overrides those rules for good.

The local shortcuts move verbatim from `SuTableView`:

- `Ctrl+C` copy, `Ctrl+J` adjust columns, `C,V` config, `Ctrl+L` goto line,
  `C,F` clear all filters, `Ctrl+Shift+E` export, and the existing checkable entries without a
  key. They stay `Qt::WidgetShortcut` / `Qt::WidgetWithChildrenShortcut`; they are local to the
  widget.

### 4.3 Tree actions

| id | Action |
|---|---|
| `QcwTreeView/expandAll` | Expand every row |
| `QcwTreeView/collapseAll` | Collapse every row |
| `QcwTreeView/filter` | Apply the selection-based row exclusion |
| `QcwTreeView/showFilterBar` | Checkable: show/hide the filter bar and focus/clear it |

Local shortcuts move verbatim: `X,A` / `Ctrl+Shift+E` expand, `C,A` / `Ctrl+Shift+C` collapse,
`S,F` show filter bar; all `Qt::WidgetWithChildrenShortcut`.

`excludeRows()` stays a protected virtual: gusu's project/outline views override it.

### 4.4 No command or key-binding connection

This is deliberate and important:

- `QcwTableView`/`QcwTreeView` **do not include or call** `QcwCommandRegistry`,
  `QcwCommandHandler`, `QcwShortcutRegistry` or `QcwWindow`.
- They do not register their actions anywhere. Their actions are visible through
  `contextMenu()` / `action(id)` and their local shortcuts work while the widget has focus,
  exactly like a `QPlainTextEdit` context menu.
- The QCW Keys page lists catalogued commands only; these widget actions are absent until an
  application maps them to commands.
- A `QcwTableView`/`QcwTreeView` remains fully usable in a plain `QWidget` application with no
  workbench, no command registry and no key binding store.

---

## 5. Models

The table support classes move from gusu unchanged in behavior, with the QCW naming and
conventions:

### 5.1 `QcwTableModel`

- `QAbstractTableModel` subclass; a column-schema base, not a data store.
- Subclasses implement `rowCount()`, `data()` and (optionally) `clearExtraData()`; the base
  supplies `flags()`, `headerData()`, `columnCount()`, `resetColumns()`, `dataType()` and
  `clearData()`.
- `Q_OBJECT` is added (the gusu class had none) so `tr()` has the right context and
  `qobject_cast` works.
- `clearExtraData()` becomes a virtual with a default no-op instead of a pure virtual: a simple
  generic table does not need to override it, while the existing gusu models keep their
  overrides.
- `mColumnNames`, `mColumnTypes`, `mColumnAliases`, `mEditable` remain protected; subclasses
  and the proxy need them. The class is a base by design, not an opaque value type.

### 5.2 `QcwTableProxyModel`

- `QSortFilterProxyModel` subclass with per-column include/exclude filters and typed sorting.
- The `DataTypeGetter` stays the injection point; a convenience constructor taking a
  `QcwTableModel*` removes the lambda boilerplate at most call sites.
- `filtersChanged(int, QSet<QString>)`, `setFilters()`, `clearFilters()`, `clearAllFilters()`,
  `dataType()` keep their names and semantics.
- Bool and numeric comparison behavior moves unchanged.
- `SuBoolUtils` is folded into the proxy's `.cpp` as a local helper; it does not move to QCW.

### 5.3 `QcwTableDataType`

- The ten cell types (`Bool`, `Char`, `Int`, `Long`, `Double`, `Timestamp`, `String`,
  `DateString`, `TimeString`, `DateTimeString`) are preserved.
- A `Q_NAMESPACE` + `Q_ENUM_NS` header replaces the gusu `QObject` + `Q_ENUM` class: the enum
  needs no object, and `QcwEnumUtils` already supports `Q_ENUM_NS`.

### 5.4 `QcwColumnMeta`

- Pure struct + the two serialization helpers.
- The serialized format (`"%1 %2 %3"` with the alias escaping) must stay byte-compatible with
  existing gusu sessions; the column-info state is part of the view's saved state.

### 5.5 `QcwViewConfigureDialog`

- The column visibility/order dialog moves as a generic widget.
- It uses `QcwFixedRowHeightItemDelegate` and the overlay scroll bar helpers, both already in
  QCW.
- The dialog is not a `QcwView`; it is a `QDialog` owned by the action handler.

### 5.6 Tree models

No tree model moves. gusu's `SuProjectModel`, `SuOutlineModel`, `SuSearchResultsModel`,
`SuVcsChangesModel` etc. already derive from QCW's `QcwTreeModel` / `QcwTreeProxyModel` /
`QcwTreeItem`, so `QcwTreeView` consumes them unchanged.

---

## 6. Table view details

- `setModels()` wires `QcwTableView::setModel(proxy)`, sets the proxy's source, configures
  selection (`ExtendedSelection`, `SelectItems`), sorting, the fixed row height, hidden vertical
  header default and the context menu. The widget does not reparent or delete either model.
- The appearance is fixed at construction: the vertical header's default section size is
  `QcwFixedRowHeightItemDelegate::RowHeight` (26) and the icon size is
  `QcwFixedRowHeightItemDelegate::IconSize` (16). A consumer that wants a different size changes
  it explicitly; the default is what makes every table in an application line up.
- The `editable` parameter of the old `SuTableView::setupUi()` is gone; editability is
  `QcwTableModel::setEditable()` before installing the model, or via the model itself.
- The old `QTableView* view` injection parameter is gone: `QcwTableView` *is* the view.
- The old `QSplitter` is gone: it only held the internal view and was unused by gusu.
- `copySelection()` implements the existing clipboard semantics; `exportToCsv()` writes the
  visible rows/columns through the proxy.
- The filter-by-column and goto-line dialogs stay private classes in `QcwTableView.cpp`; they
  are implementation details, not API.
- `restoreState()` before `setModels()` stores the state and applies it when the models arrive,
  preserving gusu's create/restore ordering.

## 7. Tree view details

- `setModels()` clears the filter text, installs the new source/proxy pair, releases the old
  selection model with `deleteLater()`, re-wires the filter edit and re-evaluates action states.
  This is the behavior the gusu Outline depends on.
- The filter bar is **top only**. All existing gusu `setupUi()` calls pass
  `filterBarAtTop = true`, so the `filterBarAtTop` parameter is dropped. The `QLineEdit` is a
  child of the view positioned in the viewport's top margin (`setViewportMargins()` plus
  `resizeEvent`), with the object name `filterEdit` preserved for tests.
- `showFilterBar` toggles the bar, adjusts the viewport margin and clears the filter when hiding.
- `setFilterText()` on the proxy plus `expandToIndex`-style expansion preserves the
  expand-to-match behavior.
- A filter-text change first collapses the expanded rows with signals blocked and invalidates
  the proxy mapping. A large fully expanded tree otherwise makes the proxy remove/re-add rows
  one by one while the view updates thousands of persistent indexes, which freezes on a single
  typed character; the collapse is a filter-time reset, not a user collapse, and
  `expandToIndex` reopens the matching branches after the new mapping is built.
- The filter bar stays dynamic (`textChanged`) for trees of at most 2000 loaded rows. Above that
  the view estimates the loaded node count with a bounded traversal and applies non-empty text
  on `editingFinished` (Enter or focus loss), with a tooltip/placeholder hint; clearing the text
  still applies immediately. This does not remove the linear cost of one filter pass, it stops
  a typed query from stacking one pass per character.
- `saveState()` stores `expandedPaths` as `QVariantList<QStringList>` of `DisplayRole` text
  paths, exactly as today; restore expands the matching paths.
- `excludeRows()` remains protected virtual for gusu's project/outline overrides.
- Appearance is fixed at construction, matching the table: the constructor installs a
  `QcwFixedRowHeightItemDelegate` (a tree has no vertical header to set a row height on), sets the
  icon size to `QcwFixedRowHeightItemDelegate::IconSize` (16), enables uniform row heights and
  indents the hierarchy by `QcwTreeView::Indentation` (16). A composing view that paints rows
  itself installs its own delegate, derived from `QcwFixedRowHeightItemDelegate`, after
  construction; the row height contract then still holds.

## 8. State formats

The state maps keep the existing keys and value types, so a gusu session saved before the
migration restores after it:

| Key | View | Type |
|---|---|---|
| `columnInfo` | table | serialized `QcwColumnMeta` list |
| `headerState` | table | `QByteArray` (QHeaderView saveState) |
| `fillTableWidth` | table | `bool` |
| `adjustColumnWidthByHeader` | table | `bool` |
| `showLineNumber` | table | `bool` |
| `expandedPaths` | tree | `QVariantList` of `QStringList` |

`QcwTableView`/`QcwTreeView` expose `QVariantMap saveState() const` and
`void restoreState(const QVariantMap&)`. The gusu wrapper forwards them from/to
`QcwView::saveExtraState()` / `restoreExtraState()` without changing the keys.

## 9. Theming, icons and translations

- The tree's three icons (expand-all, collapse-all, filter) move into QCW's theme icon set:
  `qcw::Icon::ExpandAll`, `CollapseAll`, `Filter`, three codicon SVGs under
  `src/resources/icons`, updated `icons.qrc`, `QcwThemeIcons.cpp`, the icons README's
  CC-BY-4.0 attribution table and `theme_icons_test`.
- `QcwTreeView` uses `qcw::themeIcon()` for those actions. This is the only theming dependency
  of the widgets; it is a leaf module and does not pull in `QcwView` or the workbench.
- The table actions need no icons (same as today).
- The move brings roughly 45 `tr()` strings into QCW; add them to `qcw_zh_CN.ts` and
  `qcw_zh_TW.ts` (three new contexts: `QcwTableView`, `QcwTreeView`,
  `QcwViewConfigureDialog`).

## 10. gusu wrapper

After the QCW release, gusu's classes become composition wrappers:

```cpp
class SuTableView : public QcwView
{
public:
    QTableView* internalView() const;          // returns mTableView (QcwTableView*)
protected:
    void prepareExtraActions();                // inserts into mTableView->contextMenu()
    void updateActionsState();                 // updates mTableView actions
    bool postSetupUi();
private:
    QcwTableView* mTableView;
};

class SuTreeView : public QcwView
{
    // same shape around QcwTreeView
};
```

Responsibilities:

- **QCW widget**: the table/tree chrome, menu, standard actions, filter bar, state, CSV,
  dialogs, model/proxy wiring.
- **gusu wrapper**: `QcwView` lifecycle, view identity, `commandHandlers()`, `postSetupUi()`,
  `prepareExtraActions()`, `updateActionsState()`, `retranslateUi()`, `mainLayout()` and the
  status rows some views add, top-right toolbar, selection/topic publishing, business-specific
  handlers.
- `SuTableView::commandHandlers()` maps `QcwWindowActionIds::ActionCopy` to
  `mTableView->copySelection()` (and gusu's own commands as today).
- `saveExtraState()`/`restoreExtraState()` forward to `mTableView->saveState()` /
  `restoreState()`.
- `internalView()` returns the inner widget; it is already a `QTableView` / `QTreeView`.
- `setupUi()` configures the inner widget; the old `QTableView* view`, `editable` and
  `filterBarAtTop` parameters disappear.
- `splitter()` is removed (unused in gusu).
- `prepareExtraActions()` inserts derived actions into the widget's `contextMenu()` and looks up
  standard actions through `mTableView->action(id)` instead of `QcwView::namedActions()`.

### 10.1 Mapping widget actions to gusu commands (gusu's decision)

Because QCW widgets are local-action-only, gusu decides which ones to expose to the command and
key binding system. Two patterns are valid:

1. **Leave it local** — the action keeps its widget shortcut and does not appear in the Keys page.
   This is the right default for view-specific actions such as column configuration or expand
   all.
2. **Map it to a command** — gusu registers a `QcwCommandInfo` for the action, returns a
   `QcwCommandHandler` from `SuTableView::commandHandlers()` that calls
   `mTableView->action(id)->trigger()` (or a specific method), and clears the widget action's
   local shortcut so the command action owns the key. The action then appears in the Keys page
   and follows the normal command/key-binding rules.

`Copy` is the first candidate for pattern 2 because it already exists as the built-in
`ActionCopy` command; gusu should remove the widget's local `Ctrl+C` when that command answers.
Other actions can follow later without changing the QCW widget.

## 11. Migration phases

### Implementation status (2026-11-29)

| Item | Status |
|---|---|
| `QcwTableDataType`, `QcwColumnMeta`, `QcwTableModel`, `QcwTableProxyModel`, `QcwViewConfigureDialog` | Done in `src/widgets` |
| `QcwActionState`, `QcwTableView`, `QcwTreeView` | Done in `src/widgets` |
| `table_model_test`, `table_view_test`, `tree_view_test` | Done; all three pass |
| Three tree icons (`ExpandAll`, `CollapseAll`, `Filter`) | Done; `theme_icons_test` updated |
| Qt 6.10 minimum in CMake/README | Done |
| Translations for the new strings | Done |
| gusu wrapper migration | Done in the gusu repository |
| QCW demo usage of the new views | Pending |
| First in-tree consumer: `QcwKeysPreferencesPage` uses `QcwTableView` for its table | Done |

Implementation notes that differ from the plan:

- `QcwTreeView::setFilterHandler()` was added for composition: the standard Filter action calls
  the installed handler, or the protected `excludeRows()` when none is installed. A composing
  gusu wrapper sets the handler instead of subclassing the widget.
- `QcwTableModel::clearExtraData()` is virtual with a no-op default, not pure virtual, so a
  simple generic model does not need an override.
- `QcwTableDataType` is a `Q_NAMESPACE`/`Q_ENUM_NS` namespace, not a `QObject`.
- The table and tree views deliberately do not include any command, handler, key-binding or
  `QcwView` header.

### Phase 1 — model layer

1. Add `QcwTableDataType`, `QcwColumnMeta`, `QcwTableModel`, `QcwTableProxyModel`,
   `QcwViewConfigureDialog` to `src/widgets`, with QCW includes/export/Q_OBJECT adjustments.
2. Add `table_model_test` (port the gusu column/alias/flag/sort/filter cases, add column-meta
   round-trip and Bool filtering).
3. Switch gusu's table models/proxies/dialog to the QCW classes; `SuBoolUtils` stays in gusu.
4. Acceptance: QCW ctest green; gusu 107-test baseline green.

### Phase 2 — the two views

1. Add `QcwActionState`, `QcwTableView`, `QcwTreeView`, action-id structs, menus/actions, state,
   filter bar, CSV, dialogs.
2. Add `table_view_test` and `tree_view_test` (see §12).
3. Add the three theme icons and translations.
4. Acceptance: QCW ctest green; the widgets work in a plain `QApplication` without a workbench.

### Phase 3 — gusu wrappers

1. Rewrite `SuTableView`/`SuTreeView` as composition wrappers; move standard-action code out.
2. Update the 3 table and 7 tree derived views, their `prepareExtraActions()` /
   `updateActionsState()` code, includes and action lookups.
3. Delete `SuTreeViewExt`, `SuTableModelT`, and the old model/view sources.
4. Run gusu's 107-test baseline and manual smoke:
   Problems/Registers/Breakpoints; Project/Outline/Search/VCS/Debug/Executables; session
   save/restore.
5. Acceptance: gusu ctest green; saved `columnInfo`/`headerState`/`expandedPaths` restore.

### Phase 4 — release and cleanup

- QCW minor release (new classes only; no existing ABI change).
- gusu bumps its QCW submodule and hard-renames in one PR; all gusu plugins rebuild.
- Update the 9 gusu design documents that name the old classes.
- Update QCW README's widget list and module layout.

---

## 12. Tests

### 12.1 `table_model_test`

- Column names/types/aliases, `headerData`, `flags`, `columnCount`, `dataType`.
- `resetColumns()` with names + type ints/strings; `clearData()`.
- Bool and numeric sorting; per-column include/exclude filters; `filtersChanged`.
- `QcwColumnMeta` serialization round-trip and exact format.

### 12.2 `table_view_test`

- `setModels()` installs the proxy and configures sorting/selection.
- Every standard action exists under its id; menu contains them in order.
- `setActionState()` hides/disables; state persists across selection changes.
- Copy, CSV (temporary file content), column width/fill, show line number.
- `saveState()`/`restoreState()` round-trip, including restore-before-setModels.
- `contextMenu()` custom insertions survive a right click.

### 12.3 `tree_view_test`

- `setModels()` / `setModel()` re-wire the proxy, clear the filter and release the old selection.
- Filter bar visibility, `filterEdit` text and expand-to-match; top margin geometry.
- Expand/collapse actions and their local shortcuts; `showFilterBar` check state.
- `excludeRows()` override hook.
- `saveState()`/`restoreState()` expansion-path round-trip.
- Context menu actions and ids.

### 12.4 Regression

- `theme_icons_test` updated for the three new icons.
- Existing QCW tests unchanged.
- gusu's 107 tests, especially the table/outline/project/search/VCS/debug view tests.

---

## 13. Constraints and risks

1. **Session compatibility.** The state keys and column-meta format must not change; a gusu user
   upgrading QCW must keep column order, widths, filters and expansion.
2. **Object names and action ids.** Tests/plugins look up `filterEdit`,
   `showFilterBarAction`, `expandAllAction`, `collapseAllAction`, `filterAction`; keep the object
   names, and keep the action ids stable (renamed prefix aside). The action ids are now
   `QcwTableView/*` / `QcwTreeView/*`; gusu code and tests switch in the same PR.
3. **No duplicate definitions.** QCW `QcwTableView` and gusu `SuTableView` must not both exist in
   the same binary. gusu deletes the old implementation in the migration PR; a `using` alias is
   source-compatible only and does not preserve ABI, so it is not a substitute for deleting the
   old `.cpp`.
4. **Qt 6.10 minimum.** `beginFilterChange()` and `endFilterChange()` are Qt 6.10 APIs, and the
   widget migration keeps using them. QCW's declared minimum is raised to Qt 6.10 in the same
   change that adds these views; the CMake files and the README state the new minimum. qcw-docking
   keeps its own minimum declaration until its own release.
5. **Filter bar geometry.** The tree filter bar is implemented as a viewport-margin child. The
   resize/scroll geometry needs a dedicated test; all current gusu calls are top-only, so no
   bottom variant is required.
6. **Model ownership.** Both widgets borrow their models; they never reparent or delete them.
   The caller keeps ownership and must keep the models alive while the view uses them.
7. **Action ownership.** The widget owns its standard actions and menu. Actions inserted through
   `contextMenu()` keep their own owner; the widget does not delete them.
8. **gusu refactor scope.** The wrapper changes touch 10 derived views and their tests. Keep the
   business hooks (`postSetupUi`, `prepareExtraActions`, `updateActionsState`) and the state
   forwarding, and migrate one widget class at a time (tree first: 7 views, fewer dependencies;
   table second: 3 views).
9. **Translations.** The new strings are in the QCW catalogs; a missing translation still falls
   back to English.

---

## Appendix A — action ids

```
QcwTableView/copy
QcwTableView/configView
QcwTableView/adjustColumnsWidth
QcwTableView/gotoLine
QcwTableView/filterByColumn
QcwTableView/clearFilterOnColumn
QcwTableView/clearAllFilters
QcwTableView/exportToCSV
QcwTableView/adjustColumnWidthByHeader
QcwTableView/fillTableWidth
QcwTableView/showLineNumber

QcwTreeView/expandAll
QcwTreeView/collapseAll
QcwTreeView/filter
QcwTreeView/showFilterBar
```

## Appendix B — state keys

```
table: columnInfo, headerState, fillTableWidth, adjustColumnWidthByHeader, showLineNumber
tree:  expandedPaths
```
