// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "QcwTreeView.h"

#include "QcwFixedRowHeightItemDelegate.h"
#include "QcwOverlayScrollBarUtils.h"
#include "QcwThemeIcons.h"
#include "QcwTreeProxyModel.h"

#include <QAction>
#include <QEvent>
#include <QFrame>
#include <QItemSelectionModel>
#include <QLineEdit>
#include <QList>
#include <QMenu>
#include <QResizeEvent>
#include <QVBoxLayout>

#include <utility>

QT_BEGIN_NAMESPACE

namespace
{
/// Above this many loaded rows the filter bar waits for editingFinished instead of refiltering
/// on every textChanged. The loaded count is bounded by this limit while estimating, so the
/// decision itself stays cheap.
constexpr int DynamicFilterNodeLimit = 2000;
} // namespace

class QcwTreeViewPrivate
{
public:
    explicit QcwTreeViewPrivate(QcwTreeView* interface) :
        owner { interface }
    {
    }

    void setupUi();
    void prepareActions();
    void connectSelectionModel();
    void retranslateUi();
    void updateActionsState();
    void applyActionState(QAction* action, const QLatin1String& actionId, bool applicable, bool enabled);
    void updateFilterBarGeometry();
    void showContextMenu(const QPoint& position);

    QStringList indexPath(const QModelIndex& index) const;
    void collectExpandedPaths(const QModelIndex& parent, QVariantList& paths) const;
    bool restoreExpandedPath(const QStringList& path);
    void expandToIndex(const QModelIndex& parentIndex, const QString& filterText);
    void applyFilterText(const QString& text);
    bool usesDeferredFilter() const;
    int loadedNodeCount(int limit) const;
    void updateFilterHint(bool deferred);

    QcwTreeView* owner;
    QWidget* filterBar { nullptr };
    QLineEdit* filterEdit { nullptr };
    QFrame* line { nullptr };
    QAbstractItemModel* sourceModel { nullptr };
    QcwTreeProxyModel* proxyModel { nullptr };
    QMenu* menu { nullptr };
    // The application-provided menu a right click shows instead of menu, or nullptr.
    QMenu* externalMenu { nullptr };
    QMap<QString, QAction*> actions;
    QMap<QString, qcw::ActionState> actionStates;
    QAction* showFilterBarAction { nullptr };
    QAction* expandAllAction { nullptr };
    QAction* collapseAllAction { nullptr };
    QAction* filterAction { nullptr };
    QMetaObject::Connection selectionConnection;
    std::function<void()> filterHandler;
    QVariantMap pendingState;
    bool hasPendingState { false };
    bool sortable { true };
};

