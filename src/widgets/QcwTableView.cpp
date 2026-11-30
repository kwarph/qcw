// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "QcwTableView.h"

#include "QcwColumnMeta.h"
#include "QcwFixedRowHeightItemDelegate.h"
#include "QcwOverlayScrollBarUtils.h"
#include "QcwPathUtils.h"
#include "QcwTableModel.h"
#include "QcwTableProxyModel.h"
#include "QcwViewConfigureDialog.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFontMetrics>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QSpinBox>
#include <QSpacerItem>
#include <QStringListModel>
#include <QTextStream>
#include <QVBoxLayout>

#include <set>
#include <utility>

QT_BEGIN_NAMESPACE

namespace
{

/// The minimal row-number prompt used by the "Go to Line" action.
class QcwGotoLineDialog : public QDialog
{
public:
    explicit QcwGotoLineDialog(int maxLineNumber, QWidget* parent) :
        QDialog { parent }
    {
        auto* layout = new QVBoxLayout { this };

        auto* label = new QLabel { tr("Enter line number (1 .. %1):").arg(maxLineNumber), this };
        layout->addWidget(label);

        mSpinBox = new QSpinBox { this };
        mSpinBox->setMinimum(1);
        mSpinBox->setMaximum(maxLineNumber);
        layout->addWidget(mSpinBox);

        layout->addItem(new QSpacerItem { 20, 1, QSizePolicy::Minimum, QSizePolicy::Expanding });

        auto* buttonBox = new QDialogButtonBox { this };
        buttonBox->setOrientation(Qt::Horizontal);
        buttonBox->setStandardButtons(QDialogButtonBox::Cancel | QDialogButtonBox::Ok);
        layout->addWidget(buttonBox);

        buttonBox->button(QDialogButtonBox::Ok)->setText(tr("&Go to Line"));
        setWindowTitle(tr("Go to Line"));

        connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

        resize(300, 105);
    }

    void setCurrentLine(int lineNumber)
    {
        mSpinBox->setValue(lineNumber);
    }

    int lineNumber() const
    {
        return mSpinBox->value();
    }

    static QString tr(const char* text)
    {
        return QCoreApplication::translate("QcwTableView", text);
    }

private:
    QSpinBox* mSpinBox { nullptr };
};

/// The value picker used by the "Filter by Column" action.
class QcwFilterDialog : public QDialog
{
public:
    QcwFilterDialog(QWidget* parent,
                    const QString& filterName,
                    const QSet<QString>& currentFilters,
                    const QSet<QString>& values) :
        QDialog { parent }
    {
        setupUi();
        initDialog(filterName, currentFilters, values);
        connectEvents();
    }

    QSet<QString> selected() const
    {
        QSet<QString> selectedFilters;
        const auto indexes = mListView->selectionModel()->selectedIndexes();
        for (const auto& index : indexes)
        {
            selectedFilters.insert(index.data().toString());
        }
        return selectedFilters;
    }

    bool isIncluding() const
    {
        return mIncludeButton->isChecked();
    }

    static QString tr(const char* text)
    {
        return QCoreApplication::translate("QcwTableView", text);
    }

private:
    void setupUi()
    {
        resize(300, 400);

        auto* mainLayout = new QVBoxLayout { this };
        mainLayout->setSpacing(6);
        mainLayout->setContentsMargins(9, 9, 9, 9);

        mGroupBox = new QGroupBox { this };
        auto* groupLayout = new QVBoxLayout { mGroupBox };
        groupLayout->setContentsMargins(9, 9, 9, 9);

        mSearchEdit = new QLineEdit { mGroupBox };
        mSearchEdit->setClearButtonEnabled(true);
        groupLayout->addWidget(mSearchEdit);

        mListView = new QListView { mGroupBox };
        mListView->setFrameShape(QFrame::StyledPanel);
        mListView->setEditTriggers(QAbstractItemView::NoEditTriggers);
        mListView->setDropIndicatorShown(false);
        mListView->setSelectionMode(QAbstractItemView::ExtendedSelection);
        mListView->setSelectionBehavior(QAbstractItemView::SelectRows);
        mListView->setItemDelegate(new QcwFixedRowHeightItemDelegate { mListView });
        attachOverlayScrollBar(mListView, this);
        groupLayout->addWidget(mListView);

        auto* modeFrame = new QFrame { mGroupBox };
        modeFrame->setFrameShape(QFrame::NoFrame);
        modeFrame->setFrameShadow(QFrame::Raised);

        auto* modeLayout = new QHBoxLayout { modeFrame };
        modeLayout->setSpacing(12);
        modeLayout->setContentsMargins(0, 0, 0, 0);

        mIncludeButton = new QRadioButton { modeFrame };
        mIncludeButton->setChecked(true);
        modeLayout->addWidget(mIncludeButton);

        mExcludeButton = new QRadioButton { modeFrame };
        modeLayout->addWidget(mExcludeButton);

        modeLayout->addItem(new QSpacerItem { 40, 20, QSizePolicy::Expanding, QSizePolicy::Minimum });
        mIncludeButton->setText(tr("&Include"));
        mExcludeButton->setText(tr("&Exclude"));
        groupLayout->addWidget(modeFrame);

        mSelectAllCheckBox = new QCheckBox { mGroupBox };
        groupLayout->addWidget(mSelectAllCheckBox);

        mainLayout->addWidget(mGroupBox);

        auto* buttonBox = new QDialogButtonBox { this };
        buttonBox->setOrientation(Qt::Horizontal);
        buttonBox->setStandardButtons(QDialogButtonBox::Cancel | QDialogButtonBox::Ok);
        mainLayout->addWidget(buttonBox);

        setWindowTitle(tr("Filter by Column"));
        mGroupBox->setTitle(tr("Filter by"));
        mSearchEdit->setPlaceholderText(tr("Search items..."));
        mSelectAllCheckBox->setText(tr("Select &All"));

        connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    }

