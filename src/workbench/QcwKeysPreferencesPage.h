// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "QcwPreferencesPage.h"

QT_BEGIN_NAMESPACE

class QcwKeysPreferencesPagePrivate;

/**
 * @class QcwKeysPreferencesPage
 * @brief The General > Keys page: command bindings, schemes, contexts and conflicts.
 *
 * @details The page lists every catalogued command's effective bindings, grouped into rows by
 * context. It edits the active scheme through @c QcwShortcutRegistry: changing a Binding field
 * replaces one sequence, Unbind removes it (storing a tombstone when a default is suppressed),
 * Restore Command removes every override of the command, and the scheme selector switches or
 * copies a scheme. Changes apply immediately to every open window; there is no Apply step.
 *
 * The table is a @c QcwTableView with its standard context-menu actions hidden; the Keys page
 * only uses its model/proxy/selection half. Widget-local actions — the actions of a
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

protected:
    void changeEvent(QEvent* event) override;

private:
    QcwKeysPreferencesPagePrivate* impl;
};

QT_END_NAMESPACE
