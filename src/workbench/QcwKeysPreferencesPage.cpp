// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "QcwKeysPreferencesPage.h"

#include "QcwCommandRegistry.h"
#include "QcwShortcutRegistry.h"
#include "QcwTableDataType.h"
#include "QcwTableModel.h"
#include "QcwTableProxyModel.h"
#include "QcwTableView.h"

#include <QAction>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <optional>
#include <utility>

QT_BEGIN_NAMESPACE

namespace
{

QString tr(const char* text)
{
    return QCoreApplication::translate("QcwKeysPreferencesPage", text);
}

enum KeysRole
{
    RowRole = Qt::UserRole + 1,
    SearchRole
};

struct KeysRow
{
    QString commandId;
    QString contextId;
    QKeySequence sequence;
    bool userDefined { false };
    bool conflict { false };
    QString label;
    QString description;
    QString category;
    QIcon icon;
    QString searchText;
};

/// The small modal prompt used by Copy Command to capture one more sequence.
class QcwShortcutCaptureDialog : public QDialog
{
public:
    explicit QcwShortcutCaptureDialog(const QString& title, QWidget* parent) :
        QDialog { parent }
    {
        auto* layout = new QVBoxLayout { this };

        auto* label = new QLabel { QcwKeysPreferencesPage::tr("Press the new shortcut:"), this };
        layout->addWidget(label);

        mEdit = new QKeySequenceEdit { this };
        layout->addWidget(mEdit);

        auto* buttons = new QDialogButtonBox { QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this };
        layout->addWidget(buttons);

        QObject::connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        QObject::connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

        setWindowTitle(title);
        resize(320, 120);
    }

    QKeySequence sequence() const
    {
        return mEdit->keySequence();
    }

private:
    QKeySequenceEdit* mEdit { nullptr };
};

class QcwKeysTableModel : public QcwTableModel
{
public:
    explicit QcwKeysTableModel(QObject* parent = nullptr) :
        QcwTableModel { parent }
    {
        retranslate();
        setEditable(false);
    }

    void retranslate()
    {
        resetColumns({ tr("Command"), tr("Binding"), tr("When"), tr("Category"), tr("User") },
                     { QcwTableDataType::String, QcwTableDataType::String, QcwTableDataType::String,
                       QcwTableDataType::String, QcwTableDataType::String });
    }

    void setRows(QList<KeysRow> rows)
    {
        beginResetModel();
        mRows = std::move(rows);
        endResetModel();
    }

    std::optional<KeysRow> rowAt(int row) const
    {
        if (row < 0 || row >= mRows.size())
        {
            return std::nullopt;
        }

        return mRows.at(row);
    }

    const QList<KeysRow>& rows() const
    {
        return mRows;
    }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : mRows.size();
    }

    QVariant data(const QModelIndex& index, int role) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= mRows.size())
        {
            return {};
        }

        const auto& row = mRows.at(index.row());
        switch (role)
        {
        case Qt::DisplayRole:
            switch (index.column())
            {
            case 0:
                return row.label.isEmpty() ? row.commandId : row.label;
            case 1:
                return row.sequence.isEmpty() ? QStringLiteral("—") : row.sequence.toString(QKeySequence::NativeText);
            case 2:
                return shortcutRegistry->contextLabel(row.contextId);
            case 3:
                return row.category.isEmpty() ? tr("Application") : row.category;
            case 4:
            {
                QStringList flags;
                if (row.userDefined)
                {
                    flags.append(QStringLiteral("U"));
                }
                if (row.conflict)
                {
                    flags.append(QStringLiteral("C"));
                }
                return flags.join(QLatin1Char(' '));
            }
            default:
                break;
            }
            break;
        case Qt::DecorationRole:
            if (index.column() == 0)
            {
                return row.icon;
            }
            break;
        case Qt::ToolTipRole:
            if (index.column() == 0)
            {
                return QStringLiteral("%1\n%2").arg(row.commandId, row.description);
            }
            break;
        case Qt::TextAlignmentRole:
            if (index.column() == 4)
            {
                return QVariant::fromValue(Qt::AlignCenter);
            }
            break;
        case RowRole:
            return index.row();
        case SearchRole:
            return row.searchText;
        default:
            break;
        }

        return {};
    }

    static QString tr(const char* text)
    {
        return QCoreApplication::translate("QcwKeysPreferencesPage", text);
    }

