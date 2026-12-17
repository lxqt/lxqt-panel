/* BEGIN_COMMON_COPYRIGHT_HEADER
 * (c)LGPL2+
 *
 * LXQt - a lightweight, Qt based, desktop toolset
 * https://lxqt.org
 *
 * Copyright: 2015 LXQt team
 * Authors:
 *  Balázs Béla <balazsbela[at]gmail.com>
 *  Paulo Lieuthier <paulolieuthier@gmail.com>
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
 *
 * You should have received a copy of the GNU Lesser General
 * Public License along with this library; if not, write to the
 * Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301 USA
 *
 * END_COMMON_COPYRIGHT_HEADER */

#include "statusnotifierwidget.h"
#include "statusnotifierproxy.h"
#include "../panel/pluginsettings.h"
#include "../panel/ilxqtpanelplugin.h"
#include <QVariant>
#include <QApplication>
#include <QMouseEvent>
#include <QCursor>
#include <functional>
#include <algorithm>
#include <utility>

namespace
{
void applyIconOrder(LXQt::GridLayout *grid, const QStringList &order)
{
    // Use the initial registration order as the fallback and retain the
    // show-hidden-items button at the original end of the layout.
    const auto key = [&order](QLayoutItem *item) -> std::pair<qsizetype, qulonglong> {
        auto *button = qobject_cast<StatusNotifierButton *>(item->widget());
        if (!button)
            return {-1, 0};
        const auto rank = order.indexOf(button->title());
        return {rank < 0 ? order.size() : rank,
                button->property("customOrderSerial").toULongLong()};
    };

    QList<QLayoutItem *> sorted;
    for (int i = 0; i < grid->count(); ++i)
        sorted.append(grid->itemAt(i));
    std::stable_sort(sorted.begin(), sorted.end(), [&key](auto *a, auto *b) {
        return key(a) < key(b);
    });
    if (grid->itemsOrder() == LXQt::GridLayout::LastToFirst)
        std::reverse(sorted.begin(), sorted.end());

    for (int i = 0; i < sorted.size(); ++i)
        for (int j = i; j < grid->count(); ++j)
            if (grid->itemAt(j) == sorted.at(i))
            {
                if (i != j)
                    grid->moveItem(j, i);
                break;
            }
}

// Only intercept modified left-button gestures. Normal SNI clicks, wheel
// events and menus continue through the existing StatusNotifierButton.
class IconDragFilter final : public QObject
{
public:
    IconDragFilter(StatusNotifierButton *button, std::function<bool()> enabled,
                   std::function<bool(QPoint)> move, std::function<void()> save)
        : QObject(button), mButton(button), mEnabled(std::move(enabled)),
          mMove(std::move(move)), mSave(std::move(save))
    {
        button->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched != mButton)
            return false;
        switch (event->type())
        {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() != Qt::LeftButton ||
                mouse->modifiers() != Qt::ControlModifier || !mEnabled())
                return false;
            mStart = mouse->globalPosition().toPoint();
            mActive = true;
            mMoved = false;
            mStarted = false;
            mButton->grabMouse(QCursor(Qt::ClosedHandCursor));
            return true;
        }
        case QEvent::MouseMove:
        {
            if (!mActive)
                return false;
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->buttons().testFlag(Qt::LeftButton))
                update(mouse->globalPosition().toPoint());
            else
                finish();
            return true;
        }
        case QEvent::MouseButtonRelease:
        {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (!mActive || mouse->button() != Qt::LeftButton)
                return false;
            update(mouse->globalPosition().toPoint());
            finish();
            return true;
        }
        case QEvent::UngrabMouse:
            if (mActive)
            {
                mActive = false;
                if (mMoved)
                    mSave();
            }
            return false;
        default:
            return false;
        }
    }

private:
    void update(const QPoint &pos)
    {
        if (!mStarted)
            mStarted = (pos - mStart).manhattanLength() >= QApplication::startDragDistance();
        if (mStarted && mEnabled() && mMove(pos))
            mMoved = true;
    }
    void finish()
    {
        mActive = false;
        if (QWidget::mouseGrabber() == mButton)
            mButton->releaseMouse();
        if (mMoved)
            mSave();
    }
    StatusNotifierButton *mButton;
    std::function<bool()> mEnabled;
    std::function<bool(QPoint)> mMove;
    std::function<void()> mSave;
    QPoint mStart;
    bool mActive = false;
    bool mStarted = false;
    bool mMoved = false;
};

QStringList configuredOrder(ILXQtPanelPlugin *plugin)
{
    if (!plugin->settings()->value(QStringLiteral("customOrderEnabled"), false).toBool())
        return {};
    return plugin->settings()->value(QStringLiteral("customOrder")).toStringList();
}
}

