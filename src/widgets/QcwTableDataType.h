// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "QcwGlobal.h"

#include <QObject>

QT_BEGIN_NAMESPACE

/**
 * @namespace QcwTableDataType
 * @brief The cell data types @c QcwTableModel and @c QcwTableProxyModel understand.
 *
 * @details A column's type decides how @c QcwTableProxyModel compares two cells when sorting and
 * how it turns a filter text into a value. The enum is registered with the meta-object system
 * through @c Q_NAMESPACE_EXPORT and @c Q_ENUM_NS, so @c QcwEnumUtils can convert between a value
 * and its key without an object instance.
 *
 * The keys are the enumerator names exactly as declared. A model that does not name a type for a
 * column gets @c String.
 *
 * @see QcwTableModel, QcwTableProxyModel, QcwEnumUtils
 */
namespace QcwTableDataType
{
Q_NAMESPACE_EXPORT(QCW_EXPORT)

/**
 * @enum Type
 * @brief The supported column types.
 */
enum Type
{
    Bool,          ///< A boolean; stored as bool and compared as a boolean.
    Char,          ///< A character; compared as an integer.
    Int,           ///< A 32-bit integer.
    Long,          ///< A 64-bit integer.
    Double,        ///< A floating-point number.
    Timestamp,     ///< A 64-bit timestamp in microseconds; compared as an integer.
    String,        ///< A string; the default for an unknown column.
    DateString,    ///< A date rendered as text; compared as a string.
    TimeString,    ///< A time rendered as text; compared as a string.
    DateTimeString ///< A date and time rendered as text; compared as a string.
};

Q_ENUM_NS(Type)

} // namespace QcwTableDataType

QT_END_NAMESPACE