void QcwTreeViewPrivate::setupUi()
{
    owner->setFrameShape(QFrame::NoFrame);
    attachOverlayScrollBar(owner, owner);
    owner->setContextMenuPolicy(Qt::CustomContextMenu);
    owner->setSelectionMode(QAbstractItemView::ExtendedSelection);
    owner->setSelectionBehavior(QAbstractItemView::SelectRows);
    owner->setWordWrap(false);
    owner->setFocusPolicy(Qt::StrongFocus);
    owner->setSortingEnabled(sortable);

    // A tree has no vertical header, so the row height comes from the delegate. Applying it here
    // keeps the tree's rows the same height as a QcwTableView's; an application that needs a
    // taller row installs its own delegate, which is expected to keep RowHeight.
    owner->setItemDelegate(new QcwFixedRowHeightItemDelegate { owner });
    owner->setIconSize(QSize(QcwFixedRowHeightItemDelegate::IconSize, QcwFixedRowHeightItemDelegate::IconSize));
    owner->setUniformRowHeights(true);
    owner->setIndentation(QcwTreeView::Indentation);

    filterBar = new QWidget { owner };
    filterBar->setObjectName(QStringLiteral("filterBar"));

    auto* filterLayout = new QVBoxLayout { filterBar };
    filterLayout->setSpacing(0);
    filterLayout->setContentsMargins(0, 0, 0, 0);

    filterEdit = new QLineEdit { filterBar };
    filterEdit->setObjectName(QStringLiteral("filterEdit"));
    filterEdit->setFocusPolicy(Qt::ClickFocus);
    filterEdit->setClearButtonEnabled(true);
    filterEdit->setFrame(false);
    filterEdit->setTextMargins(2, 2, 2, 2);
    filterLayout->addWidget(filterEdit);

    line = new QFrame { filterBar };
    line->setObjectName(QStringLiteral("line"));
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    filterLayout->addWidget(line);

    filterBar->hide();

    menu = new QMenu { owner };
    prepareActions();

    QObject::connect(filterEdit, &QLineEdit::textChanged, owner, [this](const QString& text)
    {
        if (!proxyModel)
        {
            return;
        }

        const bool deferred = usesDeferredFilter();
        if (!text.isEmpty() && deferred)
        {
            updateFilterHint(deferred);
            return;
        }

        applyFilterText(text);
        updateFilterHint(deferred);
    });

    QObject::connect(filterEdit, &QLineEdit::editingFinished, owner, [this]()
    {
        if (!proxyModel || !filterEdit)
        {
            return;
        }

        const QString text = filterEdit->text();
        if (proxyModel->filterText() != text)
        {
            applyFilterText(text);
        }
    });

    QObject::connect(owner, &QWidget::customContextMenuRequested, owner, [this](const QPoint& position)
    {
        showContextMenu(position);
    });

    connectSelectionModel();
    retranslateUi();
    updateActionsState();
}

void QcwTreeViewPrivate::prepareActions()
{
    showFilterBarAction = new QAction { QcwTreeView::tr("Show Filter Bar"), owner };
    showFilterBarAction->setObjectName(QStringLiteral("showFilterBarAction"));
    showFilterBarAction->setShortcut(QKeySequence(QStringLiteral("S,F")));
    showFilterBarAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    showFilterBarAction->setStatusTip(QcwTreeView::tr("Show or hide the filter bar (press S then F)"));
    showFilterBarAction->setCheckable(true);
    showFilterBarAction->setChecked(false);
    QObject::connect(showFilterBarAction, &QAction::triggered, owner, [this](bool checked)
    {
        owner->setFilterBarVisible(checked);
        if (checked && filterEdit)
        {
            filterEdit->setFocus();
        }
    });

    expandAllAction = new QAction { QcwTreeView::tr("Expand All"), owner };
    expandAllAction->setIcon(qcw::themeIcon(qcw::Icon::ExpandAll));
    expandAllAction->setObjectName(QStringLiteral("expandAllAction"));
    expandAllAction->setShortcuts(
        { QKeySequence(QStringLiteral("X,A")), QKeySequence(QStringLiteral("Ctrl+Shift+E")) });
    expandAllAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    expandAllAction->setStatusTip(QcwTreeView::tr("Expand every row (press X then A, or Ctrl+Shift+E)"));
    QObject::connect(expandAllAction, &QAction::triggered, owner, &QTreeView::expandAll);

    collapseAllAction = new QAction { QcwTreeView::tr("Collapse All"), owner };
    collapseAllAction->setIcon(qcw::themeIcon(qcw::Icon::CollapseAll));
    collapseAllAction->setObjectName(QStringLiteral("collapseAllAction"));
    collapseAllAction->setShortcuts(
        { QKeySequence(QStringLiteral("C,A")), QKeySequence(QStringLiteral("Ctrl+Shift+C")) });
    collapseAllAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    collapseAllAction->setStatusTip(QcwTreeView::tr("Collapse every row (press C then A, or Ctrl+Shift+C)"));
    QObject::connect(collapseAllAction, &QAction::triggered, owner, &QTreeView::collapseAll);

    filterAction = new QAction { owner };
    filterAction->setIcon(qcw::themeIcon(qcw::Icon::Filter));
    filterAction->setObjectName(QStringLiteral("filterAction"));
    QObject::connect(filterAction, &QAction::triggered, owner, &QcwTreeView::runFilter);

    const auto add = [this](const QLatin1String& actionId, QAction* action)
    {
        actions.insert(QString(actionId), action);
        menu->addAction(action);
    };

    add(QcwTreeActionIds::ExpandAll, expandAllAction);
    add(QcwTreeActionIds::CollapseAll, collapseAllAction);
    menu->addSeparator();
    add(QcwTreeActionIds::Filter, filterAction);
    menu->addSeparator();
    add(QcwTreeActionIds::ShowFilterBar, showFilterBarAction);

    owner->addActions({ showFilterBarAction, expandAllAction, collapseAllAction, filterAction });
}