protected:
    void clearExtraData() override
    {
        mRows.clear();
    }

private:
    QList<KeysRow> mRows;
};

class QcwKeysProxyModel : public QcwTableProxyModel
{
public:
    explicit QcwKeysProxyModel(QcwKeysTableModel* source, QObject* parent = nullptr) :
        QcwTableProxyModel { source, parent }
    {
    }

    void setQuery(const QString& query)
    {
        if (mQuery == query)
        {
            return;
        }

        beginFilterChange();
        mQuery = query;
        endFilterChange(Direction::Rows);
    }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override
    {
        if (!QcwTableProxyModel::filterAcceptsRow(sourceRow, sourceParent))
        {
            return false;
        }

        if (mQuery.isEmpty())
        {
            return true;
        }

        const auto index = sourceModel()->index(sourceRow, 0, sourceParent);
        return index.data(SearchRole).toString().contains(mQuery, Qt::CaseInsensitive);
    }

private:
    QString mQuery;
};

} // namespace

class QcwKeysPreferencesPagePrivate
{
public:
    explicit QcwKeysPreferencesPagePrivate(QcwKeysPreferencesPage* interface) :
        owner { interface }
    {
    }

    void setupUi();
    void retranslateUi();
    void populateSchemes();
    void populateContexts();
    void rebuild();
    void loadDetail();
    void clearDetail();
    void selectKey(const QString& commandId, const QString& contextId, const QKeySequence& sequence);
    std::optional<KeysRow> currentRow() const;
    int currentSourceRow() const;
    bool isEditableRow(const KeysRow& row) const;

    void applyBindingEdit();
    void moveSelectedContext();
    void addBinding();
    void unbindSelected();
    void restoreSelectedCommand();
    void copyScheme();
    void renameScheme();
    void deleteScheme();
    void setOwnChange(bool own);

    QcwKeysPreferencesPage* owner;
    QLabel* schemeCaption { nullptr };
    QComboBox* schemeCombo { nullptr };
    QToolButton* schemeMenuButton { nullptr };
    QLineEdit* filterEdit { nullptr };
    QcwTableView* tableView { nullptr };
    QcwKeysTableModel* model { nullptr };
    QcwKeysProxyModel* proxy { nullptr };
    QLabel* nameCaption { nullptr };
    QLabel* nameLabel { nullptr };
    QLabel* descriptionCaption { nullptr };
    QLabel* descriptionLabel { nullptr };
    QLabel* bindingCaption { nullptr };
    QKeySequenceEdit* bindingEdit { nullptr };
    QLabel* whenCaption { nullptr };
    QComboBox* contextCombo { nullptr };
    QLabel* conflictsCaption { nullptr };
    QTableWidget* conflictsTable { nullptr };
    QPushButton* addButton { nullptr };
    QPushButton* unbindButton { nullptr };
    QPushButton* restoreButton { nullptr };
    QAction* copySchemeAction { nullptr };
    QAction* renameSchemeAction { nullptr };
    QAction* deleteSchemeAction { nullptr };
    bool updating { false };
    bool rebuilding { false };
    bool ownChange { false };
};