    void initDialog(const QString& filterName, const QSet<QString>& currentFilters, const QSet<QString>& values)
    {
        const auto title = tr("Filter by %1").arg(filterName);
        setWindowTitle(title);
        mGroupBox->setTitle(title);

        mProxyModel = new QSortFilterProxyModel { this };
        mProxyModel->setSourceModel(new QStringListModel { values.values(), this });
        mProxyModel->setSortCaseSensitivity(Qt::CaseInsensitive);
        mProxyModel->setFilterCaseSensitivity(Qt::CaseInsensitive);
        mProxyModel->setDynamicSortFilter(true);
        mProxyModel->sort(0);
        mListView->setModel(mProxyModel);

        if (!currentFilters.isEmpty())
        {
            for (int row = 0; row < mProxyModel->rowCount(); ++row)
            {
                const auto index = mProxyModel->index(row, 0);
                if (currentFilters.contains(index.data().toString()))
                {
                    mListView->selectionModel()->select(index, QItemSelectionModel::Select);
                }
            }
        }

        mListView->setFocus();
        mListView->setFocusPolicy(Qt::StrongFocus);
        mListView->setContextMenuPolicy(Qt::CustomContextMenu);

        mCopyAction = new QAction { tr("&Copy"), mListView };
        mCopyAction->setShortcut(QKeySequence(QKeySequence::Copy));
        mCopyAction->setShortcutContext(Qt::WidgetShortcut);
        mCopyAction->setStatusTip(tr("Copy the current selection's contents to the clipboard"));

        connect(mCopyAction, &QAction::triggered, this, [this]
        {
            QString text;
            const auto selection = mListView->selectionModel()->selection();
            int count = 0;
            for (const auto& index : selection.indexes())
            {
                if (count++ != 0)
                {
                    text += QLatin1Char('\n');
                }
                text += index.data().toString();
            }
            QApplication::clipboard()->setText(text);
        });

        auto* menu = new QMenu { mListView };
        menu->addAction(mCopyAction);

        connect(mListView, &QWidget::customContextMenuRequested, mListView, [this, menu](const QPoint& position)
        {
            menu->exec(mListView->viewport()->mapToGlobal(position));
        });
    }

    void connectEvents()
    {
        connect(mSearchEdit, &QLineEdit::textChanged, this, [this](const QString& text)
        {
            mProxyModel->setFilterRegularExpression(text);
            mListView->selectAll();
        });

        connect(mSelectAllCheckBox, &QCheckBox::toggled, this, [this](bool checked)
        {
            if (checked)
            {
                mListView->selectAll();
            }
            else
            {
                mListView->clearSelection();
            }
            mListView->setFocus();
        });

        connect(mListView, &QListView::doubleClicked, this, [this](const QModelIndex&)
        {
            accept();
        });
    }

private:
    QListView* mListView { nullptr };
    QRadioButton* mIncludeButton { nullptr };
    QRadioButton* mExcludeButton { nullptr };
    QCheckBox* mSelectAllCheckBox { nullptr };
    QLineEdit* mSearchEdit { nullptr };
    QGroupBox* mGroupBox { nullptr };
    QSortFilterProxyModel* mProxyModel { nullptr };
    QAction* mCopyAction { nullptr };
};

/// The width of @p column when it is sized from its contents.
int calcColumnWidth(QHeaderView* header, QAbstractItemModel* model, int column)
{
    if (header->isSectionHidden(column))
    {
        return 0;
    }

    bool hasCheckbox = false;
    QString widest;
    for (int row = 0; row < model->rowCount(); ++row)
    {
        const auto index = model->index(row, column);
        const auto text = index.data().toString();
        if (text.size() > widest.size())
        {
            widest = text;
        }

        hasCheckbox = hasCheckbox || model->flags(index).testFlag(Qt::ItemIsUserCheckable);
    }

    if (widest.size() < 3)
    {
        widest = QStringLiteral("XXX");
    }

    const QFontMetrics metrics { QApplication::font() };
    int width = metrics.boundingRect(widest).width() + 10;
    if (hasCheckbox)
    {
        width += 20;
    }

    return width;
}

} // namespace