void QcwTreeViewPrivate::connectSelectionModel()
{
    QObject::disconnect(selectionConnection);
    selectionConnection = {};

    auto* selection = owner->selectionModel();
    if (!selection)
    {
        return;
    }

    selectionConnection = QObject::connect(selection, &QItemSelectionModel::selectionChanged, owner, [this]
    {
        updateActionsState();
    });
}

void QcwTreeViewPrivate::retranslateUi()
{
    if (filterEdit)
    {
        filterEdit->setPlaceholderText(QcwTreeView::tr("Filter"));
    }

    if (showFilterBarAction)
    {
        showFilterBarAction->setText(QcwTreeView::tr("Show Filter Bar"));
        showFilterBarAction->setStatusTip(QcwTreeView::tr("Show or hide the filter bar (press S then F)"));
    }
    if (expandAllAction)
    {
        expandAllAction->setText(QcwTreeView::tr("Expand All"));
        expandAllAction->setToolTip(QcwTreeView::tr("Expand All"));
        expandAllAction->setStatusTip(QcwTreeView::tr("Expand every row (press X then A, or Ctrl+Shift+E)"));
    }
    if (collapseAllAction)
    {
        collapseAllAction->setText(QcwTreeView::tr("Collapse All"));
        collapseAllAction->setToolTip(QcwTreeView::tr("Collapse All"));
        collapseAllAction->setStatusTip(QcwTreeView::tr("Collapse every row (press C then A, or Ctrl+Shift+C)"));
    }
    if (filterAction)
    {
        filterAction->setText(QcwTreeView::tr("Filter..."));
        filterAction->setToolTip(QcwTreeView::tr("Filter..."));
    }

    updateFilterHint(usesDeferredFilter());
}

void QcwTreeViewPrivate::applyActionState(QAction* action, const QLatin1String& actionId, bool applicable, bool enabled)
{
    if (!action)
    {
        return;
    }

    switch (actionStates.value(QString(actionId), qcw::ActionState::Enabled))
    {
    case qcw::ActionState::Hidden:
        action->setVisible(false);
        break;
    case qcw::ActionState::Disabled:
        action->setVisible(applicable);
        action->setEnabled(false);
        break;
    case qcw::ActionState::Enabled:
        action->setVisible(applicable);
        action->setEnabled(enabled);
        break;
    }
}

void QcwTreeViewPrivate::updateActionsState()
{
    const bool hasRows = proxyModel && proxyModel->rowCount() > 0;

    expandAllAction->setEnabled(hasRows);
    collapseAllAction->setEnabled(hasRows);
    filterAction->setEnabled(true);
    showFilterBarAction->setEnabled(true);
    showFilterBarAction->setChecked(owner->isFilterBarVisible());

    applyActionState(expandAllAction, QcwTreeActionIds::ExpandAll, true, hasRows);
    applyActionState(collapseAllAction, QcwTreeActionIds::CollapseAll, true, hasRows);
    applyActionState(filterAction, QcwTreeActionIds::Filter, true, true);
    applyActionState(showFilterBarAction, QcwTreeActionIds::ShowFilterBar, true, true);
}