void QcwKeysPreferencesPagePrivate::setupUi()
{
    auto* layout = new QVBoxLayout { owner };
    layout->setContentsMargins(9, 9, 9, 9);
    layout->setSpacing(6);

    auto* schemeLayout = new QHBoxLayout;
    schemeCaption = new QLabel { owner };
    schemeLayout->addWidget(schemeCaption);

    schemeCombo = new QComboBox { owner };
    schemeCombo->setObjectName(QStringLiteral("keysSchemeCombo"));
    schemeLayout->addWidget(schemeCombo, 1);

    schemeMenuButton = new QToolButton { owner };
    schemeMenuButton->setText(QStringLiteral("..."));
    schemeMenuButton->setPopupMode(QToolButton::InstantPopup);
    auto* schemeMenu = new QMenu { schemeMenuButton };
    copySchemeAction = schemeMenu->addAction(QcwKeysPreferencesPage::tr("Copy Scheme..."));
    renameSchemeAction = schemeMenu->addAction(QcwKeysPreferencesPage::tr("Rename Scheme..."));
    deleteSchemeAction = schemeMenu->addAction(QcwKeysPreferencesPage::tr("Delete Scheme..."));
    schemeMenuButton->setMenu(schemeMenu);
    schemeLayout->addWidget(schemeMenuButton);

    layout->addLayout(schemeLayout);

    filterEdit = new QLineEdit { owner };
    filterEdit->setObjectName(QStringLiteral("keysFilterEdit"));
    filterEdit->setClearButtonEnabled(true);
    filterEdit->setPlaceholderText(QcwKeysPreferencesPage::tr("Filter commands..."));
    layout->addWidget(filterEdit);

    model = new QcwKeysTableModel { owner };
    proxy = new QcwKeysProxyModel { model, owner };
    tableView = new QcwTableView { owner };
    tableView->setObjectName(QStringLiteral("keysTable"));
    tableView->setModels(model, proxy, /*sortable=*/false);

    // The Keys page uses the table's model/selection half only; its local table actions would
    // add an unrelated context menu and local shortcuts.
    for (const auto& actionId :
         { QcwTableActionIds::Copy, QcwTableActionIds::ConfigView, QcwTableActionIds::AdjustColumnsWidth,
           QcwTableActionIds::GotoLine, QcwTableActionIds::FilterByColumn, QcwTableActionIds::ClearFilterOnColumn,
           QcwTableActionIds::ClearAllFilters, QcwTableActionIds::ExportToCSV,
           QcwTableActionIds::AdjustColumnWidthByHeader, QcwTableActionIds::FillTableWidth,
           QcwTableActionIds::ShowLineNumber })
    {
        tableView->setActionState(actionId, qcw::ActionState::Hidden);
    }

    tableView->horizontalHeader()->setStretchLastSection(false);
    tableView->setColumnWidth(0, 240);
    tableView->setColumnWidth(1, 120);
    tableView->setColumnWidth(2, 120);
    tableView->setColumnWidth(3, 100);
    tableView->setColumnWidth(4, 60);
    layout->addWidget(tableView, 1);

    auto* detailGroup = new QGroupBox { owner };
    auto* detailLayout = new QGridLayout { detailGroup };
    detailLayout->setColumnStretch(1, 1);

    nameCaption = new QLabel { detailGroup };
    detailLayout->addWidget(nameCaption, 0, 0);
    nameLabel = new QLabel { detailGroup };
    nameLabel->setWordWrap(true);
    detailLayout->addWidget(nameLabel, 0, 1, 1, 3);

    descriptionCaption = new QLabel { detailGroup };
    detailLayout->addWidget(descriptionCaption, 1, 0);
    descriptionLabel = new QLabel { detailGroup };
    descriptionLabel->setWordWrap(true);
    detailLayout->addWidget(descriptionLabel, 1, 1, 1, 3);

    bindingCaption = new QLabel { detailGroup };
    detailLayout->addWidget(bindingCaption, 2, 0);
    bindingEdit = new QKeySequenceEdit { detailGroup };
    detailLayout->addWidget(bindingEdit, 2, 1);

    whenCaption = new QLabel { detailGroup };
    detailLayout->addWidget(whenCaption, 2, 2);
    contextCombo = new QComboBox { detailGroup };
    detailLayout->addWidget(contextCombo, 2, 3);

    conflictsCaption = new QLabel { detailGroup };
    detailLayout->addWidget(conflictsCaption, 3, 0);
    conflictsTable = new QTableWidget { 0, 2, detailGroup };
    conflictsTable->setHorizontalHeaderLabels(
        { QcwKeysPreferencesPage::tr("Command"), QcwKeysPreferencesPage::tr("When") });
    conflictsTable->horizontalHeader()->setStretchLastSection(true);
    conflictsTable->verticalHeader()->setVisible(false);
    conflictsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    conflictsTable->setSelectionMode(QAbstractItemView::NoSelection);
    detailLayout->addWidget(conflictsTable, 4, 0, 1, 4);

    auto* buttonLayout = new QHBoxLayout;
    addButton = new QPushButton { QcwKeysPreferencesPage::tr("Copy Command"), detailGroup };
    unbindButton = new QPushButton { QcwKeysPreferencesPage::tr("Unbind Command"), detailGroup };
    restoreButton = new QPushButton { QcwKeysPreferencesPage::tr("Restore Command"), detailGroup };
    buttonLayout->addWidget(addButton);
    buttonLayout->addWidget(unbindButton);
    buttonLayout->addWidget(restoreButton);
    buttonLayout->addStretch(1);
    detailLayout->addLayout(buttonLayout, 5, 0, 1, 4);

    layout->addWidget(detailGroup);

    QObject::connect(schemeCombo, &QComboBox::currentIndexChanged, owner, [this]
    {
        if (updating || schemeCombo->currentIndex() < 0)
        {
            return;
        }

        const auto schemeId = schemeCombo->currentData().toString();
        if (shortcutRegistry->activeScheme() == schemeId)
        {
            return;
        }

        setOwnChange(true);
        shortcutRegistry->setActiveScheme(schemeId);
        setOwnChange(false);
        populateSchemes();
        rebuild();
    });

    QObject::connect(filterEdit, &QLineEdit::textChanged, owner, [this](const QString& text)
    {
        proxy->setQuery(text);
        if (!proxy->rowCount())
        {
            clearDetail();
            return;
        }

        tableView->setCurrentIndex(proxy->index(0, 0));
    });

    QObject::connect(tableView->selectionModel(), &QItemSelectionModel::currentRowChanged, owner, [this]
    {
        loadDetail();
    });

    QObject::connect(bindingEdit, &QKeySequenceEdit::editingFinished, owner, [this]
    {
        applyBindingEdit();
    });

    QObject::connect(contextCombo, &QComboBox::currentIndexChanged, owner, [this]
    {
        if (updating)
        {
            return;
        }
        moveSelectedContext();
    });

    QObject::connect(addButton, &QPushButton::clicked, owner, [this]
    {
        addBinding();
    });
    QObject::connect(unbindButton, &QPushButton::clicked, owner, [this]
    {
        unbindSelected();
    });
    QObject::connect(restoreButton, &QPushButton::clicked, owner, [this]
    {
        restoreSelectedCommand();
    });

    QObject::connect(copySchemeAction, &QAction::triggered, owner, [this]
    {
        copyScheme();
    });
    QObject::connect(renameSchemeAction, &QAction::triggered, owner, [this]
    {
        renameScheme();
    });
    QObject::connect(deleteSchemeAction, &QAction::triggered, owner, [this]
    {
        deleteScheme();
    });

    QObject::connect(shortcutRegistry, &QcwShortcutRegistry::shortcutsChanged, owner, [this]
    {
        if (!ownChange)
        {
            rebuild();
        }
    });
    QObject::connect(shortcutRegistry, &QcwShortcutRegistry::schemesChanged, owner, [this]
    {
        if (!ownChange)
        {
            populateSchemes();
            rebuild();
        }
    });
    QObject::connect(shortcutRegistry, &QcwShortcutRegistry::contextsChanged, owner, [this]
    {
        if (!ownChange)
        {
            populateContexts();
            rebuild();
        }
    });
    QObject::connect(commandRegistry, &QcwCommandRegistry::commandsChanged, owner, [this]
    {
        rebuild();
    });

    retranslateUi();
    populateSchemes();
    populateContexts();
    rebuild();
}

