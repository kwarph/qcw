// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "QcwGlobal.h"
#include "QcwTableDataType.h"

#include <QMap>
#include <QSet>
#include <QSortFilterProxyModel>

#include <functional>

QT_BEGIN_NAMESPACE

class QcwTableModel;

/**
 * @class QcwTableProxyModel
 * @brief The sorting and per-column filtering proxy used by @c QcwTableView.
 *
 * @details Each column may carry an include or exclude set of strings. A row is accepted when
 * every column that has a non-empty filter matches it: an include filter requires the cell text
 * to be in the set, an exclude filter requires it not to be. An empty filter accepts every row.
 *
 * Sorting is typed: @c Bool, @c Char, @c Int, @c Long and @c Timestamp compare as integers,
 * @c Double compares as a floating-point number, and every string-like type compares as text.
 * The type of a column comes from the injected @c DataTypeGetter; a proxy built from a
 * @c QcwTableModel takes it from the model.
 *
 * @par Filter changes
 * @c setFilters() and @c clearAllFilters() announce the change through
 * @c beginFilterChange() / @c endFilterChange(QSortFilterProxyModel::Direction::Rows), which
 * requires Qt 6.10, and emit @c filtersChanged() for each column that changed.
 *
 * @note The proxy does not own its source model.
 * @see QcwTableModel, QcwTableView
 */
class QCW_EXPORT QcwTableProxyModel : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    /// Returns the data type of the column at the given index.
    using DataTypeGetter = std::function<QcwTableDataType::Type(int)>;

    /**
     * @brief Builds a proxy with an explicit type getter.
     * @param dataTypeGetter Column type lookup; an empty function makes every column a string.
     * @param parent The parent object, or nullptr.
     */
    explicit QcwTableProxyModel(DataTypeGetter dataTypeGetter, QObject* parent = nullptr);

    /**
     * @brief Builds a proxy whose column types come from @p source.
     * @param source The source model, or nullptr; the proxy does not take ownership.
     * @param parent The parent object, or nullptr.
     * @details Installs @p source as the source model and reads each column's type through
     *          @c QcwTableModel::dataType(). A null source leaves the proxy empty and every
     *          column a string until a source is installed.
     */
    explicit QcwTableProxyModel(QcwTableModel* source, QObject* parent = nullptr);

    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    /// The include/exclude filter set of @p column; empty when none is set.
    QSet<QString> filters(int column) const;

    /// Clears the filter of @p column, keeping its include/exclude mode.
    void clearFilters(int column);

    /**
     * @brief Sets the filter of @p column.
     * @param column Column index.
     * @param filters The values to match; an empty set accepts every value.
     * @param isIncluding True for an include filter, false for an exclude filter.
     * @details Emits @c filtersChanged(column, filters) when anything actually changed.
     */
    void setFilters(int column, const QSet<QString>& filters, bool isIncluding);

    /// The type of @p column, as reported by the injected getter.
    QcwTableDataType::Type dataType(int column) const;

    /// Clears every column filter and emits @c filtersChanged() for each changed column.
    void clearAllFilters();

signals:
    /// Emitted after the filter set of @p column changed.
    void filtersChanged(int column, const QSet<QString>& filters);

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;
    bool lessThan(const QModelIndex& left, const QModelIndex& right) const override;

private:
    QMap<int, QSet<QString>> mFilters;
    QMap<int, bool> mIsIncludeFilters;
    DataTypeGetter mDataTypeGetter;
};

QT_END_NAMESPACE