void QcwTreeViewPrivate::updateFilterBarGeometry()
{
    if (!filterBar || !filterBar->isVisible())
    {
        return;
    }

    const int barHeight = filterBar->sizeHint().height();
    filterBar->setFixedHeight(barHeight);

    const QRect viewportGeometry = owner->viewport()->geometry();
    filterBar->setGeometry(viewportGeometry.x(), viewportGeometry.y() - barHeight, viewportGeometry.width(), barHeight);
}

void QcwTreeViewPrivate::showContextMenu(const QPoint& position)
{
    updateActionsState();
    QMenu* shown = externalMenu ? externalMenu : menu;
    shown->exec(owner->viewport()->mapToGlobal(position));
}

QStringList QcwTreeViewPrivate::indexPath(const QModelIndex& index) const
{
    QStringList path;
    for (QModelIndex current = index; current.isValid(); current = current.parent())
    {
        path.prepend(current.data(Qt::DisplayRole).toString());
    }
    return path;
}

void QcwTreeViewPrivate::collectExpandedPaths(const QModelIndex& parent, QVariantList& paths) const
{
    if (!proxyModel)
    {
        return;
    }

    for (int row = 0; row < proxyModel->rowCount(parent); ++row)
    {
        const auto index = proxyModel->index(row, 0, parent);
        if (!owner->isExpanded(index))
        {
            continue;
        }

        paths.append(indexPath(index));
        collectExpandedPaths(index, paths);
    }
}

bool QcwTreeViewPrivate::restoreExpandedPath(const QStringList& path)
{
    if (!proxyModel)
    {
        return false;
    }

    QModelIndex parent;
    for (const auto& label : path)
    {
        if (proxyModel->canFetchMore(parent))
        {
            proxyModel->fetchMore(parent);
        }

        QModelIndex next;
        for (int row = 0; row < proxyModel->rowCount(parent); ++row)
        {
            const auto candidate = proxyModel->index(row, 0, parent);
            if (candidate.data(Qt::DisplayRole).toString() == label)
            {
                next = candidate;
                break;
            }
        }

        if (!next.isValid())
        {
            return false;
        }

        parent = next;
        owner->expand(parent);
    }

    return parent.isValid();
}

void QcwTreeViewPrivate::expandToIndex(const QModelIndex& parentIndex, const QString& filterText)
{
    if (!proxyModel)
    {
        return;
    }

    for (int row = 0; row < proxyModel->rowCount(parentIndex); ++row)
    {
        const auto index = proxyModel->index(row, 0, parentIndex);
        if (index.data().toString().contains(filterText))
        {
            if (parentIndex.isValid())
            {
                owner->setExpanded(parentIndex, true);
                for (auto ancestor = parentIndex.parent(); ancestor.isValid(); ancestor = ancestor.parent())
                {
                    owner->setExpanded(ancestor, true);
                }
            }
        }
        else
        {
            expandToIndex(index, filterText);
        }
    }
}

void QcwTreeViewPrivate::applyFilterText(const QString& text)
{
    if (!proxyModel)
    {
        return;
    }

    if (!text.isEmpty() || !proxyModel->filterText().isEmpty())
    {
        // A fully expanded tree keeps a persistent index for every row. Changing the filter
        // then makes QSortFilterProxyModel remove/re-add those rows one at a time, and the
        // view keeps updating the expanded state, which can freeze a large ProjectView for
        // minutes on a single character. Collapse the view (without announcing it as a user
        // collapse) and rebuild the proxy mapping so the new filter starts from a clean,
        // collapsed pass; expandToIndex() then opens the matching branches again.
        const bool signalsBlocked = owner->blockSignals(true);
        owner->collapseAll();
        owner->blockSignals(signalsBlocked);
        proxyModel->invalidate();
    }

    proxyModel->setFilterText(text);
    if (!text.isEmpty())
    {
        expandToIndex(QModelIndex(), text);
    }
}

