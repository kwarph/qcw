// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "QcwKeysPreferencesPage.h"

#include "QcwActionSetRegistry.h"
#include "QcwCommandRegistry.h"
#include "QcwKeyAssist.h"
#include "QcwShortcutRegistry.h"
#include "QcwTableDataType.h"
#include "QcwTableModel.h"
#include "QcwTableProxyModel.h"
#include "QcwTableView.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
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
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTextStream>
#include <QStringConverter>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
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

/// The advanced filter dialog: command/binding text, context tree and category checklist.
class QcwKeysFilterDialog : public QDialog
{
public:
    QcwKeysFilterDialog(const QcwKeysFilter& initial, QWidget* parent) :
        QDialog { parent }
    {
        setWindowTitle(QcwKeysPreferencesPage::tr("Filters"));
        auto* layout = new QVBoxLayout { this };

        auto* textLayout = new QFormLayout;
        mCommandEdit = new QLineEdit { initial.commandText, this };
        mCommandEdit->setObjectName(QStringLiteral("keysFilterCommand"));
        textLayout->addRow(QcwKeysPreferencesPage::tr("Command contains:"), mCommandEdit);
        mBindingEdit = new QLineEdit { initial.bindingText, this };
        mBindingEdit->setObjectName(QStringLiteral("keysFilterBinding"));
        textLayout->addRow(QcwKeysPreferencesPage::tr("Binding contains:"), mBindingEdit);
        layout->addLayout(textLayout);

        layout->addWidget(new QLabel { QcwKeysPreferencesPage::tr("When contexts:"), this });
        mContextTree = new QTreeWidget { this };
        mContextTree->setObjectName(QStringLiteral("keysFilterContexts"));
        mContextTree->setHeaderHidden(true);
        mContextTree->setRootIsDecorated(true);
        mContextTree->setMaximumHeight(170);

        const auto contexts = shortcutRegistry->contexts();
        QMap<QString, QList<QcwShortcutContext>> children;
        for (const auto& context : contexts)
        {
            children[context.parentId].append(context);
        }

        std::function<void(QTreeWidgetItem*, const QString&)> addContext =
            [&](QTreeWidgetItem* parentItem, const QString& parentId)
        {
            const auto childContexts = children.value(parentId);
            for (const auto& context : childContexts)
            {
                auto* item = parentItem ? new QTreeWidgetItem { parentItem } : new QTreeWidgetItem { mContextTree };
                item->setText(0, shortcutRegistry->contextLabel(context.id));
                item->setData(0, Qt::UserRole, context.id);
                item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
                item->setCheckState(0, initial.contextIds.contains(context.id) ? Qt::Checked : Qt::Unchecked);
                addContext(item, context.id);
            }
        };
        addContext(nullptr, QString());
        mContextTree->expandAll();
        layout->addWidget(mContextTree);

        QObject::connect(mContextTree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int)
        {
            if (mPropagatingContexts)
            {
                return;
            }

            mPropagatingContexts = true;
            const auto state = item->checkState(0);
            std::function<void(QTreeWidgetItem*)> propagate = [&](QTreeWidgetItem* parent)
            {
                for (int i = 0; i < parent->childCount(); ++i)
                {
                    auto* child = parent->child(i);
                    child->setCheckState(0, state);
                    propagate(child);
                }
            };
            propagate(item);
            mPropagatingContexts = false;
        });

        layout->addWidget(new QLabel { QcwKeysPreferencesPage::tr("Categories:"), this });
        mCategoryList = new QListWidget { this };
        mCategoryList->setObjectName(QStringLiteral("keysFilterCategories"));
        mCategoryList->setMaximumHeight(130);
        QSet<QString> categories;
        for (const auto& info : commandRegistry->commands())
        {
            categories.insert(info.category.isEmpty() ? QcwKeysPreferencesPage::tr("Application") : info.category);
        }
        QStringList sortedCategories = categories.values();
        std::sort(sortedCategories.begin(), sortedCategories.end(), [](const QString& left, const QString& right)
        {
            return QString::compare(left, right, Qt::CaseInsensitive) < 0;
        });
        for (const auto& category : sortedCategories)
        {
            auto* item = new QListWidgetItem { category, mCategoryList };
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState(initial.categories.contains(category) ? Qt::Checked : Qt::Unchecked);
        }
        layout->addWidget(mCategoryList);