class QcwTableViewPrivate
{
public:
    explicit QcwTableViewPrivate(QcwTableView* interface) :
        owner { interface }
    {
    }

    void setupUi();
    void prepareActions();
    void retranslateUi();
    void updateActionsState();
    void applyActionState(QAction* action, const QLatin1String& actionId, bool applicable, bool enabled);
    void showContextMenu(const QPoint& position);
    void syncCheckableActions();

    QcwTableView* owner;
    QcwTableModel* sourceModel { nullptr };
    QcwTableProxyModel* proxyModel { nullptr };
    QMenu* menu { nullptr };
    // The application-provided menu a right click shows instead of menu, or nullptr.
    QMenu* externalMenu { nullptr };
    QMap<QString, QAction*> actions;
    QMap<QString, qcw::ActionState> actionStates;
    QMetaObject::Connection selectionConnection;

    QAction* actionAdjustColumnsWidth { nullptr };
    QAction* actionConfigView { nullptr };
    QAction* actionGotoLine { nullptr };
    QAction* actionFilterByColumn { nullptr };
    QAction* actionClearFilterOnColumn { nullptr };
    QAction* actionClearAllFilters { nullptr };
    QAction* actionCopy { nullptr };
    QAction* actionExportToCsv { nullptr };
    QAction* actionAdjustColumnWidthByHeader { nullptr };
    QAction* actionFillTableWidth { nullptr };
    QAction* actionShowLineNumber { nullptr };

    bool adjustColumnWidthByHeader { true };
    bool fillTableWidth { false };
    QVariantMap pendingState;
    bool hasPendingState { false };
};

void QcwTableViewPrivate::setupUi()
{
    owner->setFrameShape(QFrame::NoFrame);
    attachOverlayScrollBar(owner, owner);
    owner->setContextMenuPolicy(Qt::CustomContextMenu);

    owner->setAlternatingRowColors(true);
    owner->setSelectionMode(QAbstractItemView::ExtendedSelection);
    owner->setSelectionBehavior(QAbstractItemView::SelectItems);
    owner->setWordWrap(false);
    owner->setIconSize(QSize(QcwFixedRowHeightItemDelegate::IconSize, QcwFixedRowHeightItemDelegate::IconSize));
    owner->setEditTriggers(QAbstractItemView::DoubleClicked);
    owner->horizontalHeader()->setHighlightSections(false);
    owner->verticalHeader()->setVisible(false);

    const QFontMetrics metrics { owner->font() };
    owner->horizontalHeader()->setMinimumSectionSize(metrics.boundingRect(QStringLiteral("XXX")).width());

    auto* verticalHeader = owner->verticalHeader();
    verticalHeader->setSectionResizeMode(QHeaderView::Fixed);
    verticalHeader->setDefaultSectionSize(QcwFixedRowHeightItemDelegate::RowHeight);
    verticalHeader->setObjectName(QStringLiteral("verticalTableHeader"));
    owner->horizontalHeader()->setObjectName(QStringLiteral("horizontalTableHeader"));

    menu = new QMenu { owner };
    prepareActions();

    QObject::connect(owner, &QWidget::customContextMenuRequested, owner, [this](const QPoint& position)
    {
        showContextMenu(position);
    });

    retranslateUi();
    updateActionsState();
}

