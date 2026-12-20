/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_CONTROLLER_H
#define TM_CONTROLLER_H

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QTimer>

class QAction;
class QMainWindow;
class QToolBar;
class QWidget;
class KisViewManager;

namespace Tm {

class TopBar;
class SideStrip;

/// Never leave Krita without menus, tools and dockers outside Tablet Mode.
void restoreSafeLayout(QMainWindow *q);

/// Tablet Mode for one Krita window (port of mode.TabletMode): saves the normal layout, hides menus /
/// toolbars / dockers, shows the tablet overlays, keeps them in sync with Krita, and restores the exact
/// layout when turned off.
class Controller : public QObject
{
    Q_OBJECT
public:
    Controller(KisViewManager *vm, QAction *toggle, QObject *parent = nullptr);
    ~Controller() override;

    bool isActive() const { return m_active; }
    void enable();
    void disable();
    void requestExit();
    void relayout();

    /// Krita saved its layout while Tablet Mode was on (crash or quit): put the normal layout back.
    void recoverLayout();

    QMainWindow *window() const;

protected:
    bool eventFilter(QObject *obj, QEvent *ev) override;

private:
    void build();
    void destroyWidgets();
    void rebuild();
    void keepClean();
    void tick();
    bool mirrored() const;

    QPointer<KisViewManager> m_vm;
    QPointer<QAction> m_toggle;
    QPointer<QWidget> m_host;
    bool m_active = false;
    bool m_dirty = false;
    bool m_hadDoc = false;
    int m_ticks = 0;
    int m_fullScreenRetries = 0;
    QString m_palSig;
    QTimer m_timer;

    struct Saved {
        QByteArray state;
        bool statusbar = true;
        QList<QPointer<QToolBar>> toolbars;
        Qt::WindowStates window;
    } m_saved;
    QList<QPointer<QWidget>> m_guarded;

    QPointer<TopBar> m_top;
    QPointer<SideStrip> m_strip;
};

}

#endif