void QcwKeysPreferencesPagePrivate::retranslateUi()
{
    if (!schemeMenuButton)
    {
        return;
    }

    // The labels created in setupUi() are not stored; a language change re-creates the visible
    // text through a full rebuild of the model and the buttons.
    schemeCaption->setText(QcwKeysPreferencesPage::tr("Scheme:"));
    nameCaption->setText(QcwKeysPreferencesPage::tr("Name:"));
    descriptionCaption->setText(QcwKeysPreferencesPage::tr("Description:"));
    bindingCaption->setText(QcwKeysPreferencesPage::tr("Binding:"));
    whenCaption->setText(QcwKeysPreferencesPage::tr("When:"));
    conflictsCaption->setText(QcwKeysPreferencesPage::tr("Conflicts:"));
    schemeMenuButton->setToolTip(QcwKeysPreferencesPage::tr("Manage key schemes"));
    filterEdit->setPlaceholderText(QcwKeysPreferencesPage::tr("Filter commands..."));
    addButton->setText(QcwKeysPreferencesPage::tr("Copy Command"));
    unbindButton->setText(QcwKeysPreferencesPage::tr("Unbind Command"));
    restoreButton->setText(QcwKeysPreferencesPage::tr("Restore Command"));
    copySchemeAction->setText(QcwKeysPreferencesPage::tr("Copy Scheme..."));
    renameSchemeAction->setText(QcwKeysPreferencesPage::tr("Rename Scheme..."));
    deleteSchemeAction->setText(QcwKeysPreferencesPage::tr("Delete Scheme..."));
    conflictsTable->setHorizontalHeaderLabels(
        { QcwKeysPreferencesPage::tr("Command"), QcwKeysPreferencesPage::tr("When") });
    model->retranslate();
}

