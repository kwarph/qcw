// SPDX-FileCopyrightText: 2026 Cheng Lei <kwarph@users.noreply.github.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "QcwViewConfigureDialog.h"

#include "QcwFixedRowHeightItemDelegate.h"
#include "QcwOverlayScrollBarUtils.h"

#include <QAbstractItemView>
#include <QDialogButtonBox>
#include <QFont>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QListWidget>
#include <QMap>
#include <QPushButton>
#include <QSizePolicy>
#include <QSpacerItem>
#include <QVBoxLayout>

#include <utility>

QT_BEGIN_NAMESPACE

namespace
{

/// Swaps the visible content of two list items while keeping their widgets alive.
void swapData(QListWidgetItem* left, QListWidgetItem* right)
{
    const auto leftText = left->text();
    const auto leftCheckState = left->checkState();
    const auto leftColumn = left->data(Qt::UserRole + 1).toInt();

    left->setText(right->text());
    left->setCheckState(right->checkState());
    left->setData(Qt::UserRole + 1, right->data(Qt::UserRole + 1).toInt());

    right->setText(leftText);
    right->setCheckState(leftCheckState);
    right->setData(Qt::UserRole + 1, leftColumn);
}

} // namespace

QcwViewConfigureDialog::QcwViewConfigureDialog(const QString& viewName,
                                               QAbstractItemView* view,
                                               QHeaderView* headerView,
                                               QWidget* parent) :
    QDialog { parent }
{
    auto* mainLayout = new QVBoxLayout { this };
    mainLayout->setObjectName(QStringLiteral("mainLayout"));
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    auto* headerLayout = new QVBoxLayout;
    headerLayout->setContentsMargins(9, 9, 9, 9);
    headerLayout->setSpacing(6);

    auto* headerLabel = new QLabel { this };
    headerLabel->setObjectName(QStringLiteral("headerLabel"));
    QFont headerFont;
    headerFont.setBold(true);
    headerLabel->setFont(headerFont);
    headerLabel->setText(tr("Configure the view '%1'").arg(viewName));
    headerLayout->addWidget(headerLabel);

    auto* descriptionLabel = new QLabel { this };
    descriptionLabel->setObjectName(QStringLiteral("descLabel"));
    descriptionLabel->setWordWrap(true);
    descriptionLabel->setText(tr("To show/hide or rearrange the columns."));
    headerLayout->addWidget(descriptionLabel);

    mainLayout->addLayout(headerLayout);

    auto* line = new QFrame { this };
    line->setObjectName(QStringLiteral("line"));
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    mainLayout->addWidget(line);

    auto* columnsLayout = new QHBoxLayout { this };
    columnsLayout->setContentsMargins(9, 9, 9, 9);
    columnsLayout->setSpacing(9);

    auto* columnView = new QListWidget { this };
    columnView->setObjectName(QStringLiteral("listViewCols"));
    columnView->setAlternatingRowColors(true);
    columnView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    columnView->setDragDropMode(QAbstractItemView::InternalMove);
    columnView->setItemDelegate(new QcwFixedRowHeightItemDelegate { columnView });
    attachOverlayScrollBar(columnView, this);
    columnsLayout->addWidget(columnView);

    auto* buttonsLayout = new QVBoxLayout;
    buttonsLayout->setObjectName(QStringLiteral("vLayoutButtons"));

    auto* buttonUp = new QPushButton { tr("Move &Up"), this };
    buttonsLayout->addWidget(buttonUp);

    auto* buttonDown = new QPushButton { tr("Move &Down"), this };
    buttonsLayout->addWidget(buttonDown);

    buttonsLayout->addItem(new QSpacerItem { 20, 20, QSizePolicy::Minimum, QSizePolicy::Fixed });

    auto* buttonCheck = new QPushButton { tr("&Check All"), this };
    buttonsLayout->addWidget(buttonCheck);

    auto* buttonUncheck = new QPushButton { tr("&Uncheck All"), this };
    buttonsLayout->addWidget(buttonUncheck);

    buttonsLayout->addItem(new QSpacerItem { 20, 18, QSizePolicy::Minimum, QSizePolicy::Expanding });
    columnsLayout->addLayout(buttonsLayout);
    mainLayout->addLayout(columnsLayout);

    auto* buttonBox = new QDialogButtonBox { this };
    buttonBox->setOrientation(Qt::Horizontal);
    buttonBox->setStandardButtons(QDialogButtonBox::Close | QDialogButtonBox::Apply);
    buttonBox->setContentsMargins(9, 9, 9, 9);
    mainLayout->addWidget(buttonBox);

    auto* applyButton = buttonBox->button(QDialogButtonBox::Apply);

    resize(400, 450);
    setWindowTitle(tr("Configure View"));

    const auto* model = view ? view->model() : nullptr;
    if (!model || !headerView)
    {
        return;
    }

    QMap<int, QListWidgetItem*> items;
    for (int column = 0; column < model->columnCount(); ++column)
    {
        const auto name = model->headerData(column, Qt::Horizontal).toString();

        auto* item = new QListWidgetItem { name };
        item->setData(Qt::EditRole, name);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(headerView->isSectionHidden(column) ? Qt::Unchecked : Qt::Checked);
        item->setData(Qt::UserRole + 1, column);
        items.insert(headerView->visualIndex(column), item);
    }

    for (auto* item : std::as_const(items))
    {
        columnView->addItem(item);
    }

    connect(columnView, &QListWidget::itemDoubleClicked, [](QListWidgetItem* item)
    {
        if (item)
        {
            item->setCheckState(item->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
        }
    });

    connect(buttonCheck, &QPushButton::clicked, columnView, [columnView](bool)
    {
        for (int row = 0; row < columnView->count(); ++row)
        {
            columnView->item(row)->setCheckState(Qt::Checked);
        }
    });

    connect(buttonUncheck, &QPushButton::clicked, columnView, [columnView](bool)
    {
        for (int row = 0; row < columnView->count(); ++row)
        {
            columnView->item(row)->setCheckState(Qt::Unchecked);
        }
    });

    connect(buttonUp, &QPushButton::clicked, columnView, [columnView](bool)
    {
        auto* currentItem = columnView->currentItem();
        const int row = currentItem ? columnView->row(currentItem) : -1;
        if (row <= 0)
        {
            return;
        }

        auto* destination = columnView->item(row - 1);
        if (destination)
        {
            swapData(currentItem, destination);
            columnView->setCurrentItem(destination);
        }

        columnView->setFocus();
    });

    connect(buttonDown, &QPushButton::clicked, columnView, [columnView](bool)
    {
        auto* currentItem = columnView->currentItem();
        const int row = currentItem ? columnView->row(currentItem) : -1;
        if (row < 0 || row >= columnView->count() - 1)
        {
            return;
        }

        auto* destination = columnView->item(row + 1);
        if (destination)
        {
            swapData(currentItem, destination);
            columnView->setCurrentItem(destination);
        }

        columnView->setFocus();
    });

    connect(applyButton, &QPushButton::clicked, headerView, [columnView, headerView](bool)
    {
        for (int row = 0; row < columnView->count(); ++row)
        {
            const auto* item = columnView->item(row);
            const int column = item->data(Qt::UserRole + 1).toInt();
            const int visualColumn = headerView->visualIndex(column);
            if (visualColumn != row)
            {
                headerView->moveSection(visualColumn, row);
            }

            headerView->setSectionHidden(column, item->checkState() == Qt::Unchecked);
        }
    });

    connect(columnView->selectionModel(), &QItemSelectionModel::currentChanged, columnView,
            [buttonUp, buttonDown, columnView](const QModelIndex& current, const QModelIndex&)
    {
        const bool hasCurrent = current.isValid();
        buttonUp->setEnabled(hasCurrent && current.row() > 0);
        buttonDown->setEnabled(hasCurrent && current.row() < columnView->count() - 1);
    });

    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    buttonUp->setEnabled(false);
    buttonDown->setEnabled(false);
}

QT_END_NAMESPACE
