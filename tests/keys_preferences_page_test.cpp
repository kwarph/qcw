// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

// Checks the Keys preferences page: catalog rows, quick filter, selection detail and Unbind.

#include "QcwActionSetRegistry.h"
#include "QcwCommandRegistry.h"
#include "QcwKeysPreferencesPage.h"
#include "QcwKeyAssist.h"
#include "QcwSettings.h"
#include "QcwShortcutRegistry.h"
#include "QcwTableView.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QMenu>
#include <QTableWidget>
#include <QToolButton>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>

#include <cstdio>

namespace
{

int failures = 0;

void check(bool ok, const char* what, const QString& detail = {})
{
    std::fprintf(stderr, "%s %s%s%s\n", ok ? "ok  " : "FAIL", what, detail.isEmpty() ? "" : " - ",
                 detail.isEmpty() ? "" : qUtf8Printable(detail));
    if (!ok)
    {
        ++failures;
    }
}

void settle()
{
    for (int i = 0; i < 5; ++i)
    {
        QCoreApplication::processEvents();
    }
}

void registerCommand(const char* id, const char* label, const QKeySequence& shortcut)
{
    QcwCommandInfo info;
    info.id = QString::fromLatin1(id);
    info.category = QStringLiteral("Test");
    info.label = QString::fromLatin1(label);
    info.defaultShortcut = shortcut;
    commandRegistry->registerCommand(info);
}

QPushButton* buttonWithText(QWidget* parent, const QString& text)
{
    for (auto* button : parent->findChildren<QPushButton*>())
    {
        if (button->text() == text)
        {
            return button;
        }
    }
    return nullptr;
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app { argc, argv };

    QTemporaryDir directory;
    if (!directory.isValid())
    {
        std::fprintf(stderr, "FAIL no temporary directory\n");
        return 1;
    }

    const auto settingsPath = directory.filePath(QStringLiteral("QcwSettings.ini"));
    QcwSettings::initialize([settingsPath]
    {
        return QSettings { settingsPath, QSettings::IniFormat };
    });

    actionSetRegistry->registerActionSet({ QStringLiteral("debug"), QStringLiteral("Debug") });
    registerCommand("Test/KeysSave", "Keys Save", QKeySequence { QStringLiteral("Ctrl+S") });
    registerCommand("Test/KeysClose", "Keys Close", QKeySequence { QStringLiteral("Ctrl+W") });
    shortcutRegistry->reload();

    QcwKeysPreferencesPage page;
    page.loadSettings();
    settle();

    check(page.settingsGroup() == QStringLiteral("keys"), "the page is a top-level keys group");
    check(page.name() == QStringLiteral("Key Bindings"), "the page is named Key Bindings");

    auto* table = page.findChild<QcwTableView*>(QStringLiteral("keysTable"));
    check(table != nullptr, "the Keys page uses a QcwTableView");
    if (!table)
    {
        return 1;
    }

    page.resize(1100, 800);
    page.show();
    settle();
    auto* schemeMenu = page.findChild<QToolButton*>(QStringLiteral("keysSchemeMenuButton"));
    check(schemeMenu && !schemeMenu->text().isEmpty() && schemeMenu->text() != QStringLiteral("..."),
          "the scheme menu button carries a text label");
    auto* nameEdit = page.findChild<QPlainTextEdit*>(QStringLiteral("keysNameEdit"));
    auto* conflictsTable = page.findChild<QTableWidget*>(QStringLiteral("keysConflictsTable"));
    check(nameEdit && conflictsTable && conflictsTable->x() > nameEdit->x(),
          "the Conflicts table sits to the right of the detail fields");
    auto* bindingField = page.findChild<QKeySequenceEdit*>(QStringLiteral("keysBindingEdit"));
    auto* whenField = page.findChild<QComboBox*>(QStringLiteral("keysContextCombo"));
    check(bindingField && whenField &&
              whenField->mapTo(&page, QPoint(0, 0)).y() > bindingField->mapTo(&page, QPoint(0, 0)).y(),
          "When sits below Binding, matching the Eclipse detail layout");
    auto* copyCommand = page.findChild<QPushButton*>(QStringLiteral("keysCopyCommandButton"));
    check(copyCommand && table->mapTo(&page, QPoint(0, 0)).y() < copyCommand->mapTo(&page, QPoint(0, 0)).y(),
          "the command buttons sit below the table");

    check(table->model() && table->model()->rowCount() >= 2, "the table lists the catalogued commands");
    check(page.matchesFilter(QStringLiteral("Keys Save")), "matchesFilter finds a command by label");

    auto* filter = page.findChild<QLineEdit*>(QStringLiteral("keysFilterEdit"));
    check(filter != nullptr, "the quick filter exists");
    filter->setText(QStringLiteral("Keys Save"));
    settle();
    check(table->model()->rowCount() == 1, "the quick filter narrows the table");

    filter->clear();
    settle();

    auto* quickFilterAction = page.findChild<QAction*>(QStringLiteral("keysQuickFilterAction"));
    check(quickFilterAction && table->contextMenu() &&
              table->contextMenu()->actions().contains(quickFilterAction),
          "the quick filter is in the table context menu");
    auto* clearFiltersAction = page.findChild<QAction*>(QStringLiteral("keysClearFiltersAction"));
    check(clearFiltersAction && table->contextMenu() &&
              table->contextMenu()->actions().contains(clearFiltersAction),
          "Clear Filters is in the table context menu");
    auto* columnFilter = table->action(QcwTableActionIds::FilterByColumn);
    check(columnFilter && columnFilter->isVisible(), "the table's column filter action is enabled");

    auto* contextCombo = page.findChild<QComboBox*>(QStringLiteral("keysContextCombo"));
    check(contextCombo && contextCombo->findData(QStringLiteral("actionSet:debug")) >= 0,
          "the When combo lists a registered action set");
    check(shortcutRegistry->contextParent(QStringLiteral("actionSet:debug")) == QStringLiteral("window"),
          "the page registers the action-set context under window");

    auto* exportButton = page.findChild<QPushButton*>(QStringLiteral("keysExportButton"));
    check(exportButton && exportButton->isEnabled(), "the Export CSV button is available");

    filter->setText(QStringLiteral("Keys Save"));
    settle();
    check(table->model()->rowCount() == 1, "the quick filter narrows the table again");
    if (clearFiltersAction)
    {
        clearFiltersAction->trigger();
        settle();
    }
    check(filter->text().isEmpty() && table->model()->rowCount() >= 2,
          "Clear Filters empties the quick filter and restores every row");

    auto* keyboardAssist = page.findChild<QCheckBox*>(QStringLiteral("keyAssistKeyboard"));
    auto* mouseAssist = page.findChild<QCheckBox*>(QStringLiteral("keyAssistMouse"));
    check(keyboardAssist && mouseAssist, "the key-assist switches are on the page");
    if (keyboardAssist && mouseAssist)
    {
        check(!keyboardAssist->isChecked() && !mouseAssist->isChecked(), "key assist starts disabled");
        keyboardAssist->setChecked(true);
        settle();
        check(keyAssist->keyboardEnabled(), "the keyboard checkbox writes the key-assist setting");
        keyboardAssist->setChecked(false);
        settle();
    }

    auto* schemeCombo = page.findChild<QComboBox*>(QStringLiteral("keysSchemeCombo"));
    check(schemeCombo && schemeCombo->count() == 1 &&
              schemeCombo->currentData().toString() == QStringLiteral("default"),
          "the scheme selector starts with Default");

    // Select the Keys Save row and unbind it through the detail panel.
    int saveRow = -1;
    for (int row = 0; row < table->model()->rowCount(); ++row)
    {
        if (table->model()->index(row, 0).data().toString() == QStringLiteral("Keys Save"))
        {
            saveRow = row;
            break;
        }
    }
    check(saveRow >= 0, "the Save command row is found");
    table->setCurrentIndex(table->model()->index(saveRow, 0));
    settle();

    auto* bindingEdit = page.findChild<QKeySequenceEdit*>();
    check(bindingEdit && bindingEdit->isEnabled(), "selecting a row enables the binding editor");

    auto* unbind = buttonWithText(&page, QStringLiteral("Unbind Command"));
    check(unbind && unbind->isEnabled(), "the Unbind Command button is available");
    if (unbind)
    {
        unbind->click();
        settle();
    }

    check(shortcutRegistry->bindings(QStringLiteral("Test/KeysSave"), QStringLiteral("window")).isEmpty(),
          "Unbind removes the selected default binding");
    check(shortcutRegistry->hasOverride(QStringLiteral("Test/KeysSave"), QStringLiteral("window")),
          "Unbind stores an explicit tombstone over the default");

    const auto csvPath = directory.filePath(QStringLiteral("keys.csv"));
    check(page.exportToCsv(csvPath), "the page exports a CSV report");
    QFile csvFile { csvPath };
    if (csvFile.open(QIODevice::ReadOnly))
    {
        const auto data = csvFile.readAll();
        check(data.startsWith(QByteArray::fromHex("EFBBBF")), "the CSV starts with a UTF-8 BOM");
        check(data.contains("\"Command\",\"Command ID\""), "the CSV has the report header");
        check(data.contains("\"Test/KeysSave\""), "the CSV names the command id");
        check(data.contains("\"U\""), "the CSV marks the user override");
    }

    check(shortcutRegistry->resetCommand(QStringLiteral("Test/KeysSave")), "the test cleans the override it created");
    const int rowsBeforeLateCommand = table->model()->rowCount();
    registerCommand("Test/KeysLate", "Keys Late", QKeySequence { QStringLiteral("Ctrl+Alt+Shift+L") });
    check(table->model()->rowCount() == rowsBeforeLateCommand,
          "a command registration waits for the queued rebuild");
    settle();
    check(table->model()->rowCount() == rowsBeforeLateCommand + 1,
          "the queued rebuild picks up a command registered after the page was built");

    commandRegistry->unregisterCommand(QStringLiteral("Test/KeysLate"));
    commandRegistry->unregisterCommand(QStringLiteral("Test/KeysSave"));
    commandRegistry->unregisterCommand(QStringLiteral("Test/KeysClose"));
    actionSetRegistry->unregisterActionSet(QStringLiteral("debug"));

    std::fprintf(stderr, "%s (%d failure(s))\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