StatusNotifierWidget::StatusNotifierWidget(ILXQtPanelPlugin *plugin, QWidget *parent) :
    QWidget(parent),
    mPlugin(plugin),
    mAttentionPeriod(5),
    mForceVisible(false)
{
    setLayout(new LXQt::GridLayout(this));

    // The button that shows all hidden items:
    mShowBtn = new QToolButton(this);
    mShowBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    mShowBtn->setAutoRaise(true);
    mShowBtn->setToolButtonStyle(Qt::ToolButtonTextOnly);
    mShowBtn->setText(QStringLiteral("+"));
    layout()->addWidget(mShowBtn);
    mShowBtn->hide();
    connect(mShowBtn, &QAbstractButton::clicked, this, [this] {
        if (mForceVisible)
            return; // all items are visible; nothing to do
        mShowBtn->hide();
        mHideTimer.stop();
        mForceVisible = true;
        const auto allButtons = findChildren<StatusNotifierButton *>(QString(), Qt::FindDirectChildrenOnly);
        for (const auto &btn : allButtons)
            btn->show();
    });

    settingsChanged();

    // The timer that hides (auto-)hidden items after 2 seconds:
    mHideTimer.setSingleShot(true);
    mHideTimer.setInterval(2000);
    connect(&mHideTimer, &QTimer::timeout, this, [this] {
        mShowBtn->show();
        mForceVisible = false;
        const auto allButtons = findChildren<StatusNotifierButton *>(QString(), Qt::FindDirectChildrenOnly);
        for (const auto &btn : allButtons)
        {
            if (btn->hasAttention()
                || (!mAutoHideList.contains(btn->title())
                     && !mHideList.contains(btn->title())))
            {
                continue;
            }
            btn->hide();
        }
    });

    realign();

    StatusNotifierProxy & proxy = StatusNotifierProxy::registerLifetimeUsage(this);
    connect(&proxy, &StatusNotifierProxy::StatusNotifierItemRegistered,
                    this, &StatusNotifierWidget::itemAdded);
    connect(&proxy, &StatusNotifierProxy::StatusNotifierItemUnregistered,
                    this, &StatusNotifierWidget::itemRemoved);
    for (const auto & service: proxy.RegisteredStatusNotifierItems())
        itemAdded(service);
}

void StatusNotifierWidget::leaveEvent(QEvent * /*event*/)
{
    if (mForceVisible)
        mHideTimer.start();
}

void StatusNotifierWidget::enterEvent(QEnterEvent * /*event*/)
{
    mHideTimer.stop();
}

void StatusNotifierWidget::itemAdded(QString serviceAndPath)
{
    int slash = serviceAndPath.indexOf(QLatin1Char('/'));
    QString serv = serviceAndPath.left(slash);
    QString path = serviceAndPath.mid(slash);
    StatusNotifierButton *button = new StatusNotifierButton(serv, path, mPlugin, this);
    static qulonglong registrationSerial = 0;
    button->setProperty("customOrderSerial", QVariant::fromValue(++registrationSerial));

    mServices.insert(serviceAndPath, button);
    layout()->addWidget(button);
    button->show();

    new IconDragFilter(button, [this, button] {
        auto *settings = mPlugin->settings();
        if (!settings->value(QStringLiteral("customOrderEnabled"), false).toBool() ||
            !settings->value(QStringLiteral("dragOrderEnabled"), true).toBool() ||
            button->title().isEmpty() || mItemTitles.count(button->title()) != 1)
            return false;
        // Avoid competing with the configuration dialog's cached settings.
        for (auto *window : QApplication::topLevelWidgets())
            if (window->isVisible() && window->objectName() == QStringLiteral("StatusNotifierConfigurationWindow"))
                return false;
        return true;
    }, [this, button](const QPoint &pos) {
        auto *grid = static_cast<LXQt::GridLayout *>(layout());
        int from = -1, to = -1;
        for (int i = 0; i < grid->count(); ++i)
        {
            auto *other = qobject_cast<StatusNotifierButton *>(grid->itemAt(i)->widget());
            if (!other)
                continue;
            if (other == button)
                from = i;
            else if (other->isVisible() && !other->title().isEmpty() &&
                     mItemTitles.count(other->title()) == 1 &&
                     other->rect().contains(other->mapFromGlobal(pos)))
                to = i;
        }
        if (from < 0 || to < 0 || from == to)
            return false;
        grid->moveItem(from, to);
        grid->activate();
        return true;
    }, [this] {
        auto *settings = mPlugin->settings();
        QStringList order = itemTitles();
        // Retain saved positions as far as possible for currently absent items.
        const QStringList previous = settings->value(QStringLiteral("customOrder")).toStringList();
        for (const auto &name : previous)
            if (!order.contains(name))
                order.append(name);
        settings->setValue(QStringLiteral("customOrder"), order);
        settings->sync();
    });

    // show/hide the added item appropriately and show mShowBtn if needed
    connect(button, &StatusNotifierButton::titleFound, this, [this, button] (const QString &title) {
        mItemTitles << title;
        applyIconOrder(static_cast<LXQt::GridLayout *>(layout()), configuredOrder(mPlugin));
        if (mAutoHideList.contains(title))
        {
            if (!mForceVisible)
                mShowBtn->show();
            button->setAutoHide(true, mAttentionPeriod, mForceVisible);
        }
        else if (mHideList.contains(title))
        {
            button->setAutoHide(false);
            if (!mForceVisible)
            {
                mShowBtn->show();
                button->hide();
            }
        }
    });
    // show/hide mShowBtn if needed whenever an item gets or loses attention
    connect(button, &StatusNotifierButton::attentionChanged, mShowBtn, [this, button] {
        if (button->hasAttention())
        {
            if (mShowBtn->isVisible() || mForceVisible)
            {
                const auto allButtons = findChildren<StatusNotifierButton *>(QString(), Qt::FindDirectChildrenOnly);
                for (const auto &btn : allButtons)
                {
                    if (!btn->isVisible()
                        // or shown only because mShowBtn was clicked
                        || (mForceVisible && !btn->hasAttention()
                            && (mAutoHideList.contains(btn->title())
                                || mHideList.contains(btn->title()))))
                    {
                        return;
                    }
                }
                // there is no item in the hiding list and all auto-hiding items have attention;
                // so, mShowBtn has no job
                mHideTimer.stop();
                mForceVisible = false;
                mShowBtn->hide();
            }
        }
        else // the auto-hiding item lost attention
        {
            if (!mForceVisible)
                mShowBtn->show();
        }
    });
}