bool QcwTreeViewPrivate::usesDeferredFilter() const
{
    return loadedNodeCount(DynamicFilterNodeLimit) > DynamicFilterNodeLimit;
}

int QcwTreeViewPrivate::loadedNodeCount(int limit) const
{
    if (!sourceModel)
    {
        return 0;
    }

    int count = 0;
    QList<QModelIndex> pending;
    pending.append(QModelIndex {});
    while (!pending.isEmpty())
    {
        const QModelIndex parent = pending.takeLast();
        const int rows = sourceModel->rowCount(parent);
        count += rows;
        if (count > limit)
        {
            return count;
        }

        for (int row = 0; row < rows; ++row)
        {
            const QModelIndex child = sourceModel->index(row, 0, parent);
            if (child.isValid() && sourceModel->hasChildren(child))
            {
                pending.append(child);
            }
        }
    }
    return count;
}

void QcwTreeViewPrivate::updateFilterHint(bool deferred)
{
    if (!filterEdit)
    {
        return;
    }

    filterEdit->setProperty("deferredFilter", deferred);
    if (deferred)
    {
        filterEdit->setToolTip(
            QcwTreeView::tr("This tree is large: press Enter or leave the field to apply the filter."));
        if (filterEdit->text().isEmpty())
        {
            filterEdit->setPlaceholderText(QcwTreeView::tr("Filter (Enter to apply)"));
        }
    }
    else
    {
        filterEdit->setToolTip({});
        filterEdit->setPlaceholderText(QcwTreeView::tr("Filter"));
    }
}

// -----------------------------------------------------------------------------

QcwTreeView::QcwTreeView(QWidget* parent) :
    QTreeView { parent }, impl { new QcwTreeViewPrivate { this } }
{
    impl->setupUi();
}

QcwTreeView::~QcwTreeView()
{
    delete impl;
}

bool QcwTreeView::setModels(QAbstractItemModel* source, QcwTreeProxyModel* proxy)
{
    if (!source || !proxy)
    {
        return false;
    }

    if (impl->sourceModel == source && impl->proxyModel == proxy)
    {
        return true;
    }

    impl->sourceModel = source;
    impl->proxyModel = proxy;

    proxy->setSourceModel(source);

    auto* previousSelection = selectionModel();
    QTreeView::setModel(proxy);
    if (previousSelection && previousSelection != selectionModel())
    {
        previousSelection->deleteLater();
    }

    impl->connectSelectionModel();

    if (impl->filterEdit)
    {
        impl->filterEdit->clear();
    }
    impl->updateFilterHint(impl->usesDeferredFilter());

    impl->updateActionsState();

    if (impl->hasPendingState)
    {
        const auto pendingState = impl->pendingState;
        impl->pendingState.clear();
        impl->hasPendingState = false;
        restoreState(pendingState);
    }

    return true;
}

bool QcwTreeView::setModel(QcwTreeProxyModel* proxy)
{
    return proxy && setModels(proxy->sourceModel(), proxy);
}

QAbstractItemModel* QcwTreeView::sourceModel() const
{
    return impl->sourceModel;
}

QcwTreeProxyModel* QcwTreeView::proxyModel() const
{
    return impl->proxyModel;
}

QLineEdit* QcwTreeView::filterEdit() const
{
    return impl->filterEdit;
}

void QcwTreeView::setFilterBarVisible(bool visible)
{
    if (!impl->filterBar)
    {
        return;
    }

    impl->filterBar->setVisible(visible);
    impl->showFilterBarAction->setChecked(visible);

    if (visible)
    {
        const int barHeight = impl->filterBar->sizeHint().height();
        impl->filterBar->setFixedHeight(barHeight);
        setViewportMargins(0, barHeight, 0, 0);
        impl->updateFilterBarGeometry();
        impl->updateFilterHint(impl->usesDeferredFilter());
    }
    else
    {
        setViewportMargins(0, 0, 0, 0);
        if (impl->filterEdit)
        {
            impl->filterEdit->clear();
        }
    }

    impl->updateActionsState();
    viewport()->update();
}

