/* BEGIN_COMMON_COPYRIGHT_HEADER
 * (c)LGPL2+
 *
 * LXQt - a lightweight, Qt based, desktop toolset
 * https://lxqt.org
 *
 * Copyright: 2020 LXQt team
 *
 * This program or library is free software; you can redistribute it
 * and/or modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.

 * You should have received a copy of the GNU Lesser General
 * Public License along with this library; if not, write to the
 * Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301 USA
 *
 * END_COMMON_COPYRIGHT_HEADER */

#include "statusnotifierconfiguration.h"
#include "ui_statusnotifierconfiguration.h"
#include <QPushButton>
#include <QComboBox>
#include <QHBoxLayout>
#include <QIcon>

StatusNotifierConfiguration::StatusNotifierConfiguration(PluginSettings *settings, QWidget *parent):
    LXQtPanelPluginConfigDialog(settings, parent),
    ui(new Ui::StatusNotifierConfiguration)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setObjectName(QStringLiteral("StatusNotifierConfigurationWindow"));
    ui->setupUi(this);

    if (QPushButton *closeBtn = ui->buttons->button(QDialogButtonBox::Close))
        closeBtn->setDefault(true);
    connect(ui->buttons, &QDialogButtonBox::clicked, this, &StatusNotifierConfiguration::dialogButtonsAction);

    ui->tableWidget->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    ui->tableWidget->horizontalHeader()->setSectionsClickable(false);
    ui->tableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);

    // Buttons for arranging the items (the panel shows them in this order)
    mMoveUpBtn = new QPushButton(QIcon::fromTheme(QStringLiteral("go-up")), tr("Move Up"), this);
    mMoveDownBtn = new QPushButton(QIcon::fromTheme(QStringLiteral("go-down")), tr("Move Down"), this);
    auto orderLayout = new QHBoxLayout;
    orderLayout->addStretch();
    orderLayout->addWidget(mMoveUpBtn);
    orderLayout->addWidget(mMoveDownBtn);
    ui->verticalLayout_2->addLayout(orderLayout);
    mMoveUpBtn->setEnabled(false);
    mMoveDownBtn->setEnabled(false);
    connect(mMoveUpBtn, &QAbstractButton::clicked, this, [this] { moveCurrentItem(-1); });
    connect(mMoveDownBtn, &QAbstractButton::clicked, this, [this] { moveCurrentItem(1); });
    connect(ui->tableWidget, &QTableWidget::currentCellChanged, this, [this] (int row) {
        mMoveUpBtn->setEnabled(row > 0);
        mMoveDownBtn->setEnabled(row >= 0 && row < ui->tableWidget->rowCount() - 1);
    });

    loadSettings();

    connect(ui->orderCB, &QCheckBox::toggled, this, &StatusNotifierConfiguration::saveSettings);
    connect(ui->attentionSB, &QAbstractSpinBox::editingFinished, this, &StatusNotifierConfiguration::saveSettings);
}

StatusNotifierConfiguration::~StatusNotifierConfiguration()
{
    delete ui;
}

void StatusNotifierConfiguration::loadSettings()
{
    ui->orderCB->setChecked(settings().value(QStringLiteral("reverseOrder"), false).toBool());
    ui->attentionSB->setValue(settings().value(QStringLiteral("attentionPeriod"), 5).toInt());
    mAutoHideList = settings().value(QStringLiteral("autoHideList")).toStringList();
    mHideList = settings().value(QStringLiteral("hideList")).toStringList();
    mItemOrder = settings().value(QStringLiteral("itemOrder")).toStringList();
}

void StatusNotifierConfiguration::saveSettings()
{
    settings().setValue(QStringLiteral("reverseOrder"), ui->orderCB->isChecked());
    settings().setValue(QStringLiteral("attentionPeriod"), ui->attentionSB->value());
    settings().setValue(QStringLiteral("autoHideList"), mAutoHideList);
    settings().setValue(QStringLiteral("hideList"), mHideList);
    settings().setValue(QStringLiteral("itemOrder"), mItemOrder);
}

