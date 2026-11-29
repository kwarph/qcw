// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "QcwTableModel.h"

#include "QcwEnumUtils.h"

QT_BEGIN_NAMESPACE

QcwTableModel::QcwTableModel(QObject* parent) :
    QAbstractTableModel { parent }
{
}

void QcwTableModel::setEditable(bool editable)
{
    if (mEditable == editable)
    {
        return;
    }

    mEditable = editable;
    if (rowCount() > 0 && columnCount() > 0)
    {
        emit dataChanged(index(0, 0), index(rowCount() - 1, columnCount() - 1), { Qt::ItemIsEditable });
    }
}

bool QcwTableModel::isEditable() const
{
    return mEditable;
}

void QcwTableModel::setColumnAliases(const QMap<QString, QString>& columnAliases)
{
    if (mColumnAliases == columnAliases)
    {
        return;
    }

    mColumnAliases = columnAliases;
    if (!mColumnNames.isEmpty())
    {
        emit headerDataChanged(Qt::Horizontal, 0, mColumnNames.size() - 1);
    }
}

QMap<QString, QString> QcwTableModel::columnAliases() const
{
    return mColumnAliases;
}

Qt::ItemFlags QcwTableModel::flags(const QModelIndex& index) const
{
    if (!index.isValid())
    {
        return Qt::ItemIsEnabled;
    }

    Qt::ItemFlags theFlags = QAbstractTableModel::flags(index);
    theFlags |= Qt::ItemIsSelectable;
    theFlags |= Qt::ItemIsEnabled;
    if (mEditable)
    {
        theFlags |= Qt::ItemIsEditable;
    }

    return theFlags;
}

QVariant QcwTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || section < 0 || section >= mColumnNames.size())
    {
        return {};
    }

    const auto& columnName = mColumnNames.at(section);
    switch (role)
    {
    case Qt::DisplayRole:
    {
        const auto it = mColumnAliases.constFind(columnName);
        return it != mColumnAliases.constEnd() ? it.value() : columnName;
    }
    case Qt::EditRole:
    case Qt::ToolTipRole:
        return columnName;
    case Qt::TextAlignmentRole:
        return QVariant::fromValue(Qt::AlignCenter);
    default:
        break;
    }

    return {};
}

int QcwTableModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : mColumnNames.size();
}

void QcwTableModel::resetColumns(const QStringList& columnNames, const QList<int>& columnTypes)
{
    beginResetModel();

    if (!mColumnNames.isEmpty())
    {
        clearExtraData();
    }

    mColumnNames = columnNames;
    mColumnTypes = columnTypes;

    const auto missingTypes = mColumnNames.size() - mColumnTypes.size();
    if (missingTypes > 0)
    {
        for (qsizetype i = 0; i < missingTypes; ++i)
        {
            mColumnTypes.append(QcwTableDataType::String);
        }
    }
    else if (missingTypes < 0)
    {
        mColumnTypes.erase(mColumnTypes.begin() + mColumnNames.size(), mColumnTypes.end());
    }

    endResetModel();
}

void QcwTableModel::resetColumns(const QStringList& columnNames, const QStringList& columnTypes)
{
    QList<int> types;
    types.reserve(columnTypes.size());

    for (const auto& columnType : columnTypes)
    {
        bool ok = false;
        const int value = QcwEnumUtils<QcwTableDataType::Type>::value(columnType, &ok);
        types.append(ok ? value : QcwTableDataType::String);
    }

    resetColumns(columnNames, types);
}

QcwTableDataType::Type QcwTableModel::dataType(int column) const
{
    if (column < 0 || column >= mColumnTypes.size())
    {
        return QcwTableDataType::String;
    }

    return static_cast<QcwTableDataType::Type>(mColumnTypes.at(column));
}

void QcwTableModel::clearData()
{
    beginResetModel();
    mColumnNames.clear();
    mColumnTypes.clear();
    clearExtraData();
    endResetModel();
}

void QcwTableModel::clearExtraData()
{
}

QT_END_NAMESPACE