        mIncludeUnbound = new QCheckBox { QcwKeysPreferencesPage::tr("Include unbound commands"), this };
        mIncludeUnbound->setChecked(initial.includeUnbound);
        layout->addWidget(mIncludeUnbound);
        mOnlyConflicts = new QCheckBox { QcwKeysPreferencesPage::tr("Only conflicts"), this };
        mOnlyConflicts->setChecked(initial.onlyConflicts);
        layout->addWidget(mOnlyConflicts);
        mOnlyUserModified = new QCheckBox { QcwKeysPreferencesPage::tr("Only user-modified"), this };
        mOnlyUserModified->setChecked(initial.onlyUserModified);
        layout->addWidget(mOnlyUserModified);

        auto* buttons =
            new QDialogButtonBox { QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::Reset, this };
        layout->addWidget(buttons);
        QObject::connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        QObject::connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        QObject::connect(buttons, &QDialogButtonBox::clicked, this, [this, buttons](QAbstractButton* button)
        {
            if (buttons->buttonRole(button) == QDialogButtonBox::ResetRole)
            {
                reset();
            }
        });

        resize(440, 560);
    }

    QcwKeysFilter filter() const
    {
        QcwKeysFilter result;
        result.commandText = mCommandEdit->text().trimmed();
        result.bindingText = mBindingEdit->text().trimmed();
        result.includeUnbound = mIncludeUnbound->isChecked();
        result.onlyConflicts = mOnlyConflicts->isChecked();
        result.onlyUserModified = mOnlyUserModified->isChecked();

        QTreeWidgetItemIterator contexts { mContextTree };
        while (*contexts)
        {
            auto* item = *contexts;
            if (item->checkState(0) == Qt::Checked)
            {
                result.contextIds.insert(item->data(0, Qt::UserRole).toString());
            }
            ++contexts;
        }

        for (int i = 0; i < mCategoryList->count(); ++i)
        {
            auto* item = mCategoryList->item(i);
            if (item->checkState() == Qt::Checked)
            {
                result.categories.insert(item->text());
            }
        }

        return result;
    }

private:
    void reset()
    {
        mCommandEdit->clear();
        mBindingEdit->clear();
        mIncludeUnbound->setChecked(true);
        mOnlyConflicts->setChecked(false);
        mOnlyUserModified->setChecked(false);
        mPropagatingContexts = true;
        QTreeWidgetItemIterator contexts { mContextTree };
        while (*contexts)
        {
            (*contexts)->setCheckState(0, Qt::Unchecked);
            ++contexts;
        }
        for (int i = 0; i < mCategoryList->count(); ++i)
        {
            mCategoryList->item(i)->setCheckState(Qt::Unchecked);
        }
        mPropagatingContexts = false;
    }

    QLineEdit* mCommandEdit { nullptr };
    QLineEdit* mBindingEdit { nullptr };
    QTreeWidget* mContextTree { nullptr };
    QListWidget* mCategoryList { nullptr };
    QCheckBox* mIncludeUnbound { nullptr };
    QCheckBox* mOnlyConflicts { nullptr };
    QCheckBox* mOnlyUserModified { nullptr };
    bool mPropagatingContexts { false };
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

    void setFilter(const QcwKeysFilter& filter)
    {
        beginFilterChange();
        mFilter = filter;
        endFilterChange(Direction::Rows);
    }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override
    {
        if (!QcwTableProxyModel::filterAcceptsRow(sourceRow, sourceParent))
        {
            return false;
        }

        const auto index = sourceModel()->index(sourceRow, 0, sourceParent);
        if (!mQuery.isEmpty() && !index.data(SearchRole).toString().contains(mQuery, Qt::CaseInsensitive))
        {
            return false;
        }

        auto* keysModel = static_cast<QcwKeysTableModel*>(sourceModel());
        const auto row = keysModel->rowAt(sourceRow);
        if (!row)
        {
            return true;
        }

        if (!mFilter.includeUnbound && row->sequence.isEmpty())
        {
            return false;
        }
        if (mFilter.onlyConflicts && !row->conflict)
        {
            return false;
        }
        if (mFilter.onlyUserModified && !row->userDefined)
        {
            return false;
        }
        if (!mFilter.commandText.isEmpty())
        {
            const auto haystack = row->label.isEmpty() ? row->commandId : row->label;
            if (!haystack.contains(mFilter.commandText, Qt::CaseInsensitive) &&
                !row->commandId.contains(mFilter.commandText, Qt::CaseInsensitive))
            {
                return false;
            }
        }
        if (!mFilter.bindingText.isEmpty() &&
            !row->sequence.toString(QKeySequence::NativeText).contains(mFilter.bindingText, Qt::CaseInsensitive))
        {
            return false;
        }
        if (!mFilter.contextIds.isEmpty())
        {
            bool matches = false;
            for (const auto& selected : mFilter.contextIds)
            {
                if (shortcutRegistry->isContextAncestor(selected, row->contextId))
                {
                    matches = true;
                    break;
                }
            }
            if (!matches)
            {
                return false;
            }
        }
        if (!mFilter.categories.isEmpty())
        {
            const auto category = row->category.isEmpty() ? QcwKeysPreferencesPage::tr("Application") : row->category;
            if (!mFilter.categories.contains(category))
            {
                return false;
            }
        }

        return true;
    }

