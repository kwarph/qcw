// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "QcwPreferencesPage.h"

QT_BEGIN_NAMESPACE

class QcwKeysPreferencesPagePrivate;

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
 * The page is registered under the top-level @c keys group, next to @c appearance and
 * @c notifications. It stores its bindings in the same @c keys group through
 * @c QcwShortcutRegistry. The table is a @c QcwTableView with its filter actions enabled and
 * the unrelated standard actions hidden; the quick filter commands are also in its context
 * menu. Widget-local actions — the actions of a @c QcwTableView or @c QcwTreeView, for
 * example — are not commands and are not listed here.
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

    /**
     * @brief Writes every row of the active scheme to @p filename as CSV.
     * @return False when the file cannot be opened.
     * @details The export is a report, not a backup: it writes a UTF-8 BOM, a header, and one
     *          quoted row per visible binding row, independent of the quick filter.
     */
    bool exportToCsv(const QString& filename) const;

protected:
    void changeEvent(QEvent* event) override;

private:
    QcwKeysPreferencesPagePrivate* impl;
};

QT_END_NAMESPACE
