// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "QcwGlobal.h"

QT_BEGIN_NAMESPACE

namespace qcw
{

/**
 * @enum ActionState
 * @brief A persistent override of how a standard view action is presented.
 *
 * @details A table or tree view decides the visibility and enabled state of its standard
 * actions from the current selection and model. @c QcwTableView::setActionState() and
 * @c QcwTreeView::setActionState() record a state that outlives that per-selection decision:
 * @c Disabled keeps the entry visible but not clickable, @c Hidden removes it, and @c Enabled
 * hands it back to the view's own rules. A bare @c QAction::setVisible() would be undone by the
 * next selection change.
 *
 * @see QcwTableView::setActionState(), QcwTreeView::setActionState()
 */
enum class ActionState
{
    /// The view decides visibility and enabled state from the current context.
    Enabled,
    /// The action stays visible when it applies, but is not clickable.
    Disabled,
    /// The action is never shown.
    Hidden
};

} // namespace qcw

QT_END_NAMESPACE