void QcwKeysPreferencesPagePrivate::populateSchemes()
{
    const QSignalBlocker blocker { schemeCombo };
    schemeCombo->clear();

    const auto active = shortcutRegistry->activeScheme();
    for (const auto& scheme : shortcutRegistry->schemes())
    {
        schemeCombo->addItem(scheme.name, scheme.id);
        if (scheme.id == active)
        {
            schemeCombo->setCurrentIndex(schemeCombo->count() - 1);
        }
    }

    const bool isDefault = active == QLatin1String("default");
    renameSchemeAction->setEnabled(!isDefault);
    deleteSchemeAction->setEnabled(!isDefault);
}

void QcwKeysPreferencesPagePrivate::populateContexts()
{
    const QSignalBlocker blocker { contextCombo };
    const auto previous = contextCombo->currentData().toString();
    contextCombo->clear();
    for (const auto& context : shortcutRegistry->contexts())
    {
        contextCombo->addItem(shortcutRegistry->contextLabel(context.id), context.id);
    }

    const int previousIndex = contextCombo->findData(previous);
    if (previousIndex >= 0)
    {
        contextCombo->setCurrentIndex(previousIndex);
    }
}

void QcwKeysPreferencesPagePrivate::rebuild()
{
    if (rebuilding)
    {
        return;
    }

    rebuilding = true;
    const auto selected = currentRow();

    QList<KeysRow> rows;
    for (const auto& info : commandRegistry->commands())
    {
        for (const auto& binding : shortcutRegistry->bindings(info.id))
        {
            KeysRow row;
            row.commandId = info.id;
            row.contextId = binding.contextId;
            row.sequence = binding.sequence;
            row.userDefined = binding.userDefined;
            row.label = info.label;
            row.description = info.description;
            row.category = info.category;
            row.icon = info.icon;
            row.conflict = !binding.sequence.isEmpty() && !shortcutRegistry->conflictsFor(binding).isEmpty();
            row.searchText = QStringList { row.label,
                                           row.commandId,
                                           row.sequence.toString(QKeySequence::NativeText),
                                           shortcutRegistry->contextLabel(row.contextId),
                                           row.category,
                                           row.userDefined ? QStringLiteral("U") : QString(),
                                           row.conflict ? QStringLiteral("C") : QString() }
                                 .join(QLatin1Char(' '))
                                 .simplified();
            rows.append(row);
        }
    }

    model->setRows(rows);
    proxy->setQuery(filterEdit->text());

    if (selected)
    {
        selectKey(selected->commandId, selected->contextId, selected->sequence);
    }
    else if (proxy->rowCount() > 0)
    {
        tableView->setCurrentIndex(proxy->index(0, 0));
    }
    else
    {
        clearDetail();
    }

    rebuilding = false;
    loadDetail();
}

