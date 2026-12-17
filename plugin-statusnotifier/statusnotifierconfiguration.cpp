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
#include <QSignalBlocker>
#include <algorithm>
#include <utility>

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

    loadSettings();

    const auto refreshOrder = [this] {
        addItems(mAvailableItems);
        saveSettings();
    };
    connect(ui->orderCB, &QCheckBox::toggled, this, refreshOrder);
    connect(ui->customOrderCB, &QCheckBox::toggled, this, refreshOrder);
    connect(ui->dragOrderCB, &QCheckBox::toggled, this, &StatusNotifierConfiguration::saveSettings);
    connect(ui->moveUpButton, &QPushButton::clicked, this, [this] { moveItem(-1); });
    connect(ui->moveDownButton, &QPushButton::clicked, this, [this] { moveItem(1); });
    connect(ui->attentionSB, &QAbstractSpinBox::editingFinished, this, &StatusNotifierConfiguration::saveSettings);
}

StatusNotifierConfiguration::~StatusNotifierConfiguration()
{
    delete ui;
}

void StatusNotifierConfiguration::loadSettings()
{
    const QSignalBlocker reverseBlocker(ui->orderCB);
    const QSignalBlocker customBlocker(ui->customOrderCB);
    const QSignalBlocker dragBlocker(ui->dragOrderCB);
    ui->orderCB->setChecked(settings().value(QStringLiteral("reverseOrder"), false).toBool());
    ui->customOrderCB->setChecked(settings().value(QStringLiteral("customOrderEnabled"), false).toBool());
    ui->dragOrderCB->setChecked(settings().value(QStringLiteral("dragOrderEnabled"), true).toBool());
    ui->dragOrderCB->setEnabled(ui->customOrderCB->isChecked());
    mCustomOrder = settings().value(QStringLiteral("customOrder")).toStringList();
    mCustomOrder.removeDuplicates();
    ui->attentionSB->setValue(settings().value(QStringLiteral("attentionPeriod"), 5).toInt());
    mAutoHideList = settings().value(QStringLiteral("autoHideList")).toStringList();
    mHideList = settings().value(QStringLiteral("hideList")).toStringList();
}

void StatusNotifierConfiguration::saveSettings()
{
    settings().setValue(QStringLiteral("reverseOrder"), ui->orderCB->isChecked());
    settings().setValue(QStringLiteral("attentionPeriod"), ui->attentionSB->value());
    settings().setValue(QStringLiteral("autoHideList"), mAutoHideList);
    settings().setValue(QStringLiteral("hideList"), mHideList);
    settings().setValue(QStringLiteral("customOrder"), mCustomOrder);
    settings().setValue(QStringLiteral("customOrderEnabled"), ui->customOrderCB->isChecked());
    settings().setValue(QStringLiteral("dragOrderEnabled"), ui->dragOrderCB->isChecked());
}

void StatusNotifierConfiguration::addItems(const QStringList &items)
{
    mAvailableItems = items;
    mAvailableItems.removeDuplicates();
    for (const auto &item : std::as_const(mAvailableItems))
        if (!mCustomOrder.contains(item))
            mCustomOrder.append(item);

    const bool custom = ui->customOrderCB->isChecked();
    QStringList ordered;
    if (custom)
    {
        for (const auto &item : std::as_const(mCustomOrder))
            if (mAvailableItems.contains(item))
                ordered.append(item);
        if (ui->orderCB->isChecked())
            std::reverse(ordered.begin(), ordered.end());
    }
    else
    {
        ordered = mAvailableItems;
        ordered.sort();
    }

    ui->dragOrderCB->setEnabled(custom);
    ui->moveUpButton->setEnabled(custom);
    ui->moveDownButton->setEnabled(custom);
    ui->tableWidget->setSortingEnabled(false);
    ui->tableWidget->setRowCount(0);
    ui->tableWidget->setRowCount(ordered.size());
    int index = 0;
    for (const auto &item : std::as_const(ordered))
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
    ui->tableWidget->horizontalHeader()->setSortIndicatorShown(false);
    if (!ordered.isEmpty())
        ui->tableWidget->setCurrentCell(0, 0);
}

void StatusNotifierConfiguration::moveItem(int offset)
{
    if (!ui->customOrderCB->isChecked())
        return;
    const int row = ui->tableWidget->currentRow();
    const int target = row + offset;
    if (row < 0 || target < 0 || target >= ui->tableWidget->rowCount())
        return;

    const auto *from = ui->tableWidget->item(row, 0);
    const auto *to = ui->tableWidget->item(target, 0);
    if (!from || !to)
        return;

    const auto a = mCustomOrder.indexOf(from->text());
    const auto b = mCustomOrder.indexOf(to->text());
    if (a < 0 || b < 0)
        return;

    mCustomOrder.swapItemsAt(a, b);
    addItems(mAvailableItems);
    ui->tableWidget->setCurrentCell(target, 0);
    saveSettings();
}

void StatusNotifierConfiguration::dialogButtonsAction(QAbstractButton *btn)
{
    QDialogButtonBox *box = qobject_cast<QDialogButtonBox*>(btn->parent());
    const bool reset = box && box->buttonRole(btn) == QDialogButtonBox::ResetRole;
    LXQtPanelPluginConfigDialog::dialogButtonsAction(btn);
    if (reset)
        addItems(mAvailableItems);
}
