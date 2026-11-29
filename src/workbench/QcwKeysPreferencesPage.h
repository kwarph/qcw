// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "QcwPreferencesPage.h"

#include <QSet>

QT_BEGIN_NAMESPACE

class QcwKeysPreferencesPagePrivate;

/**
 * @struct QcwKeysFilter
 * @brief The advanced filter applied on top of the Keys page's quick filter.
 *
 * @details Empty text and empty sets mean "no restriction". A selected context also matches its
 * registered descendants, so checking a parent context includes the view types below it. The
 * quick filter and this filter combine with AND. The page keeps the state for its lifetime; it
 * is not persisted in QcwSettings.
 */
struct QCW_EXPORT QcwKeysFilter
{
    /// Case-insensitive substring of the command label or id.
    QString commandText;

    /// Case-insensitive substring of a binding's native text.
    QString bindingText;

    /// Context ids; a selected context includes its descendants.
    QSet<QString> contextIds;

    /// Category names; empty means every category.
    QSet<QString> categories;

    /// Include rows without a sequence (the unbound placeholders).
    bool includeUnbound { true };

    /// Show only rows that participate in a conflict.
    bool onlyConflicts { false };

    /// Show only rows that the active scheme overrides.
    bool onlyUserModified { false };

    /// True when no restriction is set.
    bool isEmpty() const;
};

/**
 * @class QcwKeysPreferencesPage
 * @brief The top-level Keys page: command bindings, schemes, contexts and conflicts.
 *
 * @details The page lists every catalogued command's effective bindings, grouped into rows by
 * context. It edits the active scheme through @c QcwShortcutRegistry: changing a Binding field
 * replaces one sequence, Unbind removes it (storing a tombstone when a default is suppressed),
 * Restore Command removes every override of the command, and the scheme selector switches or
 * copies a scheme. Changes apply immediately to every open window; there is no Apply step.
 *
 * The page is registered under the top-level @c keys group; the bindings themselves stay in
 * the @c general/keys store owned by @c QcwShortcutRegistry, so moving the page out of the
 * General branch does not move existing settings. The table is a @c QcwTableView with its
 * filter actions enabled and the unrelated standard actions hidden; the quick and advanced
 * filter commands are also in its context menu. Widget-local actions — the actions of a
 * @c QcwTableView or @c QcwTreeView, for example — are not commands and are not listed here.
 * An application that wants one of them in this page maps it to a command itself.
 *
 * The page is process-wide: it reads and writes @c QcwSettings::get() directly and ignores the
 * provider installed by a project-scoped @c QcwPreferencesWidget, exactly like
 * @c QcwAppearancePreferencesPage.
 *
 * @see QcwShortcutRegistry, QcwCommandRegistry, QcwTableView
 */
class QCW_EXPORT QcwKeysPreferencesPage : public QcwPreferencesPage
{
    Q_OBJECT

public:
    explicit QcwKeysPreferencesPage(QWidget* parent = nullptr);
    ~QcwKeysPreferencesPage() override;

    QString settingsGroup() const override;
    QString name() const override;
    bool matchesFilter(const QString& filterText) const override;
    void restoreDefaults() override;
    void loadSettings() override;

    /// The advanced filter currently applied to the table.
    QcwKeysFilter filter() const;

    /// Applies @p filter to the table; an empty filter shows every row.
    void setFilter(const QcwKeysFilter& filter);

    /**
     * @brief Writes every row of the active scheme to @p filename as CSV.
     * @return False when the file cannot be opened.
     * @details The export is a report, not a backup: it writes a UTF-8 BOM, a header, and one
     *          quoted row per visible binding row, independent of the quick/advanced filter.
     */
    bool exportToCsv(const QString& filename) const;

protected:
    void changeEvent(QEvent* event) override;

private:
    QcwKeysPreferencesPagePrivate* impl;
};

QT_END_NAMESPACE