void StatusNotifierConfiguration::addItems(const QStringList &items)
{
    mItems = items;
    fillTable();
}

void StatusNotifierConfiguration::fillTable()
{
    // ordered items first (as saved), then the rest alphabetically
    QStringList rest = mItems;
    QStringList items;
    for (const auto &item : std::as_const(mItemOrder))
    {
        if (rest.removeAll(item) > 0)
            items << item;
    }
    rest.sort(Qt::CaseInsensitive);
    items << rest;

    const int current = ui->tableWidget->currentRow();
    ui->tableWidget->clearContents();
    ui->tableWidget->setRowCount(items.size());
    ui->tableWidget->setSortingEnabled(false);
    int index = 0;
    for (const auto &item : std::as_const(items))
    {
        // first column
        QTableWidgetItem *widgetItem = new QTableWidgetItem(item);
        widgetItem->setFlags(widgetItem->flags() & ~Qt::ItemIsEditable);
        ui->tableWidget->setItem(index, 0, widgetItem);
        // second column
        QComboBox *cb = new QComboBox();
        cb->addItems(QStringList() << tr("Always show") << tr("Auto-hide") << tr("Always hide"));
        if (mAutoHideList.contains(item))
            cb->setCurrentIndex(1);
        else if (mHideList.contains(item))
            cb->setCurrentIndex(2);
        connect(cb, &QComboBox::currentIndexChanged, this, [this, item] (int indx) {
            if (indx == 0)
            {
                mAutoHideList.removeAll(item);
                mHideList.removeAll(item);
            }
            else if (indx == 1)
            {
                mHideList.removeAll(item);
                if (!mAutoHideList.contains(item))
                    mAutoHideList << item;
            }
            else if (indx == 2)
            {
                mAutoHideList.removeAll(item);
                if (!mHideList.contains(item))
                    mHideList << item;
            }
            saveSettings();
        });
        ui->tableWidget->setCellWidget(index, 1, cb);
        ++ index;
    }
    ui->tableWidget->setCurrentCell(qBound(0, current, items.size() - 1), 0);
}

void StatusNotifierConfiguration::moveCurrentItem(int step)
{
    const int row = ui->tableWidget->currentRow();
    const int target = row + step;
    if (row < 0 || target < 0 || target >= ui->tableWidget->rowCount())
        return;

    QStringList shown;
    for (int i = 0; i < ui->tableWidget->rowCount(); ++i)
    {
        if (QTableWidgetItem *widgetItem = ui->tableWidget->item(i, 0))
            shown << widgetItem->text();
    }
    shown.move(row, target);

    // keep the saved position of items that are not running now
    QStringList order = shown;
    for (const auto &item : std::as_const(mItemOrder))
    {
        if (!order.contains(item))
            order << item;
    }
    mItemOrder = order;
    saveSettings();

    ui->tableWidget->setCurrentCell(target, 0);
    fillTable();
}


void StatusNotifierConfiguration::dialogButtonsAction(QAbstractButton *btn)
{
    LXQtPanelPluginConfigDialog::dialogButtonsAction(btn);
    // also, apply the changes to the visibilities list if the Reset button is clicked
    QDialogButtonBox *box = qobject_cast<QDialogButtonBox*>(btn->parent());
    if (box && box->buttonRole(btn) == QDialogButtonBox::ResetRole)
    {
        fillTable(); // the order may have been reset too
        for (int i = 0; i < ui->tableWidget->rowCount(); ++i)
        {
            if (auto cb = qobject_cast<QComboBox*>(ui->tableWidget->cellWidget(i, 1)))
            {
                if (QTableWidgetItem *widgetItem = ui->tableWidget->item(i, 0))
                {
                    cb->blockSignals(true); // we neither change visibility lists nor save settings here
                    if (mAutoHideList.contains(widgetItem->text()))
                        cb->setCurrentIndex(1);
                    else if (mHideList.contains(widgetItem->text()))
                        cb->setCurrentIndex(2);
                    else
                        cb->setCurrentIndex(0);
                    cb->blockSignals(false);
                }
            }
        }
    }
}
