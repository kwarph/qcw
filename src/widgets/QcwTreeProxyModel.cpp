// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "QcwTreeProxyModel.h"

#include <utility>

QT_BEGIN_NAMESPACE

QcwTreeProxyModel::QcwTreeProxyModel(QObject* parent) :
    QSortFilterProxyModel { parent }
{
    setFilterCaseSensitivity(Qt::CaseInsensitive);
}

void QcwTreeProxyModel::setSourceModel(QAbstractItemModel* model)
{
    for (const QMetaObject::Connection& connection : std::as_const(mSourceConnections))
    {
        QObject::disconnect(connection);
    }
    mSourceConnections.clear();
    clearFilterCache();

    if (model)
    {
        const auto invalidate = [this]()
        {
            clearFilterCache();
        };
        mSourceConnections.append(QObject::connect(model, &QAbstractItemModel::rowsAboutToBeInserted, this, invalidate));
        mSourceConnections.append(QObject::connect(model, &QAbstractItemModel::rowsInserted, this, invalidate));
        mSourceConnections.append(QObject::connect(model, &QAbstractItemModel::rowsAboutToBeRemoved, this, invalidate));
        mSourceConnections.append(QObject::connect(model, &QAbstractItemModel::rowsRemoved, this, invalidate));
        mSourceConnections.append(QObject::connect(model, &QAbstractItemModel::rowsMoved, this, invalidate));
        mSourceConnections.append(QObject::connect(model, &QAbstractItemModel::dataChanged, this, invalidate));
        mSourceConnections.append(QObject::connect(model, &QAbstractItemModel::modelAboutToBeReset, this, invalidate));
        mSourceConnections.append(QObject::connect(model, &QAbstractItemModel::modelReset, this, invalidate));
        mSourceConnections.append(QObject::connect(model, &QAbstractItemModel::layoutAboutToBeChanged, this, invalidate));
        mSourceConnections.append(QObject::connect(model, &QAbstractItemModel::layoutChanged, this, invalidate));
        mSourceConnections.append(QObject::connect(model, &QAbstractItemModel::columnsInserted, this, invalidate));
        mSourceConnections.append(QObject::connect(model, &QAbstractItemModel::columnsRemoved, this, invalidate));
        mSourceConnections.append(QObject::connect(model, &QAbstractItemModel::columnsMoved, this, invalidate));
    }

    QSortFilterProxyModel::setSourceModel(model);
}

void QcwTreeProxyModel::beginFilterChange()
{
    clearFilterCache();
    QSortFilterProxyModel::beginFilterChange();
}

void QcwTreeProxyModel::endFilterChange(QSortFilterProxyModel::Direction direction)
{
    clearFilterCache();
    QSortFilterProxyModel::endFilterChange(direction);
}

QString QcwTreeProxyModel::filterText() const
{
    return mFilterText;
}

void QcwTreeProxyModel::clearFilterText()
{
    setFilterText(QString {});
}

void QcwTreeProxyModel::setFilterText(const QString& filterText)
{
    if (mFilterText == filterText)
    {
        return;
    }

    beginFilterChange();
    mFilterText = filterText;
    endFilterChange(Direction::Rows);
    emit filterTextChanged(filterText);
}

bool QcwTreeProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const
{
    const auto index = sourceModel()->index(sourceRow, 0, sourceParent);
    if (!index.isValid())
    {
        return false;
    }

    // The gate is consulted before the search text, so excluded rows stay hidden even
    // while the whole tree is shown.
    if (isRowExcluded(index))
    {
        return false;
    }

    if (mFilterText.isEmpty())
    {
        return true;
    }

    ensureFilterCache();
    if (mExcludedRows.value(index, true))
    {
        return false;
    }
    return mOwnMatches.value(index) || mAncestorMatches.value(index) || mSubtreeMatches.value(index);
}

bool QcwTreeProxyModel::isRowExcluded(const QModelIndex& sourceIndex) const
{
    return false;
}

bool QcwTreeProxyModel::rowMatchesFilter(const QModelIndex& sourceIndex) const
{
    const auto textMatches = [this, &sourceIndex](int column)
    {
        return sourceIndex.siblingAtColumn(column)
            .data(filterRole())
            .toString()
            .contains(mFilterText, filterCaseSensitivity());
    };

    const int keyColumn = filterKeyColumn();
    if (keyColumn >= 0)
    {
        if (textMatches(keyColumn))
        {
            return true;
        }
    }
    else
    {
        // columnCount() describes the children of the index, so the row's own count comes
        // from its parent.
        const int columnCount = sourceModel()->columnCount(sourceIndex.parent());
        for (int column = 0; column < columnCount; ++column)
        {
            if (textMatches(column))
            {
                return true;
            }
        }
    }

    return matchesAdditionalConditions(sourceIndex, mFilterText);
}

void QcwTreeProxyModel::ensureFilterCache() const
{
    if (mFilterCacheValid && mCachedFilterText == mFilterText &&
        mCachedFilterCase == filterCaseSensitivity() && mCachedFilterRole == filterRole() &&
        mCachedFilterKeyColumn == filterKeyColumn())
    {
        return;
    }

    clearFilterCache();
    mCachedFilterText = mFilterText;
    mCachedFilterCase = filterCaseSensitivity();
    mCachedFilterRole = filterRole();
    mCachedFilterKeyColumn = filterKeyColumn();
    if (sourceModel())
    {
        buildFilterCache(QModelIndex {}, false);
    }
    mFilterCacheValid = true;
}

void QcwTreeProxyModel::clearFilterCache() const
{
    mFilterCacheValid = false;
    mOwnMatches.clear();
    mExcludedRows.clear();
    mAncestorMatches.clear();
    mSubtreeMatches.clear();
}

bool QcwTreeProxyModel::buildFilterCache(const QModelIndex& parent, bool ancestorMatched) const
{
    const QAbstractItemModel* model = sourceModel();
    if (!model)
    {
        return false;
    }

    bool subtreeHasMatch = false;
    const int rowCount = model->rowCount(parent);
    for (int row = 0; row < rowCount; ++row)
    {
        const QModelIndex index = model->index(row, 0, parent);
        if (!index.isValid())
        {
            continue;
        }

        const bool excluded = isRowExcluded(index);
        const bool ownMatch = !excluded && rowMatchesFilter(index);
        mExcludedRows.insert(index, excluded);
        mOwnMatches.insert(index, ownMatch);
        mAncestorMatches.insert(index, ancestorMatched);
        const bool descendantMatched =
            buildFilterCache(index, ancestorMatched || (!excluded && ownMatch));
        mSubtreeMatches.insert(index, descendantMatched);
        if (!excluded && (ownMatch || descendantMatched))
        {
            subtreeHasMatch = true;
        }
    }
    return subtreeHasMatch;
}

bool QcwTreeProxyModel::matchesAdditionalConditions(const QModelIndex& sourceIndex, const QString& filterText) const
{
    return false;
}

QT_END_NAMESPACE