void QcwTableViewPrivate::prepareActions()
{
    actionAdjustColumnsWidth = new QAction { owner };
    actionAdjustColumnsWidth->setShortcut(QKeySequence(QStringLiteral("Ctrl+J")));
    actionAdjustColumnsWidth->setShortcutContext(Qt::WidgetShortcut);
    actionAdjustColumnsWidth->setStatusTip(QcwTableView::tr("Adjust the columns width"));
    QObject::connect(actionAdjustColumnsWidth, &QAction::triggered, owner, &QcwTableView::adjustColumnsWidth);

    actionConfigView = new QAction { owner };
    actionConfigView->setShortcut(QKeySequence(QStringLiteral("C,V")));
    actionConfigView->setShortcutContext(Qt::WidgetShortcut);
    QObject::connect(actionConfigView, &QAction::triggered, owner, [this]
    {
        auto* dialog = new QcwViewConfigureDialog { owner->windowTitle(), owner, owner->horizontalHeader(), owner };
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->show();
    });

    actionGotoLine = new QAction { owner };
    actionGotoLine->setShortcut(QKeySequence(QStringLiteral("Ctrl+L")));
    actionGotoLine->setShortcutContext(Qt::WidgetShortcut);
    QObject::connect(actionGotoLine, &QAction::triggered, owner, [this]
    {
        auto* model = owner->model();
        if (!model)
        {
            return;
        }

        QcwGotoLineDialog dialog { model->rowCount(), owner };
        const auto current = owner->currentIndex();
        if (current.isValid())
        {
            dialog.setCurrentLine(current.row() + 1);
        }

        if (dialog.exec() != QDialog::Accepted)
        {
            return;
        }

        int column = 0;
        while (column < model->columnCount() && owner->isColumnHidden(column))
        {
            ++column;
        }

        const auto index = model->index(dialog.lineNumber() - 1, column);
        if (index.isValid())
        {
            owner->scrollTo(index, QAbstractItemView::PositionAtCenter);
            owner->selectionModel()->select(index, QItemSelectionModel::SelectCurrent);
        }
    });

    actionFilterByColumn = new QAction { owner };
    actionFilterByColumn->setVisible(false);
    QObject::connect(actionFilterByColumn, &QAction::triggered, owner, [this]
    {
        if (!proxyModel || !sourceModel)
        {
            return;
        }

        const int column = actionFilterByColumn->data().toInt();
        if (column < 0 || column >= sourceModel->columnCount())
        {
            return;
        }

        QSet<QString> values;
        const int rows = proxyModel->rowCount();
        for (int row = 0; row < rows; ++row)
        {
            values.insert(proxyModel->index(row, column).data().toString());
        }

        const auto columnName = proxyModel->headerData(column, Qt::Horizontal).toString();
        auto* dialog = new QcwFilterDialog { owner, columnName, proxyModel->filters(column), values };
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setWindowModality(Qt::NonModal);

        QObject::connect(dialog, &QDialog::accepted, owner, [this, column, dialog]
        {
            proxyModel->setFilters(column, dialog->selected(), dialog->isIncluding());
        });

        dialog->show();
    });

    actionClearFilterOnColumn = new QAction { owner };
    actionClearFilterOnColumn->setVisible(false);
    QObject::connect(actionClearFilterOnColumn, &QAction::triggered, owner, [this]
    {
        if (!proxyModel || !sourceModel)
        {
            return;
        }

        const int column = actionClearFilterOnColumn->data().toInt();
        if (column < 0 || column >= sourceModel->columnCount())
        {
            return;
        }

        proxyModel->clearFilters(column);
    });

    actionClearAllFilters = new QAction { owner };
    actionClearAllFilters->setShortcut(QKeySequence(QStringLiteral("C,F")));
    actionClearAllFilters->setShortcutContext(Qt::WidgetShortcut);
    QObject::connect(actionClearAllFilters, &QAction::triggered, owner, [this]
    {
        if (proxyModel)
        {
            proxyModel->clearAllFilters();
        }
    });

    actionExportToCsv = new QAction { owner };
    actionExportToCsv->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+E")));
    actionExportToCsv->setShortcutContext(Qt::WidgetShortcut);
    actionExportToCsv->setStatusTip(QcwTableView::tr("Save the data of current view to a csv file"));
    QObject::connect(actionExportToCsv, &QAction::triggered, owner, [this]
    {
        QString fileName =
            QFileDialog::getSaveFileName(owner, QcwTableView::tr("Export to CSV"), QcwLastVisitPath::get(),
                                         QcwTableView::tr("CSV Files (*.csv);;All Files (*)"));
        if (fileName.isEmpty())
        {
            return;
        }

        if (!fileName.endsWith(QStringLiteral(".csv"), Qt::CaseInsensitive))
        {
            fileName.append(QStringLiteral(".csv"));
        }

        owner->exportToCsv(fileName);
        QcwLastVisitPath::set(fileName);
    });

    actionCopy = new QAction { owner };
    actionCopy->setShortcut(QKeySequence(QKeySequence::Copy));
    actionCopy->setShortcutContext(Qt::WidgetShortcut);
    actionCopy->setStatusTip(QcwTableView::tr("Copy the current selection's contents to the clipboard"));
    QObject::connect(actionCopy, &QAction::triggered, owner, &QcwTableView::copySelection);

    actionAdjustColumnWidthByHeader = new QAction { owner };
    actionAdjustColumnWidthByHeader->setCheckable(true);
    actionAdjustColumnWidthByHeader->setChecked(adjustColumnWidthByHeader);
    QObject::connect(actionAdjustColumnWidthByHeader, &QAction::triggered, owner, [this](bool checked)
    {
        adjustColumnWidthByHeader = checked;
    });

    actionFillTableWidth = new QAction { owner };
    actionFillTableWidth->setCheckable(true);
    actionFillTableWidth->setChecked(fillTableWidth);
    QObject::connect(actionFillTableWidth, &QAction::triggered, owner, [this](bool checked)
    {
        fillTableWidth = checked;
    });

    actionShowLineNumber = new QAction { owner };
    actionShowLineNumber->setCheckable(true);
    actionShowLineNumber->setChecked(owner->verticalHeader()->isVisible());
    QObject::connect(actionShowLineNumber, &QAction::triggered, owner, [this](bool checked)
    {
        owner->verticalHeader()->setVisible(checked);
    });

    const auto add = [this](const QLatin1String& actionId, QAction* action)
    {
        actions.insert(QString(actionId), action);
        menu->addAction(action);
    };

    add(QcwTableActionIds::AdjustColumnsWidth, actionAdjustColumnsWidth);
    add(QcwTableActionIds::AdjustColumnWidthByHeader, actionAdjustColumnWidthByHeader);
    add(QcwTableActionIds::FillTableWidth, actionFillTableWidth);
    menu->addSeparator();
    add(QcwTableActionIds::ConfigView, actionConfigView);
    menu->addSeparator();
    add(QcwTableActionIds::FilterByColumn, actionFilterByColumn);
    add(QcwTableActionIds::ClearFilterOnColumn, actionClearFilterOnColumn);
    add(QcwTableActionIds::ClearAllFilters, actionClearAllFilters);
    menu->addSeparator();
    add(QcwTableActionIds::GotoLine, actionGotoLine);
    add(QcwTableActionIds::ShowLineNumber, actionShowLineNumber);
    menu->addSeparator();
    add(QcwTableActionIds::Copy, actionCopy);
    add(QcwTableActionIds::ExportToCSV, actionExportToCsv);

    owner->addActions({ actionAdjustColumnsWidth, actionAdjustColumnWidthByHeader, actionFillTableWidth,
                        actionConfigView, actionFilterByColumn, actionClearFilterOnColumn, actionClearAllFilters,
                        actionGotoLine, actionShowLineNumber, actionCopy, actionExportToCsv });
}

