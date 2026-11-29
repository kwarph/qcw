// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

// Checks the shared table model base, its typed proxy and the column metadata record.

#include "QcwColumnMeta.h"
#include "QcwEnumUtils.h"
#include "QcwTableDataType.h"
#include "QcwTableModel.h"
#include "QcwTableProxyModel.h"

#include <QApplication>
#include <QStringList>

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

class TestTableModel : public QcwTableModel
{
public:
    struct Row
    {
        QString name;
        int value { 0 };
        bool flag { false };
    };

    TestTableModel()
    {
        resetColumns({ QStringLiteral("Name"), QStringLiteral("Value"), QStringLiteral("Flag") },
                     { QcwTableDataType::String, QcwTableDataType::Int, QcwTableDataType::Bool });
        mRows = {
            { QStringLiteral("gamma"), 30, true },
            { QStringLiteral("alpha"), 10, false },
            { QStringLiteral("beta"), 2, true },
        };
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
            switch (index.column())
            {
            case 0:
                return row.name;
            case 1:
                return row.value;
            case 2:
                return row.flag;
            default:
                break;
            }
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
    check(model.columnCount() == 3, "resetColumns sets the column count");
    check(model.rowCount() == 3, "the subclass supplies the rows");
    check(model.dataType(1) == QcwTableDataType::Int, "the numeric type is retained");
    check(QcwEnumUtils<QcwTableDataType::Type>::key(QcwTableDataType::Bool) == QStringLiteral("Bool"),
          "the data type enum is registered with the meta-object system");

    model.setColumnAliases({ { QStringLiteral("Name"), QStringLiteral("Title") } });
    check(model.headerData(0, Qt::Horizontal, Qt::DisplayRole).toString() == QStringLiteral("Title"),
          "the display header uses the alias");
    check(model.headerData(0, Qt::Horizontal, Qt::EditRole).toString() == QStringLiteral("Name"),
          "the edit header keeps the canonical name");

    check(!(model.flags(model.index(0, 0)) & Qt::ItemIsEditable), "cells are read-only by default");
    model.setEditable(true);
    check(model.flags(model.index(0, 0)) & Qt::ItemIsEditable, "editable models expose ItemIsEditable");

    QcwTableProxyModel proxy { &model };
    check(proxy.rowCount() == 3, "the convenience constructor starts with every row");

    proxy.sort(1, Qt::AscendingOrder);
    check(proxy.data(proxy.index(0, 0)).toString() == QStringLiteral("beta"), "numeric sort puts 2 first");
    check(proxy.data(proxy.index(1, 0)).toString() == QStringLiteral("alpha"), "numeric sort puts 10 second");
    check(proxy.data(proxy.index(2, 0)).toString() == QStringLiteral("gamma"), "numeric sort puts 30 last");

    proxy.setFilters(0, { QStringLiteral("alpha") }, true);
    check(proxy.rowCount() == 1, "an include filter keeps only matching rows");
    proxy.clearFilters(0);
    check(proxy.rowCount() == 3, "clearing the filter restores every row");

    proxy.setFilters(0, { QStringLiteral("alpha") }, false);
    check(proxy.rowCount() == 2, "an exclude filter drops matching rows");
    proxy.clearAllFilters();
    check(proxy.rowCount() == 3, "clearAllFilters restores every row");

    proxy.setFilters(2, { QStringLiteral("yes") }, true);
    check(proxy.rowCount() == 2, "a bool filter understands yes/no spellings");
    proxy.clearAllFilters();

    QcwColumnMeta meta;
    meta.name = QStringLiteral("Build Output");
    meta.visibleColumn = 3;
    meta.visible = false;
    const auto decoded = QcwColumnMeta::fromString(meta.toString());
    check(decoded.name == meta.name && decoded.visibleColumn == 3 && !decoded.visible,
          "column metadata round-trips, including a name with spaces");

    const auto before = decoded;
    const auto malformed = QcwColumnMeta::fromString(QStringLiteral("broken"));
    check(malformed.name.isEmpty() && malformed.visibleColumn == -1 && malformed.visible,
          "malformed column metadata produces a default record");
    check(before.name == QStringLiteral("Build Output"), "parsing does not mutate an earlier record");

    model.clearData();
    check(model.rowCount() == 0 && proxy.rowCount() == 0, "clearData empties the model and its proxy");

    std::fprintf(stderr, "%s (%d failure(s))\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