bool QcwTreeView::isFilterBarVisible() const
{
    return impl->filterBar && !impl->filterBar->isHidden();
}

void QcwTreeView::setSortable(bool sortable)
{
    impl->sortable = sortable;
    setSortingEnabled(sortable);
}

QMenu* QcwTreeView::contextMenu() const
{
    return impl->externalMenu ? impl->externalMenu : impl->menu;
}

void QcwTreeView::setContextMenu(QMenu* menu)
{
    if (menu == impl->externalMenu)
    {
        return;
    }

    // Take the entries this widget contributed out of the previous host menu, so moving the
    // tree to another host does not leave them behind. Only the widget-owned entries are
    // removed; host entries and the host's own separators are untouched.
    if (impl->externalMenu)
    {
        for (auto* action : impl->menu->actions())
        {
            impl->externalMenu->removeAction(action);
        }
    }

    impl->externalMenu = menu;
    if (!menu || menu == impl->menu)
    {
        impl->externalMenu = nullptr;
        return;
    }

    // Append after the host's view-specific actions, so the generic tree navigation stays at
    // the bottom of the menu, which is where the gusu views had it before they used this
    // widget. The widget-owned menu keeps its copy for a later setContextMenu(nullptr).
    for (auto* action : impl->menu->actions())
    {
        if (!menu->actions().contains(action))
        {
            menu->addAction(action);
        }
    }
}

QAction* QcwTreeView::action(const QLatin1String& actionId) const
{
    return impl->actions.value(QString(actionId), nullptr);
}

bool QcwTreeView::setActionState(const QLatin1String& actionId, qcw::ActionState state)
{
    if (!impl->actions.contains(QString(actionId)))
    {
        return false;
    }

    impl->actionStates.insert(QString(actionId), state);
    impl->updateActionsState();
    return true;
}

qcw::ActionState QcwTreeView::actionState(const QLatin1String& actionId) const
{
    return impl->actionStates.value(QString(actionId), qcw::ActionState::Enabled);
}

void QcwTreeView::updateActionStates()
{
    impl->updateActionsState();
}

void QcwTreeView::runFilter()
{
    if (impl->filterHandler)
    {
        impl->filterHandler();
        return;
    }

    excludeRows();
}

void QcwTreeView::setFilterHandler(std::function<void()> handler)
{
    impl->filterHandler = std::move(handler);
}

QVariantMap QcwTreeView::saveState() const
{
    QVariantMap state;
    if (!impl->proxyModel)
    {
        return state;
    }

    QVariantList expandedPaths;
    impl->collectExpandedPaths(QModelIndex(), expandedPaths);
    state.insert(QStringLiteral("expandedPaths"), expandedPaths);
    return state;
}

void QcwTreeView::restoreState(const QVariantMap& state)
{
    if (!impl->proxyModel)
    {
        impl->pendingState = state;
        impl->hasPendingState = true;
        return;
    }

    if (!state.contains(QStringLiteral("expandedPaths")))
    {
        return;
    }

    collapseAll();
    const auto paths = state.value(QStringLiteral("expandedPaths")).toList();
    for (const auto& path : paths)
    {
        impl->restoreExpandedPath(path.toStringList());
    }

    impl->updateActionsState();
}

void QcwTreeView::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange)
    {
        impl->retranslateUi();
    }

    QTreeView::changeEvent(event);
}

void QcwTreeView::resizeEvent(QResizeEvent* event)
{
    QTreeView::resizeEvent(event);

    if (isFilterBarVisible())
    {
        const int barHeight = impl->filterBar->sizeHint().height();
        impl->filterBar->setFixedHeight(barHeight);
        setViewportMargins(0, barHeight, 0, 0);
    }

    impl->updateFilterBarGeometry();
}

void QcwTreeView::excludeRows()
{
}

QT_END_NAMESPACE