void QcwTableViewPrivate::retranslateUi()
{
    const auto setText = [](QAction* action, const QString& text, const QString& statusTip = {})
    {
        if (!action)
        {
            return;
        }

        action->setText(text);
        if (!statusTip.isEmpty())
        {
            action->setStatusTip(statusTip);
        }
    };

    setText(actionAdjustColumnsWidth, QcwTableView::tr("Adjust Columns Width"),
            QcwTableView::tr("Adjust the columns width"));
    setText(actionConfigView, QcwTableView::tr("Configure this View..."));
    setText(actionGotoLine, QcwTableView::tr("&Go to Line..."));
    setText(actionFilterByColumn, QcwTableView::tr("Filter by Column..."));
    setText(actionClearFilterOnColumn, QcwTableView::tr("Clear Filter on Column"));
    setText(actionClearAllFilters, QcwTableView::tr("Clear &All Filters"));
    setText(actionExportToCsv, QcwTableView::tr("E&xport as CSV..."),
            QcwTableView::tr("Save the data of current view to a csv file"));
    setText(actionCopy, QcwTableView::tr("&Copy"),
            QcwTableView::tr("Copy the current selection's contents to the clipboard"));
    setText(actionAdjustColumnWidthByHeader, QcwTableView::tr("Adjust Column Width by Header"));
    setText(actionFillTableWidth, QcwTableView::tr("Fill Table Width"));
    setText(actionShowLineNumber, QcwTableView::tr("Show Line Number"));
}

void QcwTableViewPrivate::applyActionState(QAction* action,
                                           const QLatin1String& actionId,
                                           bool applicable,
                                           bool enabled)
{
    if (!action)
    {
        return;
    }

    switch (actionStates.value(QString(actionId), qcw::ActionState::Enabled))
    {
    case qcw::ActionState::Hidden:
        action->setVisible(false);
        break;
    case qcw::ActionState::Disabled:
        action->setVisible(applicable);
        action->setEnabled(false);
        break;
    case qcw::ActionState::Enabled:
        action->setVisible(applicable);
        action->setEnabled(enabled);
        break;
    }
}

