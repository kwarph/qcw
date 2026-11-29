// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "QcwActionState.h"
#include "QcwGlobal.h"

#include <QMap>
#include <QVariantMap>
#include <QTreeView>

#include <functional>

QT_BEGIN_NAMESPACE

class QAction;
class QLineEdit;
class QMenu;
class QcwTreeProxyModel;
class QcwTreeViewPrivate;

/**
 * @struct QcwTreeActionIds
 * @brief Identifies the standard actions of @c QcwTreeView's context menu.
 *
 * @details Each value is the key @c QcwTreeView::action() looks up. The ids stay stable across
 * translations.
 *
 * @see QcwTreeView::action(), QcwTreeView::contextMenu()
 */
struct QCW_EXPORT QcwTreeActionIds
{
    /// Expand every row.
    static constexpr QLatin1String ExpandAll { "QcwTreeView/expandAll" };
    /// Collapse every row.
    static constexpr QLatin1String CollapseAll { "QcwTreeView/collapseAll" };
    /// Run the view's selection-based row exclusion.
    static constexpr QLatin1String Filter { "QcwTreeView/filter" };
    /// Checkable: show or hide the filter bar.
    static constexpr QLatin1String ShowFilterBar { "QcwTreeView/showFilterBar" };
};

/**
 * @class QcwTreeView
 * @brief A tree view with a top filter bar, context-menu actions and expansion state.
 *
 * @details The class is a plain @c QTreeView and is independent of @c QcwView, the command
 * registry and the key binding registry. The filter bar is a child widget placed in the top
 * viewport margin, directly below the header; it is top-only because that is the placement every
 * current user of the gusu base view asks for. Its @c QLineEdit keeps the object name
 * @c filterEdit for tests.
 *
 * The context menu holds Expand All, Collapse All, Filter and Show Filter Bar. Their shortcuts
 * are local @c Qt::WidgetWithChildrenShortcut keys, and the actions are not commands. An
 * application that wants one of them in the Keys page maps it to a command itself.
 *
 * @par Filtering
 * The filter text goes to @c QcwTreeProxyModel::setFilterText(); matching ancestors are expanded.
 * The Filter action calls the injected filter handler (or the protected @c excludeRows() when no
 * handler is installed), which lets a composing view apply its own row-exclusion rules.
 *
 * @par State
 * @c saveState() records @c expandedPaths as @c QVariantList of @c QStringList display paths,
 * exactly like the existing gusu tree views.
 *
 * @see QcwTreeProxyModel, QcwActionState
 */
class QCW_EXPORT QcwTreeView : public QTreeView
{
    Q_OBJECT

public:
    explicit QcwTreeView(QWidget* parent = nullptr);
    ~QcwTreeView() override;

    /**
     * @brief Installs the source model/proxy pair and re-wires the view.
     * @param source The source model; borrowed.
     * @param proxy The filtering proxy over @p source; borrowed.
     * @return True when the pair was installed; false when either argument is null or the view
     *         was not constructed correctly.
     *
     * @details Clears the filter text, releases the previous selection model, connects the new
     * selection changes and applies a state that was restored before the models arrived.
     */
    bool setModels(QAbstractItemModel* source, QcwTreeProxyModel* proxy);

    /// @c setModels() with the source taken from @p proxy->sourceModel().
    bool setModel(QcwTreeProxyModel* proxy);

    // Keep the inherited overload visible next to the typed one above.
    using QTreeView::setModel;

    QAbstractItemModel* sourceModel() const;
    QcwTreeProxyModel* proxyModel() const;

    QLineEdit* filterEdit() const;
    void setFilterBarVisible(bool visible);
    bool isFilterBarVisible() const;

    /// Enables or disables header sorting; the default is enabled.
    void setSortable(bool sortable);

    QMenu* contextMenu() const;
    QAction* action(const QLatin1String& actionId) const;

    bool setActionState(const QLatin1String& actionId, qcw::ActionState state);
    qcw::ActionState actionState(const QLatin1String& actionId) const;

    /// Re-evaluates the standard actions from the current model and selection.
    void updateActionStates();

    /// Runs the Filter action's behavior: the installed handler, or excludeRows().
    void runFilter();

    /**
     * @brief Installs the callback the Filter action runs.
     * @details A composing view uses this to route the action to its own row-exclusion code.
     *          Without a handler the action calls @c excludeRows().
     */
    void setFilterHandler(std::function<void()> handler);

    /// The @c expandedPaths state; keys are preserved from the existing gusu views.
    QVariantMap saveState() const;

    /// Restores the expansion state; a state received before the models is replayed later.
    void restoreState(const QVariantMap& state);

protected:
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

    /// Default filter behavior; a direct subclass can override it.
    virtual void excludeRows();

private:
    QcwTreeViewPrivate* impl;
};

QT_END_NAMESPACE