void QcwKeysPreferencesPagePrivate::selectKey(const QString& commandId,
                                              const QString& contextId,
                                              const QKeySequence& sequence)
{
    const auto sourceRow = model->rowCount();
    for (int row = 0; row < sourceRow; ++row)
    {
        const auto candidate = model->rowAt(row);
        if (!candidate || candidate->commandId != commandId || candidate->contextId != contextId ||
            candidate->sequence != sequence)
        {
            continue;
        }

        const auto proxyIndex = proxy->mapFromSource(model->index(row, 0));
        if (proxyIndex.isValid())
        {
            tableView->setCurrentIndex(proxyIndex);
            tableView->scrollTo(proxyIndex);
        }
        return;
    }
}

std::optional<KeysRow> QcwKeysPreferencesPagePrivate::currentRow() const
{
    const auto index = tableView->currentIndex();
    if (!index.isValid())
    {
        return std::nullopt;
    }

    const auto sourceIndex = proxy->mapToSource(index);
    return model->rowAt(sourceIndex.row());
}

int QcwKeysPreferencesPagePrivate::currentSourceRow() const
{
    const auto index = tableView->currentIndex();
    return index.isValid() ? proxy->mapToSource(index).row() : -1;
}

bool QcwKeysPreferencesPagePrivate::isEditableRow(const KeysRow& row) const
{
    return !row.commandId.isEmpty() && !row.contextId.isEmpty();
}

void QcwKeysPreferencesPagePrivate::loadDetail()
{
    const auto row = currentRow();
    if (!row)
    {
        clearDetail();
        return;
    }

    updating = true;

    nameLabel->setText(
        QStringLiteral("%1  (%2)").arg(row->label.isEmpty() ? row->commandId : row->label, row->commandId));
    descriptionLabel->setText(row->description);
    bindingEdit->setKeySequence(row->sequence);
    bindingEdit->setEnabled(true);

    populateContexts();
    const int contextIndex = contextCombo->findData(row->contextId);
    if (contextIndex >= 0)
    {
        contextCombo->setCurrentIndex(contextIndex);
    }
    contextCombo->setEnabled(!row->sequence.isEmpty());

    const auto conflicts = shortcutRegistry->conflictsFor(
        QcwKeyBinding { row->commandId, row->contextId, row->sequence, row->userDefined });
    conflictsTable->setRowCount(conflicts.size());
    for (int i = 0; i < conflicts.size(); ++i)
    {
        const auto& conflict = conflicts.at(i);
        const auto info = commandRegistry->command(conflict.commandId);
        conflictsTable->setItem(i, 0, new QTableWidgetItem { info ? info->label : conflict.commandId });
        conflictsTable->setItem(i, 1, new QTableWidgetItem { shortcutRegistry->contextLabel(conflict.contextId) });
    }

    addButton->setEnabled(true);
    unbindButton->setEnabled(!row->sequence.isEmpty());
    restoreButton->setEnabled(true);

    updating = false;
}

void QcwKeysPreferencesPagePrivate::clearDetail()
{
    updating = true;
    nameLabel->clear();
    descriptionLabel->clear();
    bindingEdit->clear();
    bindingEdit->setEnabled(false);
    contextCombo->setEnabled(false);
    conflictsTable->setRowCount(0);
    addButton->setEnabled(false);
    unbindButton->setEnabled(false);
    restoreButton->setEnabled(false);
    updating = false;
}

void QcwKeysPreferencesPagePrivate::applyBindingEdit()
{
    if (updating || rebuilding)
    {
        return;
    }

    const auto row = currentRow();
    if (!row || !isEditableRow(*row))
    {
        return;
    }

    const auto newSequence = bindingEdit->keySequence();
    if (newSequence == row->sequence)
    {
        return;
    }

    auto sequences = shortcutRegistry->bindings(row->commandId, row->contextId);
    if (!row->sequence.isEmpty())
    {
        sequences.removeAll(row->sequence);
    }

    if (!newSequence.isEmpty() && !sequences.contains(newSequence))
    {
        sequences.append(newSequence);
    }

    setOwnChange(true);
    const bool accepted = shortcutRegistry->setBindings(row->commandId, row->contextId, sequences);
    setOwnChange(false);
    if (!accepted)
    {
        QMessageBox::warning(owner, QcwKeysPreferencesPage::tr("Shortcut Conflict"),
                             QcwKeysPreferencesPage::tr("That shortcut is already used in this When context."));
        loadDetail();
        return;
    }

    rebuild();
    selectKey(row->commandId, row->contextId, newSequence);
}

