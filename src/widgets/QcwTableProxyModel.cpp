// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "QcwTableProxyModel.h"

#include "QcwTableModel.h"

#include <QRegularExpression>

QT_BEGIN_NAMESPACE

namespace
{

/// True for the values the model treats as boolean true in a filter set.
bool asBool(const QString& text)
{
    static const QRegularExpression truePattern { QStringLiteral(
        "^(1|[Yy][Ee][Ss]|[Oo][Kk]|[Oo][Nn]|[Tt][Rr][Uu][Ee])$") };
    return truePattern.match(text).hasMatch();
}

} // namespace

QcwTableProxyModel::QcwTableProxyModel(DataTypeGetter dataTypeGetter, QObject* parent) :
    QSortFilterProxyModel { parent }, mDataTypeGetter { std::move(dataTypeGetter) }
{
    if (!mDataTypeGetter)
    {
        mDataTypeGetter = [](int)
        {
            return QcwTableDataType::String;
        };
    }
}

QcwTableProxyModel::QcwTableProxyModel(QcwTableModel* source, QObject* parent) :
    QSortFilterProxyModel { parent }
{
    // Install the getter before the source: setSourceModel() may filter immediately.
    mDataTypeGetter = [source](int column)
    {
        return source ? source->dataType(column) : QcwTableDataType::String;
    };
    setSourceModel(source);
}

QVariant QcwTableProxyModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation == Qt::Vertical)
    {
        if (role == Qt::DisplayRole)
        {
            return section + 1;
        }

        if (role == Qt::TextAlignmentRole)
        {
            return (Qt::AlignRight | Qt::AlignVCenter).toInt();
        }
    }

    return QSortFilterProxyModel::headerData(section, orientation, role);
}

QSet<QString> QcwTableProxyModel::filters(int column) const
{
    return mFilters.value(column);
}

void QcwTableProxyModel::clearFilters(int column)
{
    setFilters(column, QSet<QString>(), true);
}

void QcwTableProxyModel::setFilters(int column, const QSet<QString>& filters, bool isIncluding)
{
    const bool filtersChangedValue = filters != mFilters.value(column);
    const bool modeChanged = isIncluding != mIsIncludeFilters.value(column, true);
    if (!filtersChangedValue && !modeChanged)
    {
        return;
    }

    beginFilterChange();
    mFilters.insert(column, filters);
    mIsIncludeFilters.insert(column, isIncluding);
    endFilterChange(Direction::Rows);

    emit filtersChanged(column, filters);
}

QcwTableDataType::Type QcwTableProxyModel::dataType(int column) const
{
    return mDataTypeGetter(column);
}

void QcwTableProxyModel::clearAllFilters()
{
    QList<int> changedColumns;
    for (auto it = mFilters.cbegin(); it != mFilters.cend(); ++it)
    {
        if (!it.value().isEmpty())
        {
            changedColumns.append(it.key());
        }
    }

    if (changedColumns.isEmpty())
    {
        return;
    }

    beginFilterChange();
    mFilters.clear();
    mIsIncludeFilters.clear();
    endFilterChange(Direction::Rows);

    for (const int column : changedColumns)
    {
        emit filtersChanged(column, QSet<QString>());
    }
}

bool QcwTableProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
{
    auto* source = sourceModel();
    if (!source)
    {
        return false;
    }

    const int columnCount = source->columnCount(sourceParent);
    for (int column = 0; column < columnCount; ++column)
    {
        const auto filterIt = mFilters.constFind(column);
        if (filterIt == mFilters.constEnd())
        {
            continue;
        }

        const auto& columnFilters = filterIt.value();
        if (columnFilters.isEmpty())
        {
            continue;
        }

        const auto index = source->index(sourceRow, column, sourceParent);
        const bool isIncluding = mIsIncludeFilters.value(column, true);

        if (mDataTypeGetter(column) == QcwTableDataType::Bool)
        {
            const bool value = source->data(index, Qt::EditRole).toBool();
            bool matches = false;
            for (const auto& filter : columnFilters)
            {
                if (asBool(filter) == value)
                {
                    matches = true;
                    break;
                }
            }

            if ((isIncluding && !matches) || (!isIncluding && matches))
            {
                return false;
            }

            continue;
        }

        const QString value = source->data(index, Qt::DisplayRole).toString();
        if (isIncluding && !columnFilters.contains(value))
        {
            return false;
        }

        if (!isIncluding && columnFilters.contains(value))
        {
            return false;
        }
    }

    return true;
}

bool QcwTableProxyModel::lessThan(const QModelIndex& left, const QModelIndex& right) const
{
    if (!left.isValid() || !right.isValid() || left.column() != right.column())
    {
        return false;
    }

    switch (mDataTypeGetter(left.column()))
    {
    case QcwTableDataType::Bool:
    case QcwTableDataType::Char:
    case QcwTableDataType::Int:
    case QcwTableDataType::Long:
    case QcwTableDataType::Timestamp:
        return left.data(Qt::EditRole).toLongLong() < right.data(Qt::EditRole).toLongLong();
    case QcwTableDataType::Double:
        return left.data(Qt::EditRole).toDouble() < right.data(Qt::EditRole).toDouble();
    default:
        return left.data(Qt::DisplayRole).toString() < right.data(Qt::DisplayRole).toString();
    }
}

QT_END_NAMESPACE
