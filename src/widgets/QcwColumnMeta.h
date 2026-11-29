// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "QcwGlobal.h"

#include <QString>

QT_BEGIN_NAMESPACE

/**
 * @struct QcwColumnMeta
 * @brief One column's identity in a table view's saved state.
 *
 * @details A table view records the visible columns and their visual order as a list of these
 * records. @c visibleColumn is the column's position in the visual order and @c visible says
 * whether it is shown. @c name is the canonical column caption (the model's @c Qt::EditRole
 * header), not the translated alias, so the state survives a language change.
 *
 * @par Serialization
 * @c toString() writes @c "<name> <visibleColumn> <visible>" with every space in the name replaced
 * by @c '\\1'. @c fromString() reverses that and silently keeps the previous record when the text
 * does not have that shape. The format is a saved-state contract: it must stay byte-compatible
 * with the existing gusu sessions.
 *
 * @see QcwTableView
 */
struct QCW_EXPORT QcwColumnMeta
{
    /// The canonical column caption; spaces are escaped by toString().
    QString name;

    /// The column's position in the visual order; -1 for an unset record.
    int visibleColumn { -1 };

    /// Whether the column is shown.
    bool visible { true };

    /// Serializes the record to the saved-state text.
    QString toString() const;

    /// Reads a record from @p text; returns a default record when the text is malformed.
    static QcwColumnMeta fromString(const QString& text);
};

QT_END_NAMESPACE
