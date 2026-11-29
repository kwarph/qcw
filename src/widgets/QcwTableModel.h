// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "QcwGlobal.h"
#include "QcwTableDataType.h"

#include <QAbstractTableModel>
#include <QList>
#include <QMap>
#include <QStringList>

QT_BEGIN_NAMESPACE

/**
 * @class QcwTableModel
 * @brief Base of the table models whose columns have a name and a data type.
 *
 * @details The class carries the column schema only: column captions, their aliases, their
 * @c QcwTableDataType and whether cells are editable. It supplies @c flags(), @c headerData(),
 * @c columnCount(), @c resetColumns(), @c dataType() and @c clearData(); a subclass supplies the
 * rows through @c rowCount() and the cells through @c data(), exactly like any
 * @c QAbstractTableModel.
 *
 * @par Clearing
 * @c resetColumns() and @c clearData() call @c clearExtraData() before the model announces the
 * reset. A subclass that keeps its rows in a member overrides it to drop them; the default
 * implementation does nothing, so a model with no extra state needs no override.
 *
 * @par Column types
 * A type list shorter than the caption list is padded with @c QcwTableDataType::String; a longer
 * one is truncated. An unknown type name in the string overload also becomes @c String.
 *
 * @note The model does not own the rows of its subclass; it only knows the column schema.
 * @see QcwTableProxyModel, QcwTableView, QcwTableDataType
 */
class QCW_EXPORT QcwTableModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    /**
     * @brief Builds a model with no columns.
     * @param parent The parent object, or nullptr.
     */
    explicit QcwTableModel(QObject* parent = nullptr);

    /**
     * @brief Marks cells editable or read-only.
     * @details @c QcwTableView does not take an @c editable flag; call this on the model before
     *          or after installing it, and the view follows the model's @c flags().
     */
    void setEditable(bool editable);

    /// True when cells report @c Qt::ItemIsEditable.
    bool isEditable() const;

    /// Sets the display alias of a column, keyed by its canonical caption.
    void setColumnAliases(const QMap<QString, QString>& columnAliases);

    /// The display alias set for @p columnName, based on the canonical caption.
    QMap<QString, QString> columnAliases() const;

    Qt::ItemFlags flags(const QModelIndex& index) const override;

    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    int columnCount(const QModelIndex& parent = QModelIndex()) const override;

    /**
     * @brief Replaces the column schema from captions and numeric types.
     * @param columnNames Canonical column captions.
     * @param columnTypes One @c QcwTableDataType value per column.
     * @details Pads a short type list with @c String and truncates a long one. A non-empty
     *          previous schema is cleared through @c clearExtraData().
     */
    void resetColumns(const QStringList& columnNames, const QList<int>& columnTypes);

    /**
     * @brief Replaces the column schema from captions and type names.
     * @param columnNames Canonical column captions.
     * @param columnTypes One @c QcwTableDataType key per column; unknown keys become @c String.
     */
    void resetColumns(const QStringList& columnNames, const QStringList& columnTypes);

    /// The type of @p column; @c String when the column is outside the schema.
    QcwTableDataType::Type dataType(int column) const;

    /**
     * @brief Empties the schema and asks the subclass to drop its rows.
     * @details Announces a model reset around @c clearExtraData().
     */
    void clearData();

protected:
    /**
     * @brief Drops whatever the subclass keeps besides the column schema.
     * @details Called inside the model reset that @c resetColumns() and @c clearData() announce.
     *          The default implementation does nothing.
     */
    virtual void clearExtraData();

private:
    QStringList mColumnNames;
    QList<int> mColumnTypes;
    QMap<QString, QString> mColumnAliases;
    bool mEditable { false };
};

QT_END_NAMESPACE
