// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

// Checks the plain QcwTableView: model wiring, standard actions, action-state overrides,
// clipboard copy, CSV export and the column/header state round-trip.

#include "QcwFixedRowHeightItemDelegate.h"
#include "QcwTableModel.h"
#include "QcwTableProxyModel.h"
#include "QcwTableView.h"
#include "QcwViewConfigureDialog.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QFile>
#include <QMenu>
#include <QHeaderView>
#include <QStringList>
#include <QListWidget>
#include <QTemporaryDir>
#include <QTextStream>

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

class TestTableModel : public QcwTableModel
{
public:
    struct Row
    {
        QString name;
        int value { 0 };
    };

    TestTableModel()
    {
        resetColumns({ QStringLiteral("Name"), QStringLiteral("Value") },
                     { QcwTableDataType::String, QcwTableDataType::Int });
        mRows = { { QStringLiteral("alpha"), 10 }, { QStringLiteral("beta"), 2 } };
    }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : mRows.size();
    }

    QVariant data(const QModelIndex& index, int role) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= mRows.size())
        {
            return {};
        }

        const auto& row = mRows.at(index.row());
        if (role == Qt::DisplayRole || role == Qt::EditRole)
        {
            return index.column() == 0 ? QVariant { row.name } : QVariant { row.value };
        }
        return {};
    }

protected:
    void clearExtraData() override
    {
        mRows.clear();
    }

private:
    QList<Row> mRows;
};

} // namespace

int main(int argc, char* argv[])
{
    QApplication app { argc, argv };

    TestTableModel model;
    QcwTableProxyModel proxy { &model };
    QcwTableView view;
    view.resize(640, 360);
    view.show();
    view.setModels(&model, &proxy);
    settle();

    check(view.model() == &proxy, "the view installs the proxy");
    check(view.sourceModel() == &model, "the source model is exposed");
    check(view.proxyModel() == &proxy, "the proxy is exposed");

    // Appearance contract: same row height and icon size as QcwTreeView.
    check(view.verticalHeader()->defaultSectionSize() == QcwFixedRowHeightItemDelegate::RowHeight,
          "a row is RowHeight tall");
    check(view.iconSize() == QSize(QcwFixedRowHeightItemDelegate::IconSize, QcwFixedRowHeightItemDelegate::IconSize),
          "the icon size is IconSize");

    for (const auto& id :
         { QcwTableActionIds::Copy, QcwTableActionIds::ConfigView, QcwTableActionIds::AdjustColumnsWidth,
           QcwTableActionIds::GotoLine, QcwTableActionIds::FilterByColumn, QcwTableActionIds::ClearFilterOnColumn,
           QcwTableActionIds::ClearAllFilters, QcwTableActionIds::ExportToCSV,
           QcwTableActionIds::AdjustColumnWidthByHeader, QcwTableActionIds::FillTableWidth,
           QcwTableActionIds::ShowLineNumber })
    {
        check(view.action(id) != nullptr, "the standard action exists", QString::fromLatin1(id.data()));
    }

    QAction* config = view.action(QcwTableActionIds::ConfigView);
    check(config && view.contextMenu()->actions().contains(config), "the standard action is in the menu");

    check(view.setActionState(QcwTableActionIds::ConfigView, qcw::ActionState::Hidden),
          "setActionState accepts a standard action");
    check(!config->isVisible(), "a hidden action is hidden");
    view.setActionState(QcwTableActionIds::ConfigView, qcw::ActionState::Enabled);
    check(config->isVisible(), "restoring the state shows the action again");

    QAction* custom = view.contextMenu()->addAction(QStringLiteral("Custom Action"));
    check(view.contextMenu()->actions().contains(custom), "a custom action can be inserted");

    QMenu hostMenu;
    QAction* hostAction = hostMenu.addAction(QStringLiteral("Host Action"));
    view.setContextMenu(&hostMenu);
    check(view.contextMenu() == &hostMenu, "setContextMenu installs the host menu");
    check(hostMenu.actions().first() == hostAction, "the host action keeps its position");
    check(hostMenu.actions().contains(config), "the standard action is appended to the host menu");
    view.setContextMenu(nullptr);
    check(view.contextMenu() != &hostMenu && view.contextMenu()->actions().contains(config),
          "clearing the host menu restores the view menu");

    view.selectRow(0);
    settle();
    view.copySelection();
    const auto clipboard = QApplication::clipboard()->text();
    check(clipboard.contains(QStringLiteral("Name")) && clipboard.contains(QStringLiteral("Value")),
          "copySelection writes the header and a selected row", clipboard);

    QTemporaryDir directory;
    check(directory.isValid(), "a temporary directory is available");
    const auto csvPath = directory.filePath(QStringLiteral("table.csv"));
    view.exportToCsv(csvPath);
    QFile csvFile { csvPath };
    check(csvFile.open(QIODevice::ReadOnly), "the CSV file was written");
    const auto csv = QString::fromUtf8(csvFile.readAll());
    check(csv.contains(QStringLiteral("Name,Value")) && csv.contains(QStringLiteral("alpha,10")),
          "the CSV contains the header and a row", csv);

    view.setColumnHidden(1, true);
    view.setFillTableWidth(true);
    const auto state = view.saveState();
    check(state.contains(QStringLiteral("columnInfo")) && state.contains(QStringLiteral("headerState")),
          "saveState records the column and header state");
    check(state.value(QStringLiteral("fillTableWidth")).toBool(), "saveState records the fill mode");

    TestTableModel secondModel;
    QcwTableProxyModel secondProxy { &secondModel };
    QcwTableView secondView;
    secondView.restoreState(state);
    secondView.setModels(&secondModel, &secondProxy);
    settle();
    check(secondView.isColumnHidden(1), "restoreState before setModels is replayed");

    secondView.setFillTableWidth(false);
    const auto secondState = secondView.saveState();
    check(!secondState.value(QStringLiteral("fillTableWidth")).toBool(), "the fill mode can be changed");

    QcwViewConfigureDialog configureDialog { QStringLiteral("Test"), &secondView, secondView.horizontalHeader() };
    auto* columnList = configureDialog.findChild<QListWidget*>(QStringLiteral("listViewCols"));
    check(columnList && columnList->count() == 2, "the column dialog lists every column");

    view.setActionState(QcwTableActionIds::ShowLineNumber, qcw::ActionState::Disabled);
    QAction* showLines = view.action(QcwTableActionIds::ShowLineNumber);
    check(showLines && !showLines->isEnabled(), "a disabled action stays visible but not clickable");
    view.setActionState(QcwTableActionIds::ShowLineNumber, qcw::ActionState::Enabled);

    model.clearData();
    settle();
    check(view.action(QcwTableActionIds::Copy) != nullptr, "the standard actions survive an empty model");

    std::fprintf(stderr, "%s (%d failure(s))\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
