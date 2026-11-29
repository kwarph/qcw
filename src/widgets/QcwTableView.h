// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "QcwActionState.h"
#include "QcwGlobal.h"

#include <QMap>
#include <QVariantMap>
#include <QTableView>

QT_BEGIN_NAMESPACE

class QAction;
class QMenu;
class QcwTableModel;
class QcwTableProxyModel;
class QcwTableViewPrivate;

/**
 * @struct QcwTableActionIds
 * @brief Identifies the standard actions of @c QcwTableView's context menu.
 *
 * @details Each value is the key @c QcwTableView::action() looks up. The ids stay stable across
 * translations: the action text changes with the language, the id does not.
 *
 * @see QcwTableView::action(), QcwTableView::contextMenu()
 */
struct QCW_EXPORT QcwTableActionIds
{
    /// Copy the selection to the clipboard as tab-separated text.
    static constexpr QLatin1String Copy { "QcwTableView/copy" };
    /// Open the column visibility/order dialog.
    static constexpr QLatin1String ConfigView { "QcwTableView/configView" };
    /// Resize every column to its contents.
    static constexpr QLatin1String AdjustColumnsWidth { "QcwTableView/adjustColumnsWidth" };
    /// Jump to a row by number.
    static constexpr QLatin1String GotoLine { "QcwTableView/gotoLine" };
    /// Filter the current column by values.
    static constexpr QLatin1String FilterByColumn { "QcwTableView/filterByColumn" };
    /// Clear the current column's filter.
    static constexpr QLatin1String ClearFilterOnColumn { "QcwTableView/clearFilterOnColumn" };
    /// Clear every column filter.
    static constexpr QLatin1String ClearAllFilters { "QcwTableView/clearAllFilters" };
    /// Write the visible table to a CSV file.
    static constexpr QLatin1String ExportToCSV { "QcwTableView/exportToCSV" };
    /// Size columns from their header text.
    static constexpr QLatin1String AdjustColumnWidthByHeader { "QcwTableView/adjustColumnWidthByHeader" };
    /// Checkable: stretch the columns to fill the view.
    static constexpr QLatin1String FillTableWidth { "QcwTableView/fillTableWidth" };
    /// Checkable: show the vertical header as a line-number gutter.
    static constexpr QLatin1String ShowLineNumber { "QcwTableView/showLineNumber" };
};

/**
 * @class QcwTableView
 * @brief A table view with the filtering, context menu, column configuration and state that a
 *        typical data panel needs.
 *
 * @details The class is a plain @c QTableView: it can live in any widget hierarchy and does not
 * depend on @c QcwView, the command registry or the key binding registry. It owns one context
 * menu and one standard action per entry in @c QcwTableActionIds; the menu is built once and
 * returned by @c contextMenu(), the actions are returned by @c action(), and an application may
 * insert its own actions into the menu.
 *
 * The standard actions have local shortcuts with @c Qt::WidgetShortcut context, exactly like the
 * context menu of a text editor. They are not commands and do not appear in the QCW Keys page
 * unless an application maps them to commands itself.
 *
 * @par Models
 * @c setModels() installs a @c QcwTableModel and a @c QcwTableProxyModel over it. Both are
 * borrowed: the view never reparents or deletes them, and the caller keeps them alive for as
 * long as the view uses them.
 *
 * @par State
 * @c saveState() returns the column order/visibility, the header state, the column width mode and
 * the line-number visibility, using the same keys as gusu's existing table views. @c restoreState()
 * accepts a state before @c setModels() and replays it when the models arrive.
 *
 * @note The view does not own its source/proxy models; it owns its menu, standard actions and
 *       dialogs created by those actions.
 * @see QcwTableModel, QcwTableProxyModel, QcwColumnMeta, QcwViewConfigureDialog
 */
class QCW_EXPORT QcwTableView : public QTableView
{
    Q_OBJECT

public:
    explicit QcwTableView(QWidget* parent = nullptr);
    ~QcwTableView() override;

    /**
     * @brief Installs the source model/proxy pair.
     * @param source The source model; borrowed.
     * @param proxy The filtering proxy over @p source; borrowed.
     * @param sortable Whether clicking a header sorts the view.
     *
     * @details Wires the proxy to the source, installs the proxy as this view's model, configures
     * the headers, selection and row height, connects the selection changes that drive the
     * standard actions, and applies a state that was restored before the models arrived. A null
     * model leaves the view unchanged and logs a warning.
     */
    void setModels(QcwTableModel* source, QcwTableProxyModel* proxy, bool sortable = true);

    QcwTableModel* sourceModel() const;
    QcwTableProxyModel* proxyModel() const;

    /**
     * @brief The menu a right click shows.
     * @return The application-provided menu installed with setContextMenu(), or the view-owned
     *         menu when none was installed.
     */
    QMenu* contextMenu() const;

    /**
     * @brief Makes @p menu the menu a right click shows, instead of the view-owned menu.
     * @param menu The host's menu; nullptr restores the view-owned menu.
     *
     * @details A view that composes this widget into a larger context menu installs that menu
     * here so late additions and @c QMenu::aboutToShow handlers on the host menu still apply.
     * The view appends its standard actions and separators to @p menu at the end, preserving
     * their order; the view-owned menu keeps its own copy.
     *
     * Call it after the host has added its view-specific actions, so the standard entries stay
     * at the bottom of the menu.
     */
    void setContextMenu(QMenu* menu);

    /// The standard action with @p actionId, or nullptr.
    QAction* action(const QLatin1String& actionId) const;

    /**
     * @brief Sets a persistent state for a standard action.
     * @return True when @p actionId names a standard action.
     * @details The state outlives the per-selection visibility/enabled update; @c Hidden keeps
     *          the entry out of the menu, @c Disabled keeps it visible but not clickable, and
     *          @c Enabled hands it back to the view's rules.
     */
    bool setActionState(const QLatin1String& actionId, qcw::ActionState state);

    /// The state last set for @p actionId, or @c qcw::ActionState::Enabled.
    qcw::ActionState actionState(const QLatin1String& actionId) const;

    /// Re-evaluates the standard actions from the current model and selection.
    void updateActionStates();

    /// Copies the selected cells as tab-separated text, with a header line.
    void copySelection();

    /// Writes the visible rows and columns as CSV; does nothing when the file cannot be opened.
    void exportToCsv(const QString& fileName) const;

    /// Sets the "fill table width" mode and its action's checked state.
    void setFillTableWidth(bool fill);

    /// Resizes the columns according to the fill/header modes.
    void adjustColumnsWidth();

    /**
     * @brief The column, header and view state, using the existing gusu keys.
     * @details Keys: @c columnInfo, @c headerState, @c fillTableWidth,
     *          @c adjustColumnWidthByHeader, @c showLineNumber. Returns an empty map before
     *          @c setModels().
     */
    QVariantMap saveState() const;

    /**
     * @brief Restores a state produced by @c saveState().
     * @details A state received before the models are installed is remembered and applied by the
     *          next @c setModels().
     */
    void restoreState(const QVariantMap& state);

protected:
    void changeEvent(QEvent* event) override;

private:
    QcwTableViewPrivate* impl;
};

QT_END_NAMESPACE