void QcwTableViewPrivate::updateActionsState()
{
    const bool hasModels = sourceModel && proxyModel;
    const bool hasRows = hasModels && sourceModel->rowCount() > 0;
    const bool hasSelection = hasRows && owner->selectionModel() && owner->selectionModel()->hasSelection();
    const bool hasCurrentColumn = hasRows && owner->currentIndex().isValid();
    const bool hasMultipleColumns = hasModels && proxyModel->columnCount() > 1;

    actionGotoLine->setEnabled(hasModels && owner->model()->rowCount() > 1);
    actionConfigView->setEnabled(hasModels);
    actionCopy->setEnabled(hasSelection);
    actionExportToCsv->setEnabled(hasRows);
    actionClearAllFilters->setEnabled(hasRows);
    actionFilterByColumn->setEnabled(hasCurrentColumn);
    actionClearFilterOnColumn->setEnabled(hasCurrentColumn);
    actionShowLineNumber->setEnabled(hasRows);
    actionShowLineNumber->setChecked(owner->verticalHeader()->isVisible());
    actionAdjustColumnWidthByHeader->setChecked(adjustColumnWidthByHeader);
    actionFillTableWidth->setChecked(fillTableWidth);

    applyActionState(actionAdjustColumnsWidth, QcwTableActionIds::AdjustColumnsWidth, true, hasModels);
    applyActionState(actionAdjustColumnWidthByHeader, QcwTableActionIds::AdjustColumnWidthByHeader, true, hasModels);
    applyActionState(actionFillTableWidth, QcwTableActionIds::FillTableWidth, true, hasModels);
    applyActionState(actionConfigView, QcwTableActionIds::ConfigView, hasMultipleColumns, hasModels);
    applyActionState(actionFilterByColumn, QcwTableActionIds::FilterByColumn, hasCurrentColumn, hasCurrentColumn);
    applyActionState(actionClearFilterOnColumn, QcwTableActionIds::ClearFilterOnColumn, hasCurrentColumn,
                     hasCurrentColumn);
    applyActionState(actionClearAllFilters, QcwTableActionIds::ClearAllFilters, true, hasRows);
    applyActionState(actionGotoLine, QcwTableActionIds::GotoLine, true, hasModels && owner->model()->rowCount() > 1);
    applyActionState(actionShowLineNumber, QcwTableActionIds::ShowLineNumber, true, hasRows);
    applyActionState(actionCopy, QcwTableActionIds::Copy, true, hasSelection);
    applyActionState(actionExportToCsv, QcwTableActionIds::ExportToCSV, true, hasRows);
}

void QcwTableViewPrivate::showContextMenu(const QPoint& position)
{
    updateActionsState();

    const auto current = owner->currentIndex();
    if (current.isValid() && proxyModel)
    {
        const int column = current.column();
        const auto columnName = proxyModel->headerData(column, Qt::Horizontal).toString();
        actionFilterByColumn->setText(QcwTableView::tr("Filter by %1...").arg(columnName));
        actionFilterByColumn->setData(column);
        actionClearFilterOnColumn->setText(QcwTableView::tr("C&lear Filter on %1").arg(columnName));
        actionClearFilterOnColumn->setData(column);
    }

    QMenu* shown = externalMenu ? externalMenu : menu;
    shown->exec(owner->viewport()->mapToGlobal(position));
}

void QcwTableViewPrivate::syncCheckableActions()
{
    actionAdjustColumnWidthByHeader->setChecked(adjustColumnWidthByHeader);
    actionFillTableWidth->setChecked(fillTableWidth);
    actionShowLineNumber->setChecked(owner->verticalHeader()->isVisible());
}

// -----------------------------------------------------------------------------

QcwTableView::QcwTableView(QWidget* parent) :
    QTableView { parent }, impl { new QcwTableViewPrivate { this } }
{
    impl->setupUi();
}

QcwTableView::~QcwTableView()
{
    delete impl;
}

void QcwTableView::setModels(QcwTableModel* source, QcwTableProxyModel* proxy, bool sortable)
{
    if (!source || !proxy)
    {
        qWarning() << "QcwTableView::setModels: source and proxy are required";
        return;
    }

    impl->sourceModel = source;
    impl->proxyModel = proxy;

    proxy->setSourceModel(source);
    proxy->setDynamicSortFilter(true);
    setModel(proxy);
    setSortingEnabled(sortable);

    QObject::disconnect(impl->selectionConnection);
    if (auto* selection = selectionModel())
    {
        impl->selectionConnection = QObject::connect(selection, &QItemSelectionModel::selectionChanged, this, [this]
        {
            impl->updateActionsState();
        });
    }

    impl->updateActionsState();

    if (impl->hasPendingState)
    {
        const auto pendingState = impl->pendingState;
        impl->pendingState.clear();
        impl->hasPendingState = false;
        restoreState(pendingState);
    }
}