void StatusNotifierWidget::itemRemoved(const QString &serviceAndPath)
{
    StatusNotifierButton *button = mServices.value(serviceAndPath, nullptr);
    if (button)
    {
        mItemTitles.removeOne(button->title());
        if (mShowBtn->isVisible() || mForceVisible)
        { // hide mShowBtn if no (auto-)hidden item remains
            bool showBtn = false;
            for (const auto &name : std::as_const(mItemTitles))
            {
                if (mAutoHideList.contains(name) || mHideList.contains(name))
                {
                    showBtn = true;
                    break;
                }
            }
            if (!showBtn)
            {
                mHideTimer.stop();
                mForceVisible = false;
                mShowBtn->hide();
            }
        }
        button->deleteLater();
        layout()->removeWidget(button);
        mServices.remove(serviceAndPath);
    }
}

void StatusNotifierWidget::settingsChanged()
{
    LXQt::GridLayout *layout = qobject_cast<LXQt::GridLayout*>(this->layout());
    if (mPlugin->settings()->value(QStringLiteral("reverseOrder"), false).toBool())
    {
        layout->setItemsOrder(LXQt::GridLayout::ItemsOrder::LastToFirst);
    }
    else
    {
        layout->setItemsOrder(LXQt::GridLayout::ItemsOrder::FirstToLast);
    }

    applyIconOrder(layout, configuredOrder(mPlugin));

    mAttentionPeriod = mPlugin->settings()->value(QStringLiteral("attentionPeriod"), 5).toInt();
    mAutoHideList = mPlugin->settings()->value(QStringLiteral("autoHideList")).toStringList();
    mHideList = mPlugin->settings()->value(QStringLiteral("hideList")).toStringList();

    // show/hide items as well as showBtn appropriately
    const auto allButtons = findChildren<StatusNotifierButton *>(QString(), Qt::FindDirectChildrenOnly);
    bool showBtn = false;
    for (const auto &btn : allButtons)
    {
        if (mAutoHideList.contains(btn->title()))
        {
            btn->setAutoHide(true, mAttentionPeriod);
            if (!btn->isVisible()
                // or shown only because mShowBtn was clicked
                || !btn->hasAttention())
            {
                showBtn = true;
            }
        }
        else if (mHideList.contains(btn->title()))
        {
            showBtn = true;
            btn->setAutoHide(false);
            btn->hide();
        }
        else
        {
            btn->setAutoHide(false);
            btn->show(); // may have been in mHideList before
        }
    }
    if (!showBtn)
    {
        mHideTimer.stop();
        mForceVisible = false;
        mShowBtn->hide();
    }
    else if (!mForceVisible)
        mShowBtn->show();
}

void StatusNotifierWidget::realign()
{
    LXQt::GridLayout *layout = qobject_cast<LXQt::GridLayout*>(this->layout());
    layout->setEnabled(false);

    ILXQtPanel *panel = mPlugin->panel();
    if (panel->isHorizontal())
    {
        layout->setRowCount(panel->lineCount());
        layout->setColumnCount(0);
    }
    else
    {
        layout->setColumnCount(panel->lineCount());
        layout->setRowCount(0);
    }

    layout->setEnabled(true);
}

QStringList StatusNotifierWidget::itemTitles() const
{
    QStringList names;
    const auto *grid = static_cast<const LXQt::GridLayout *>(layout());
    for (int i = 0; i < grid->count(); ++i)
        if (auto *button = qobject_cast<StatusNotifierButton *>(grid->itemAt(i)->widget()))
            if (mItemTitles.contains(button->title()))
                names.append(button->title());
    if (grid->itemsOrder() == LXQt::GridLayout::LastToFirst)
        std::reverse(names.begin(), names.end());
    names.removeDuplicates();
    return names;
}
