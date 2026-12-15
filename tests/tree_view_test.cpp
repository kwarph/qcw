// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

// Checks the plain QcwTreeView: model wiring, filter bar, standard actions, action-state
// overrides, the filter-handler hook and the expansion-state round-trip.

#include "QcwFixedRowHeightItemDelegate.h"
#include "QcwTreeProxyModel.h"
#include "QcwTreeView.h"

#include <QAction>
#include <QApplication>
#include <QLineEdit>
#include <QMenu>
#include <QStandardItemModel>
#include <QStyleOptionViewItem>
#include <QVariantList>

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

void settle()
{
    for (int i = 0; i < 5; ++i)
    {
        QCoreApplication::processEvents();
    }
}

QStandardItemModel* makeTree(QObject* parent)
{
    auto* model = new QStandardItemModel { parent };
    auto* root = new QStandardItem { QStringLiteral("root") };
    auto* alpha = new QStandardItem { QStringLiteral("alpha") };
    alpha->appendRow(new QStandardItem { QStringLiteral("alpha-child") });
    root->appendRow(alpha);
    root->appendRow(new QStandardItem { QStringLiteral("beta") });
    model->appendRow(root);
    return model;
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app { argc, argv };

    auto* model = makeTree(&app);
    QcwTreeProxyModel proxy;
    proxy.setSourceModel(model);

    QcwTreeView view;
    view.resize(480, 360);
    view.show();
    check(view.setModels(model, &proxy), "the tree view accepts the model pair");
    settle();

    check(view.model() == &proxy, "the view installs the proxy");
    check(view.sourceModel() == model, "the source model is exposed");
    check(view.proxyModel() == &proxy, "the proxy is exposed");

    // Appearance contract: the same row height, icon size and indentation as the table view, so
    // every tree in the application lines up without each consumer repeating the settings.
    check(view.indentation() == QcwTreeView::Indentation, "the tree indents one level by Indentation",
          QString::number(view.indentation()));
    check(view.iconSize() == QSize(QcwFixedRowHeightItemDelegate::IconSize, QcwFixedRowHeightItemDelegate::IconSize),
          "the icon size is IconSize", QStringLiteral("%1x%2").arg(view.iconSize().width()).arg(view.iconSize().height()));
    check(view.uniformRowHeights(), "the rows are laid out with a uniform height");
    const auto* delegate = dynamic_cast<const QcwFixedRowHeightItemDelegate*>(view.itemDelegate());
    check(delegate != nullptr, "the tree installs the fixed-row-height delegate");
    if (delegate)
    {
        QStyleOptionViewItem option;
        const QModelIndex root = proxy.index(0, 0);
        check(delegate->sizeHint(option, root).height() == QcwFixedRowHeightItemDelegate::RowHeight,
              "a row is RowHeight tall");
    }
    check(view.filterEdit() != nullptr && view.filterEdit()->objectName() == QStringLiteral("filterEdit"),
          "the filter edit keeps its object name");

    for (const auto& id : { QcwTreeActionIds::ExpandAll, QcwTreeActionIds::CollapseAll, QcwTreeActionIds::Filter,
                            QcwTreeActionIds::ShowFilterBar })
    {
        check(view.action(id) != nullptr, "the standard tree action exists", QString::fromLatin1(id.data()));
    }

    QAction* showFilterBar = view.action(QcwTreeActionIds::ShowFilterBar);
    check(showFilterBar && view.contextMenu()->actions().contains(showFilterBar),
          "the standard action is in the context menu");
    check(!view.isFilterBarVisible(), "the filter bar starts hidden by default");

    // A composing view can lend the widget its own menu; the widget appends its standard
    // entries after the host's actions instead of replacing them.
    QMenu hostMenu;
    QAction* hostAction = hostMenu.addAction(QStringLiteral("Host Action"));
    view.setContextMenu(&hostMenu);
    check(view.contextMenu() == &hostMenu, "setContextMenu installs the host menu");
    check(hostMenu.actions().first() == hostAction, "the host action keeps its position");
    check(hostMenu.actions().contains(showFilterBar), "the standard action is appended to the host menu");
    view.setContextMenu(nullptr);
    check(view.contextMenu() != &hostMenu && view.contextMenu()->actions().contains(showFilterBar),
          "clearing the host menu restores the widget menu");

    view.setFilterBarVisible(true);
    settle();
    check(view.isFilterBarVisible() && showFilterBar->isChecked(), "the filter bar can be shown");
    check(view.filterEdit()->isVisible(), "the filter edit is visible with the bar");

    auto* filterBar = view.findChild<QWidget*>(QStringLiteral("filterBar"));
    check(filterBar && filterBar->geometry().bottom() <= view.viewport()->geometry().top(),
          "the filter bar sits in the reserved top margin");

    view.filterEdit()->setText(QStringLiteral("alpha"));
    settle();
    check(proxy.filterText() == QStringLiteral("alpha"), "typing in the filter bar updates the proxy");
    view.filterEdit()->clear();
    settle();

    QAction* expandAll = view.action(QcwTreeActionIds::ExpandAll);
    QAction* collapseAll = view.action(QcwTreeActionIds::CollapseAll);
    expandAll->trigger();
    settle();
    check(view.isExpanded(proxy.index(0, 0)), "Expand All expands the root");

    const auto state = view.saveState();
    const auto savedPaths = state.value(QStringLiteral("expandedPaths")).toList();
    check(!savedPaths.isEmpty(), "saveState records the expanded paths");
    collapseAll->trigger();
    check(!view.isExpanded(proxy.index(0, 0)), "Collapse All collapses the root");
    view.restoreState(state);
    check(view.isExpanded(proxy.index(0, 0)), "restoreState re-expands the saved path");

    int filterCollapses = 0;
    const QMetaObject::Connection filterCollapseConnection =
        QObject::connect(&view, &QTreeView::collapsed, [&filterCollapses](const QModelIndex&)
    {
        ++filterCollapses;
    });
    view.filterEdit()->setText(QStringLiteral("alpha"));
    settle();
    check(filterCollapses == 0, "filtering an expanded tree does not report the internal collapse as a user collapse");
    check(view.isExpanded(proxy.index(0, 0)), "filtering reopens the ancestor of a match");
    view.filterEdit()->clear();
    settle();
    QObject::disconnect(filterCollapseConnection);
    check(proxy.filterText().isEmpty(), "clearing the filter restores the unfiltered tree");

    bool filterHandlerRan = false;
    view.setFilterHandler([&filterHandlerRan]
    {
        filterHandlerRan = true;
    });
    view.action(QcwTreeActionIds::Filter)->trigger();
    check(filterHandlerRan, "the filter handler receives the Filter action");

    check(view.setActionState(QcwTreeActionIds::ExpandAll, qcw::ActionState::Hidden),
          "setActionState accepts a standard action");
    check(!expandAll->isVisible(), "a hidden action is hidden");
    view.setActionState(QcwTreeActionIds::ExpandAll, qcw::ActionState::Enabled);
    check(expandAll->isVisible(), "restoring the state shows the action again");

    auto* secondModel = makeTree(&app);
    QcwTreeProxyModel secondProxy;
    secondProxy.setSourceModel(secondModel);
    view.filterEdit()->setText(QStringLiteral("alpha"));
    check(view.setModels(secondModel, &secondProxy), "the tree view accepts a second model pair");
    settle();
    check(view.filterEdit()->text().isEmpty(), "switching models clears the filter text");
    check(view.model() == &secondProxy, "the second proxy is installed");

    {
        QStandardItemModel largeModel;
        auto* largeRoot = new QStandardItem(QStringLiteral("large-root"));
        largeModel.appendRow(largeRoot);
        for (int i = 0; i < 2200; ++i)
        {
            largeRoot->appendRow(new QStandardItem(i == 0 ? QStringLiteral("needle") : QStringLiteral("row_%1").arg(i)));
        }
        QcwTreeProxyModel largeProxy;
        largeProxy.setSourceModel(&largeModel);
        QcwTreeView largeView;
        largeView.show();
        check(largeView.setModels(&largeModel, &largeProxy), "the large tree view accepts the model pair");
        largeView.setFilterBarVisible(true);
        settle();
        check(largeView.filterEdit()->property("deferredFilter").toBool(),
              "a tree above the loaded-node limit uses deferred filtering");
        largeView.filterEdit()->setText(QStringLiteral("needle"));
        check(largeProxy.filterText().isEmpty(), "textChanged does not filter a large tree");
        largeView.filterEdit()->editingFinished();
        check(largeProxy.filterText() == QStringLiteral("needle"),
              "editingFinished applies the filter to a large tree");
        settle();
        check(largeProxy.rowCount() == 1, "the large tree keeps the ancestor of the match");
    }

    std::fprintf(stderr, "%s (%d failure(s))\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