void QcwKeysPreferencesPagePrivate::moveSelectedContext()
{
    if (updating || rebuilding)
    {
        return;
    }

    const auto row = currentRow();
    if (!row || row->sequence.isEmpty())
    {
        return;
    }

    const auto newContext = contextCombo->currentData().toString();
    if (newContext.isEmpty() || newContext == row->contextId)
    {
        return;
    }

    auto newSequences = shortcutRegistry->bindings(row->commandId, newContext);
    if (!newSequences.contains(row->sequence))
    {
        newSequences.append(row->sequence);
    }

    setOwnChange(true);
    const bool accepted = shortcutRegistry->setBindings(row->commandId, newContext, newSequences);
    if (accepted)
    {
        auto oldSequences = shortcutRegistry->bindings(row->commandId, row->contextId);
        oldSequences.removeAll(row->sequence);
        if (!row->userDefined && row->contextId == QLatin1String("window"))
        {
            shortcutRegistry->setBindings(row->commandId, row->contextId, {});
        }
        else
        {
            shortcutRegistry->setBindings(row->commandId, row->contextId, oldSequences);
        }
    }
    setOwnChange(false);

    if (!accepted)
    {
        QMessageBox::warning(owner, QcwKeysPreferencesPage::tr("Shortcut Conflict"),
                             QcwKeysPreferencesPage::tr("That shortcut is already used in the target When context."));
    }

    rebuild();
    selectKey(row->commandId, newContext, row->sequence);
}

void QcwKeysPreferencesPagePrivate::addBinding()
{
    const auto row = currentRow();
    if (!row)
    {
        return;
    }

    QcwShortcutCaptureDialog dialog { QcwKeysPreferencesPage::tr("Copy Command"), owner };
    if (dialog.exec() != QDialog::Accepted || dialog.sequence().isEmpty())
    {
        return;
    }

    auto sequences = shortcutRegistry->bindings(row->commandId, row->contextId);
    if (!sequences.contains(dialog.sequence()))
    {
        sequences.append(dialog.sequence());
    }

    setOwnChange(true);
    const bool accepted = shortcutRegistry->setBindings(row->commandId, row->contextId, sequences);
    setOwnChange(false);
    if (!accepted)
    {
        QMessageBox::warning(owner, QcwKeysPreferencesPage::tr("Shortcut Conflict"),
                             QcwKeysPreferencesPage::tr("That shortcut is already used in this When context."));
        return;
    }

    rebuild();
    selectKey(row->commandId, row->contextId, dialog.sequence());
}

void QcwKeysPreferencesPagePrivate::unbindSelected()
{
    const auto row = currentRow();
    if (!row || row->sequence.isEmpty())
    {
        return;
    }

    auto sequences = shortcutRegistry->bindings(row->commandId, row->contextId);
    sequences.removeAll(row->sequence);

    setOwnChange(true);
    shortcutRegistry->setBindings(row->commandId, row->contextId, sequences);
    setOwnChange(false);
    rebuild();
}

void QcwKeysPreferencesPagePrivate::restoreSelectedCommand()
{
    const auto row = currentRow();
    if (!row)
    {
        return;
    }

    setOwnChange(true);
    shortcutRegistry->resetCommand(row->commandId);
    setOwnChange(false);
    rebuild();
}

