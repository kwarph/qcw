// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "QcwGlobal.h"

#include <QDialog>

QT_BEGIN_NAMESPACE

class QAbstractItemView;
class QHeaderView;

/**
 * @class QcwViewConfigureDialog
 * @brief The dialog that shows, hides and reorders the columns of a table view.
 *
 * @details The dialog lists the columns in their current visual order, lets the user check the
 * visible ones and move a column up or down, and applies the result to the supplied header:
 * visible columns become visible sections, hidden ones become hidden sections, and the list
 * order becomes the visual order. The Apply button applies the current list; Close discards
 * nothing that was already applied, exactly like a conventional settings dialog.
 *
 * The dialog is created by @c QcwTableView's @c QcwTableView/configView action. An application
 * that wants the same configuration UI for its own view can construct it directly.
 *
 * @see QcwTableView, QcwTableView::action()
 */
class QCW_EXPORT QcwViewConfigureDialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief Builds the dialog for one view.
     * @param viewName The name shown in the dialog's heading.
     * @param view The view whose model supplies the column captions; borrowed.
     * @param header The header whose sections are shown, hidden and reordered; borrowed.
     * @param parent The parent widget, or nullptr.
     *
     * @details A null @p view, a view without a model or a null @p header produces the dialog
     * without any column rows, so callers only need to guard the view they pass.
     */
    QcwViewConfigureDialog(const QString& viewName,
                           QAbstractItemView* view,
                           QHeaderView* header,
                           QWidget* parent = nullptr);
};

QT_END_NAMESPACE