private:
    QString mQuery;
    QcwKeysFilter mFilter;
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
    void showFilters();
    void exportCsv();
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
    QGroupBox* keyAssistGroup { nullptr };
    QCheckBox* keyAssistKeyboard { nullptr };
    QCheckBox* keyAssistMouse { nullptr };
    QPushButton* addButton { nullptr };
    QPushButton* unbindButton { nullptr };
    QPushButton* restoreButton { nullptr };
    QPushButton* filtersButton { nullptr };
    QPushButton* exportButton { nullptr };
    QAction* copySchemeAction { nullptr };
    QAction* renameSchemeAction { nullptr };
    QAction* deleteSchemeAction { nullptr };
    QAction* quickFilterAction { nullptr };
    QAction* advancedFilterAction { nullptr };
    QAction* clearFiltersAction { nullptr };
    QcwKeysFilter advancedFilter;
    bool updating { false };
    bool rebuilding { false };
    bool ownChange { false };
    bool registeringContexts { false };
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
    schemeMenuButton->setObjectName(QStringLiteral("keysSchemeMenuButton"));
    schemeMenuButton->setText(QcwKeysPreferencesPage::tr("Manage Schemes..."));
    schemeMenuButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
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

    // Keep the table's filter actions available: the Keys page uses the proxy's column filters
    // and puts the quick/advanced filter commands in the same context menu. The other local
    // actions would duplicate the command-binding UI or add unrelated table features.
    for (const auto& actionId :
         { QcwTableActionIds::Copy, QcwTableActionIds::ConfigView, QcwTableActionIds::AdjustColumnsWidth,
           QcwTableActionIds::GotoLine, QcwTableActionIds::ExportToCSV, QcwTableActionIds::AdjustColumnWidthByHeader,
           QcwTableActionIds::FillTableWidth, QcwTableActionIds::ShowLineNumber })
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

    quickFilterAction = new QAction { QcwKeysPreferencesPage::tr("Quick Filter..."), owner };
    quickFilterAction->setObjectName(QStringLiteral("keysQuickFilterAction"));
    advancedFilterAction = new QAction { QcwKeysPreferencesPage::tr("Advanced Filters..."), owner };
    advancedFilterAction->setObjectName(QStringLiteral("keysAdvancedFilterAction"));
    clearFiltersAction = new QAction { QcwKeysPreferencesPage::tr("Clear Filters"), owner };
    clearFiltersAction->setObjectName(QStringLiteral("keysClearFiltersAction"));
    if (auto* menu = tableView->contextMenu())
    {
        menu->addSeparator();
        menu->addAction(quickFilterAction);
        menu->addAction(advancedFilterAction);
        menu->addAction(clearFiltersAction);
    }

    QObject::connect(quickFilterAction, &QAction::triggered, owner, [this]
    {
        filterEdit->setFocus();
        filterEdit->selectAll();
    });
    QObject::connect(advancedFilterAction, &QAction::triggered, owner, [this]
    {
        showFilters();
    });
    QObject::connect(clearFiltersAction, &QAction::triggered, owner, [this]
    {
        filterEdit->clear();
        advancedFilter = {};
        proxy->setFilter({});
        proxy->clearAllFilters();
    });

    // The command buttons belong to the table, not to the detail form.
    auto* buttonLayout = new QHBoxLayout;
    addButton = new QPushButton { QcwKeysPreferencesPage::tr("Copy Command"), owner };
    addButton->setObjectName(QStringLiteral("keysCopyCommandButton"));
    unbindButton = new QPushButton { QcwKeysPreferencesPage::tr("Unbind Command"), owner };
    restoreButton = new QPushButton { QcwKeysPreferencesPage::tr("Restore Command"), owner };
    filtersButton = new QPushButton { QcwKeysPreferencesPage::tr("Filters..."), owner };
    filtersButton->setObjectName(QStringLiteral("keysFiltersButton"));
    exportButton = new QPushButton { QcwKeysPreferencesPage::tr("Export CSV..."), owner };
    exportButton->setObjectName(QStringLiteral("keysExportButton"));
    buttonLayout->addWidget(addButton);
    buttonLayout->addWidget(unbindButton);
    buttonLayout->addWidget(restoreButton);
    buttonLayout->addStretch(1);
    buttonLayout->addWidget(filtersButton);
    buttonLayout->addWidget(exportButton);
    layout->addLayout(buttonLayout);

    auto* detailWidget = new QWidget { owner };
    auto* detailLayout = new QHBoxLayout { detailWidget };
    detailLayout->setContentsMargins(0, 0, 0, 0);
    auto* formLayout = new QFormLayout;
    formLayout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    nameCaption = new QLabel { detailWidget };
    nameLabel = new QLabel { detailWidget };
    nameLabel->setObjectName(QStringLiteral("keysNameLabel"));
    nameLabel->setWordWrap(true);
    formLayout->addRow(nameCaption, nameLabel);

    descriptionCaption = new QLabel { detailWidget };
    descriptionLabel = new QLabel { detailWidget };
    descriptionLabel->setWordWrap(true);
    formLayout->addRow(descriptionCaption, descriptionLabel);

    bindingCaption = new QLabel { detailWidget };
    bindingEdit = new QKeySequenceEdit { detailWidget };
    bindingEdit->setObjectName(QStringLiteral("keysBindingEdit"));
    formLayout->addRow(bindingCaption, bindingEdit);

    whenCaption = new QLabel { detailWidget };
    contextCombo = new QComboBox { detailWidget };
    contextCombo->setObjectName(QStringLiteral("keysContextCombo"));
    formLayout->addRow(whenCaption, contextCombo);

    auto* conflictsLayout = new QVBoxLayout;
    conflictsCaption = new QLabel { detailWidget };
    conflictsLayout->addWidget(conflictsCaption);
    conflictsTable = new QTableWidget { 0, 2, detailWidget };
    conflictsTable->setObjectName(QStringLiteral("keysConflictsTable"));
    conflictsTable->setHorizontalHeaderLabels(
        { QcwKeysPreferencesPage::tr("Command"), QcwKeysPreferencesPage::tr("When") });
    conflictsTable->horizontalHeader()->setStretchLastSection(true);
    conflictsTable->verticalHeader()->setVisible(false);
    conflictsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    conflictsTable->setSelectionMode(QAbstractItemView::NoSelection);
    conflictsTable->setMinimumWidth(280);
    conflictsTable->setMinimumHeight(110);
    conflictsLayout->addWidget(conflictsTable, 1);

    detailLayout->addLayout(formLayout, 3);
    detailLayout->addLayout(conflictsLayout, 2);
    layout->addWidget(detailWidget);

    keyAssistGroup = new QGroupBox { owner };
    auto* keyAssistLayout = new QVBoxLayout { keyAssistGroup };
    keyAssistKeyboard = new QCheckBox { keyAssistGroup };
    keyAssistKeyboard->setObjectName(QStringLiteral("keyAssistKeyboard"));
    keyAssistLayout->addWidget(keyAssistKeyboard);
    keyAssistMouse = new QCheckBox { keyAssistGroup };
    keyAssistMouse->setObjectName(QStringLiteral("keyAssistMouse"));
    keyAssistLayout->addWidget(keyAssistMouse);
    layout->addWidget(keyAssistGroup);

    QObject::connect(keyAssistKeyboard, &QCheckBox::toggled, owner, [](bool checked)
    {
        keyAssist->setKeyboardEnabled(checked);
    });
    QObject::connect(keyAssistMouse, &QCheckBox::toggled, owner, [](bool checked)
    {
        keyAssist->setMouseEnabled(checked);
    });

    {
        const QSignalBlocker keyboardBlocker { keyAssistKeyboard };
        const QSignalBlocker mouseBlocker { keyAssistMouse };
        keyAssistKeyboard->setChecked(keyAssist->keyboardEnabled());
        keyAssistMouse->setChecked(keyAssist->mouseEnabled());
    }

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
    QObject::connect(filtersButton, &QPushButton::clicked, owner, [this]
    {
        showFilters();
    });
    QObject::connect(exportButton, &QPushButton::clicked, owner, [this]
    {
        exportCsv();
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
        if (!ownChange && !registeringContexts)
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
    schemeMenuButton->setText(QcwKeysPreferencesPage::tr("Manage Schemes..."));
    schemeMenuButton->setToolTip(QcwKeysPreferencesPage::tr("Manage key schemes"));
    filterEdit->setPlaceholderText(QcwKeysPreferencesPage::tr("Filter commands..."));
    addButton->setText(QcwKeysPreferencesPage::tr("Copy Command"));
    unbindButton->setText(QcwKeysPreferencesPage::tr("Unbind Command"));
    restoreButton->setText(QcwKeysPreferencesPage::tr("Restore Command"));
    filtersButton->setText(QcwKeysPreferencesPage::tr("Filters..."));
    exportButton->setText(QcwKeysPreferencesPage::tr("Export CSV..."));
    keyAssistGroup->setTitle(QcwKeysPreferencesPage::tr("Key Assist"));
    keyAssistKeyboard->setText(QcwKeysPreferencesPage::tr("Show key assist for keyboard commands"));
    keyAssistMouse->setText(QcwKeysPreferencesPage::tr("Show key assist for mouse commands"));
    copySchemeAction->setText(QcwKeysPreferencesPage::tr("Copy Scheme..."));
    renameSchemeAction->setText(QcwKeysPreferencesPage::tr("Rename Scheme..."));
    deleteSchemeAction->setText(QcwKeysPreferencesPage::tr("Delete Scheme..."));
    quickFilterAction->setText(QcwKeysPreferencesPage::tr("Quick Filter..."));
    advancedFilterAction->setText(QcwKeysPreferencesPage::tr("Advanced Filters..."));
    clearFiltersAction->setText(QcwKeysPreferencesPage::tr("Clear Filters"));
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
    const bool isPlugin = shortcutRegistry->isPluginScheme(active);
    renameSchemeAction->setEnabled(!isDefault && !isPlugin);
    deleteSchemeAction->setEnabled(!isDefault && !isPlugin);
}

void QcwKeysPreferencesPagePrivate::populateContexts()
{
    // Give every registered action set a When context (actionSet:<id>). The registry activates
    // these contexts through the current perspective even before the page ever registers a
    // label; registration is what makes them selectable here.
    registeringContexts = true;
    QSet<QString> registered;
    for (const auto& context : shortcutRegistry->contexts())
    {
        registered.insert(context.id);
    }
    for (const auto& actionSet : actionSetRegistry->allActionSets())
    {
        const auto contextId = QcwShortcutRegistry::actionSetContextId(actionSet.id);
        if (!registered.contains(contextId) ||
            (shortcutRegistry->contextLabel(contextId) != actionSet.label && !actionSet.label.isEmpty()))
        {
            shortcutRegistry->registerContext({ contextId, actionSet.label, QStringLiteral("window") });
        }
    }
    registeringContexts = false;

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
    proxy->setFilter(advancedFilter);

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
    const bool editable = !shortcutRegistry->isPluginScheme(shortcutRegistry->activeScheme());
    bindingEdit->setEnabled(editable);

    populateContexts();
    const int contextIndex = contextCombo->findData(row->contextId);
    if (contextIndex >= 0)
    {
        contextCombo->setCurrentIndex(contextIndex);
    }
    contextCombo->setEnabled(!row->sequence.isEmpty() && editable);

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

    addButton->setEnabled(editable);
    unbindButton->setEnabled(editable && !row->sequence.isEmpty());
    restoreButton->setEnabled(editable);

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

void QcwKeysPreferencesPagePrivate::showFilters()
{
    QcwKeysFilterDialog dialog { advancedFilter, owner };
    if (dialog.exec() != QDialog::Accepted)
    {
        return;
    }

    advancedFilter = dialog.filter();
    proxy->setFilter(advancedFilter);
    if (proxy->rowCount() > 0)
    {
        tableView->setCurrentIndex(proxy->index(0, 0));
    }
    else
    {
        clearDetail();
    }
}

void QcwKeysPreferencesPagePrivate::exportCsv()
{
    const auto filename = QFileDialog::getSaveFileName(owner, QcwKeysPreferencesPage::tr("Export Keys"),
                                                       QDir::homePath() + QStringLiteral("/keys.csv"),
                                                       QcwKeysPreferencesPage::tr("CSV Files (*.csv);;All Files (*)"));
    if (filename.isEmpty())
    {
        return;
    }

    if (!owner->exportToCsv(filename))
    {
        QMessageBox::warning(owner, QcwKeysPreferencesPage::tr("Export Keys Failed"),
                             QcwKeysPreferencesPage::tr("Could not write the file."));
    }
}

void QcwKeysPreferencesPagePrivate::setOwnChange(bool own)
{
    ownChange = own;
}

// -----------------------------------------------------------------------------

bool QcwKeysFilter::isEmpty() const
{
    return commandText.isEmpty() && bindingText.isEmpty() && contextIds.isEmpty() && categories.isEmpty() &&
           includeUnbound && !onlyConflicts && !onlyUserModified;
}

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
    return QStringLiteral("keys");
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

QcwKeysFilter QcwKeysPreferencesPage::filter() const
{
    return impl->advancedFilter;
}

void QcwKeysPreferencesPage::setFilter(const QcwKeysFilter& filter)
{
    impl->advancedFilter = filter;
    impl->proxy->setFilter(filter);
    if (impl->proxy->rowCount() > 0)
    {
        impl->tableView->setCurrentIndex(impl->proxy->index(0, 0));
    }
    else
    {
        impl->clearDetail();
    }
}

bool QcwKeysPreferencesPage::exportToCsv(const QString& filename) const
{
    QFile file { filename };
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
    {
        return false;
    }

    QString schemeName = shortcutRegistry->activeScheme();
    for (const auto& scheme : shortcutRegistry->schemes())
    {
        if (scheme.id == shortcutRegistry->activeScheme())
        {
            schemeName = scheme.name;
            break;
        }
    }

    const auto quote = [](const QString& text)
    {
        QString escaped = text;
        escaped.replace(QLatin1Char('"'), QStringLiteral(""
                                                         ""));
        return QLatin1Char('"') + escaped + QLatin1Char('"');
    };

    QTextStream stream { &file };
    stream.setEncoding(QStringConverter::Utf8);
    stream << QChar(0xFEFF);
    stream << quote(QcwKeysPreferencesPage::tr("Command")) << QLatin1Char(',')
           << quote(QcwKeysPreferencesPage::tr("Command ID")) << QLatin1Char(',')
           << quote(QcwKeysPreferencesPage::tr("Binding")) << QLatin1Char(',')
           << quote(QcwKeysPreferencesPage::tr("When")) << QLatin1Char(',')
           << quote(QcwKeysPreferencesPage::tr("Category")) << QLatin1Char(',')
           << quote(QcwKeysPreferencesPage::tr("Scheme")) << QLatin1Char(',')
           << quote(QcwKeysPreferencesPage::tr("User")) << QLatin1Char(',')
           << quote(QcwKeysPreferencesPage::tr("Conflict")) << QLatin1Char('\n');

    for (const auto& row : impl->model->rows())
    {
        const auto binding = row.sequence.isEmpty() ? QString() : row.sequence.toString(QKeySequence::NativeText);
        const auto category = row.category.isEmpty() ? QcwKeysPreferencesPage::tr("Application") : row.category;
        stream << quote(row.label.isEmpty() ? row.commandId : row.label) << QLatin1Char(',') << quote(row.commandId)
               << QLatin1Char(',') << quote(binding) << QLatin1Char(',')
               << quote(shortcutRegistry->contextLabel(row.contextId)) << QLatin1Char(',') << quote(category)
               << QLatin1Char(',') << quote(schemeName) << QLatin1Char(',')
               << quote(row.userDefined ? QStringLiteral("U") : QString()) << QLatin1Char(',')
               << quote(row.conflict ? QStringLiteral("C") : QString()) << QLatin1Char('\n');
    }

    return true;
}

void QcwKeysPreferencesPage::restoreDefaults()
{
    if (shortcutRegistry->isPluginScheme(shortcutRegistry->activeScheme()))
    {
        return;
    }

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
    keyAssist->reload();
    impl->setOwnChange(false);

    const QSignalBlocker keyboardBlocker { impl->keyAssistKeyboard };
    const QSignalBlocker mouseBlocker { impl->keyAssistMouse };
    impl->keyAssistKeyboard->setChecked(keyAssist->keyboardEnabled());
    impl->keyAssistMouse->setChecked(keyAssist->mouseEnabled());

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