QcwTableModel* QcwTableView::sourceModel() const
{
    return impl->sourceModel;
}

QcwTableProxyModel* QcwTableView::proxyModel() const
{
    return impl->proxyModel;
}

QMenu* QcwTableView::contextMenu() const
{
    return impl->externalMenu ? impl->externalMenu : impl->menu;
}

void QcwTableView::setContextMenu(QMenu* menu)
{
    if (menu == impl->externalMenu)
    {
        return;
    }

    // Take the entries this view contributed out of the previous host menu; leaving them there
    // would duplicate the standard actions when the view is moved to another host.
    if (impl->externalMenu)
    {
        for (auto* action : impl->menu->actions())
        {
            impl->externalMenu->removeAction(action);
        }
    }

    impl->externalMenu = menu;
    if (!menu || menu == impl->menu)
    {
        impl->externalMenu = nullptr;
        return;
    }

    // Append after the host's view-specific actions, then keep the view-owned copy intact for a
    // later setContextMenu(nullptr).
    for (auto* action : impl->menu->actions())
    {
        if (!menu->actions().contains(action))
        {
            menu->addAction(action);
        }
    }
}

QAction* QcwTableView::action(const QLatin1String& actionId) const
{
    return impl->actions.value(QString(actionId), nullptr);
}

bool QcwTableView::setActionState(const QLatin1String& actionId, qcw::ActionState state)
{
    if (!impl->actions.contains(QString(actionId)))
    {
        return false;
    }

    impl->actionStates.insert(QString(actionId), state);
    impl->updateActionsState();
    return true;
}

qcw::ActionState QcwTableView::actionState(const QLatin1String& actionId) const
{
    return impl->actionStates.value(QString(actionId), qcw::ActionState::Enabled);
}

void QcwTableView::updateActionStates()
{
    impl->updateActionsState();
}

void QcwTableView::copySelection()
{
    if (!impl->proxyModel || !selectionModel())
    {
        return;
    }

    const auto indexes = selectionModel()->selectedIndexes();
    if (indexes.isEmpty())
    {
        return;
    }

    QMap<int, QModelIndexList> indexesByRow;
    for (const auto& index : indexes)
    {
        indexesByRow[index.row()].append(index);
    }

    std::set<int> rows;
    std::set<int> columns;
    for (auto it = indexesByRow.cbegin(); it != indexesByRow.cend(); ++it)
    {
        if (rows.empty())
        {
            for (const auto& index : it.value())
            {
                columns.insert(index.column());
            }
        }
        else
        {
            std::set<int> rowColumns;
            for (const auto& index : it.value())
            {
                rowColumns.insert(index.column());
            }

            if (rowColumns != columns)
            {
                QMessageBox::information(this, tr("Cannot copy data"),
                                         tr("Copy operation cannot be used with non-aligned multiple selection."));
                return;
            }
        }

        rows.insert(it.key());
    }

    QString text;
    QTextStream stream { &text };

    const int firstColumn = *columns.begin();
    for (const int column : columns)
    {
        if (column > firstColumn)
        {
            stream << '\t';
        }
        stream << impl->proxyModel->headerData(column, Qt::Horizontal).toString();
    }
    stream << '\n';

    for (const int row : rows)
    {
        for (const int column : columns)
        {
            if (column > firstColumn)
            {
                stream << '\t';
            }
            stream << impl->proxyModel->data(impl->proxyModel->index(row, column)).toString();
        }
        stream << '\n';
    }

    stream.flush();
    QApplication::clipboard()->setText(text);
}

void QcwTableView::exportToCsv(const QString& fileName) const
{
    if (!impl->proxyModel)
    {
        return;
    }

    QFile file { fileName };
    if (!file.open(QIODevice::WriteOnly))
    {
        return;
    }

    QTextStream stream { &file };
    const int columnCount = impl->proxyModel->columnCount();
    for (int column = 0; column < columnCount; ++column)
    {
        if (column > 0)
        {
            stream << ',';
        }
        stream << impl->proxyModel->headerData(column, Qt::Horizontal).toString();
    }
    stream << '\n';

    const int rowCount = impl->proxyModel->rowCount();
    for (int row = 0; row < rowCount; ++row)
    {
        for (int column = 0; column < columnCount; ++column)
        {
            if (column > 0)
            {
                stream << ',';
            }
            stream << impl->proxyModel->data(impl->proxyModel->index(row, column)).toString();
        }
        stream << '\n';
    }
}