void QcwKeysPreferencesPagePrivate::copyScheme()
{
    bool ok = false;
    const auto name =
        QInputDialog::getText(owner, QcwKeysPreferencesPage::tr("Copy Scheme"),
                              QcwKeysPreferencesPage::tr("New scheme name:"), QLineEdit::Normal, QString(), &ok);
    if (!ok || name.trimmed().isEmpty())
    {
        return;
    }

    setOwnChange(true);
    const auto newId = shortcutRegistry->copyScheme(shortcutRegistry->activeScheme(), name);
    if (!newId.isEmpty())
    {
        shortcutRegistry->setActiveScheme(newId);
    }
    setOwnChange(false);

    if (newId.isEmpty())
    {
        QMessageBox::warning(owner, QcwKeysPreferencesPage::tr("Copy Scheme Failed"),
                             QcwKeysPreferencesPage::tr("A scheme with that name already exists."));
        return;
    }

    populateSchemes();
    rebuild();
}

void QcwKeysPreferencesPagePrivate::renameScheme()
{
    const auto schemeId = shortcutRegistry->activeScheme();
    if (schemeId == QLatin1String("default"))
    {
        return;
    }

    bool ok = false;
    const auto name = QInputDialog::getText(owner, QcwKeysPreferencesPage::tr("Rename Scheme"),
                                            QcwKeysPreferencesPage::tr("New scheme name:"), QLineEdit::Normal,
                                            schemeCombo->currentText(), &ok);
    if (!ok || name.trimmed().isEmpty())
    {
        return;
    }

    setOwnChange(true);
    const bool renamed = shortcutRegistry->renameScheme(schemeId, name);
    setOwnChange(false);
    if (!renamed)
    {
        QMessageBox::warning(owner, QcwKeysPreferencesPage::tr("Rename Scheme Failed"),
                             QcwKeysPreferencesPage::tr("A scheme with that name already exists."));
        return;
    }

    populateSchemes();
}

void QcwKeysPreferencesPagePrivate::deleteScheme()
{
    const auto schemeId = shortcutRegistry->activeScheme();
    if (schemeId == QLatin1String("default"))
    {
        return;
    }

    if (QMessageBox::question(owner, QcwKeysPreferencesPage::tr("Delete Scheme"),
                              QcwKeysPreferencesPage::tr("Delete the active scheme and its bindings?")) !=
        QMessageBox::Yes)
    {
        return;
    }

    setOwnChange(true);
    shortcutRegistry->removeScheme(schemeId);
    setOwnChange(false);
    populateSchemes();
    rebuild();
}

void QcwKeysPreferencesPagePrivate::setOwnChange(bool own)
{
    ownChange = own;
}

// -----------------------------------------------------------------------------

QcwKeysPreferencesPage::QcwKeysPreferencesPage(QWidget* parent) :
    QcwPreferencesPage { parent }, impl { new QcwKeysPreferencesPagePrivate { this } }
{
    impl->setupUi();
}

QcwKeysPreferencesPage::~QcwKeysPreferencesPage()
{
    delete impl;
}

QString QcwKeysPreferencesPage::settingsGroup() const
{
    return QStringLiteral("general/keys");
}

QString QcwKeysPreferencesPage::name() const
{
    return tr("Keys");
}

bool QcwKeysPreferencesPage::matchesFilter(const QString& filterText) const
{
    for (const auto& row : impl->model->rows())
    {
        if (row.searchText.contains(filterText, Qt::CaseInsensitive))
        {
            return true;
        }
    }

    return false;
}

void QcwKeysPreferencesPage::restoreDefaults()
{
    if (QMessageBox::question(this, tr("Restore Keys"), tr("Remove every user binding in the active scheme?")) !=
        QMessageBox::Yes)
    {
        return;
    }

    impl->setOwnChange(true);
    shortcutRegistry->resetAll();
    impl->setOwnChange(false);
    impl->rebuild();
}

void QcwKeysPreferencesPage::loadSettings()
{
    impl->setOwnChange(true);
    shortcutRegistry->reload();
    impl->setOwnChange(false);
    impl->populateSchemes();
    impl->populateContexts();
    impl->rebuild();
}

void QcwKeysPreferencesPage::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange)
    {
        impl->retranslateUi();
        impl->populateSchemes();
        impl->populateContexts();
        impl->rebuild();
    }

    QcwPreferencesPage::changeEvent(event);
}

QT_END_NAMESPACE