void QcwTableView::setFillTableWidth(bool fill)
{
    impl->fillTableWidth = fill;
    if (impl->actionFillTableWidth)
    {
        impl->actionFillTableWidth->setChecked(fill);
    }
}

void QcwTableView::adjustColumnsWidth()
{
    auto* model = this->model();
    if (!model)
    {
        return;
    }

    if (!impl->fillTableWidth)
    {
        if (impl->adjustColumnWidthByHeader)
        {
            horizontalHeader()->resizeSections(QHeaderView::ResizeToContents);
            return;
        }

        for (int column = 0; column < model->columnCount(); ++column)
        {
            setColumnWidth(column, calcColumnWidth(horizontalHeader(), model, column));
        }
        return;
    }

    int contentWidth = 0;
    QList<QPair<int, int>> columnWidths;
    for (int column = 0; column < model->columnCount(); ++column)
    {
        const int width = calcColumnWidth(horizontalHeader(), model, column);
        contentWidth += width;
        columnWidths.append({ column, width });
    }

    const int freeSpace = width() - contentWidth;
    if (contentWidth <= 0 || freeSpace <= 0)
    {
        return;
    }

    for (const auto& [column, oldWidth] : columnWidths)
    {
        const int newWidth = oldWidth + qRound(freeSpace * (static_cast<double>(oldWidth) / contentWidth));
        setColumnWidth(column, newWidth);
    }
}

QVariantMap QcwTableView::saveState() const
{
    QVariantMap state;
    if (!impl->sourceModel || !impl->proxyModel)
    {
        return state;
    }

    QStringList columnMetadata;
    for (int column = 0; column < impl->sourceModel->columnCount(); ++column)
    {
        QcwColumnMeta meta;
        meta.visibleColumn = horizontalHeader()->visualIndex(column);
        meta.visible = !isColumnHidden(column);
        meta.name = impl->sourceModel->headerData(column, Qt::Horizontal).toString();
        columnMetadata.append(meta.toString());
    }

    state.insert(QStringLiteral("columnInfo"), columnMetadata);
    state.insert(QStringLiteral("headerState"), QString::fromLatin1(horizontalHeader()->saveState().toBase64()));
    state.insert(QStringLiteral("fillTableWidth"), impl->fillTableWidth);
    state.insert(QStringLiteral("adjustColumnWidthByHeader"), impl->adjustColumnWidthByHeader);
    state.insert(QStringLiteral("showLineNumber"), verticalHeader()->isVisible());

    return state;
}

void QcwTableView::restoreState(const QVariantMap& state)
{
    if (!impl->sourceModel || !impl->proxyModel)
    {
        impl->pendingState = state;
        impl->hasPendingState = true;
        return;
    }

    const auto headerState = state.value(QStringLiteral("headerState")).toString();
    if (!headerState.isEmpty())
    {
        horizontalHeader()->restoreState(QByteArray::fromBase64(headerState.toLatin1()));
    }
    else
    {
        QHash<QString, int> columnIndexes;
        for (int column = 0; column < impl->sourceModel->columnCount(); ++column)
        {
            columnIndexes.insert(impl->sourceModel->headerData(column, Qt::Horizontal).toString(), column);
        }

        const auto columnMetadata = state.value(QStringLiteral("columnInfo")).toStringList();
        for (const auto& serialized : columnMetadata)
        {
            const auto meta = QcwColumnMeta::fromString(serialized);
            if (meta.visibleColumn == -1)
            {
                continue;
            }

            auto it = columnIndexes.find(meta.name);
            if (it == columnIndexes.end())
            {
                continue;
            }

            setColumnHidden(it.value(), !meta.visible);
            const int oldVisualIndex = horizontalHeader()->visualIndex(it.value());
            horizontalHeader()->moveSection(oldVisualIndex, meta.visibleColumn);
            columnIndexes.erase(it);
        }
    }

    if (state.contains(QStringLiteral("fillTableWidth")))
    {
        impl->fillTableWidth = state.value(QStringLiteral("fillTableWidth")).toBool();
    }

    if (state.contains(QStringLiteral("adjustColumnWidthByHeader")))
    {
        impl->adjustColumnWidthByHeader = state.value(QStringLiteral("adjustColumnWidthByHeader")).toBool();
    }

    if (state.contains(QStringLiteral("showLineNumber")))
    {
        verticalHeader()->setVisible(state.value(QStringLiteral("showLineNumber")).toBool());
    }

    impl->syncCheckableActions();
    impl->updateActionsState();
}

void QcwTableView::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange)
    {
        impl->retranslateUi();
    }

    QTableView::changeEvent(event);
}

QT_END_NAMESPACE
