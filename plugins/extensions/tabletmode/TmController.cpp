/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmController.h"
#include "TmIcons.h"
#include "TmSettings.h"
#include "TmSideStrip.h"
#include "TmTheme.h"
#include "TmTopBar.h"

#include <QAction>
#include <QApplication>
#include <QDebug>
#include <QFontInfo>
#include <QScreen>
#include <QDockWidget>
#include <QEvent>
#include <QMainWindow>
#include <QMenuBar>
#include <QPalette>
#include <QStatusBar>
#include <QToolBar>

#include <KisDocument.h>
#include <KisViewManager.h>
#include <kactioncollection.h>
#include <kis_canvas_resource_provider.h>

namespace Tm {

namespace {

const int MARGIN = 8;

// Krita's tool box is never one of "the dockers" the user sees as panels
bool isSkipped(const QDockWidget *d)
{
    return d->objectName() == "ToolBox";
}

// the dockers of Krita's own default workspace, shown if the normal layout came back with none at all
const QStringList DEFAULT_DOCKS = {"ToolBox", "KisLayerBox", "sharedtooldocker", "PresetDocker",
                                   "ColorSelectorNg", "KisBrushHudDocker"};

QList<QToolBar *> ownToolBars(QMainWindow *q)
{
    QList<QToolBar *> out;
    Q_FOREACH (QToolBar *tb, q->findChildren<QToolBar *>()) {
        if (tb->parentWidget() == q) out << tb;
    }
    return out;
}

}

void restoreSafeLayout(QMainWindow *q)
{
    if (!q) return;
    q->menuBar()->setVisible(true);
    const QList<QDockWidget *> all = q->findChildren<QDockWidget *>();
    bool anyShown = false;
    Q_FOREACH (QDockWidget *d, all) {
        if (!isSkipped(d) && !d->isHidden()) anyShown = true;
    }
    if (!anyShown) {
        Q_FOREACH (QDockWidget *d, all) {
            if (DEFAULT_DOCKS.contains(d->objectName())) d->show();
        }
    }
    Q_FOREACH (QDockWidget *d, all) {
        if (d->objectName() == "ToolBox" && d->isHidden()) d->show();
    }
    const QList<QToolBar *> bars = ownToolBars(q);
    bool anyBar = false;
    Q_FOREACH (QToolBar *tb, bars) {
        if (!tb->isHidden()) anyBar = true;
    }
    if (!bars.isEmpty() && !anyBar) {
        Q_FOREACH (QToolBar *tb, bars) {
            if (tb->objectName() == "mainToolBar" || tb->objectName() == "BrushesAndStuff") tb->show();
        }
    }
}

Controller::Controller(KisViewManager *vm, QAction *toggle, QObject *parent)
    : QObject(parent)
    , m_vm(vm)
    , m_toggle(toggle)
{
    connect(&m_timer, &QTimer::timeout, this, &Controller::tick);
}

Controller::~Controller()
{
    destroyWidgets();
}

QMainWindow *Controller::window() const
{
    return m_vm ? m_vm->qtMainWindow() : nullptr;
}

bool Controller::mirrored() const
{
    return settingBool("mirror_ui", false);
}

// ------------------------------------------------------------ on / off

void Controller::enable()
{
    QMainWindow *q = window();
    if (m_active || !q) return;
    reloadTheme();
    reloadSizes();
    clearIcons();
    m_host = q->centralWidget();

    const QList<QToolBar *> toolbars = ownToolBars(q);
    bool anyDock = false;
    Q_FOREACH (QDockWidget *d, q->findChildren<QDockWidget *>()) {
        if (!isSkipped(d) && !d->isHidden()) anyDock = true;
    }
    const bool stripped = q->menuBar()->isHidden() && !anyDock;
    const QString old = setting("normal_state");
    // The window has no menus and no dockers (it was saved while Tablet Mode was on, or Krita's
    // canvas-only mode is on): keep the last normal layout instead of saving this empty one.
    m_saved.state = (stripped && !old.isEmpty()) ? QByteArray::fromBase64(old.toLatin1()) : q->saveState();
    m_saved.statusbar = stripped ? true : !q->statusBar()->isHidden();
    m_saved.toolbars.clear();
    Q_FOREACH (QToolBar *tb, toolbars) {
        if (stripped || !tb->isHidden()) m_saved.toolbars << tb;
    }
    m_saved.window = q->windowState();

    // Keep the normal layout on disk too: if Krita saves its layout while Tablet Mode is on
    // (e.g. on quit), the next start puts this one back (see recoverLayout).
    setSetting("normal_state", QString::fromLatin1(m_saved.state.toBase64()));
    setSettingBool("normal_menubar", true);
    setSettingBool("normal_statusbar", m_saved.statusbar);
    setSettingBool("active", true);

    if (settingBool("fullscreen", true) && !q->isFullScreen()) {
        q->showFullScreen();
    }
    q->menuBar()->hide();
    q->statusBar()->hide();
    Q_FOREACH (const QPointer<QToolBar> &tb, m_saved.toolbars) {
        if (tb) tb->hide();
    }
    Q_FOREACH (QDockWidget *d, q->findChildren<QDockWidget *>()) {
        d->hide();
    }

    build();
    m_host->installEventFilter(this);
    q->installEventFilter(this);
    m_dirty = true;
    m_guarded.clear();
    m_guarded << q->menuBar() << q->statusBar();
    Q_FOREACH (QToolBar *tb, q->findChildren<QToolBar *>(QString(), Qt::FindDirectChildrenOnly)) {
        m_guarded << tb;
    }
    Q_FOREACH (QDockWidget *d, q->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
        m_guarded << d;
    }
    Q_FOREACH (const QPointer<QWidget> &w, m_guarded) {
        if (w) w->installEventFilter(this);
    }
    m_active = true;
    m_hadDoc = false;
    relayout();
    m_timer.start(150);
    tick();
    qInfo().noquote() << QString("TabletMode: on (window %1x%2, top bar %3x%4, strip %5x%6)")
                         .arg(m_host->width()).arg(m_host->height())
                         .arg(m_top->width()).arg(m_top->height()).arg(m_strip->width()).arg(m_strip->height());
    const QFont f = QApplication::font();
    QScreen *scr = q->screen();
    qInfo().noquote() << QString("TabletMode: font pt %1 px %2 (info pt %3 px %4), logical dpi %5, physical dpi %6, "
                                 "ratio %7, screen %8x%9, full screen %10")
                         .arg(f.pointSizeF()).arg(f.pixelSize()).arg(QFontInfo(f).pointSizeF()).arg(QFontInfo(f).pixelSize())
                         .arg(scr ? scr->logicalDotsPerInch() : 0).arg(scr ? scr->physicalDotsPerInch() : 0)
                         .arg(q->devicePixelRatioF()).arg(scr ? scr->size().width() : 0).arg(scr ? scr->size().height() : 0)
                         .arg(q->isFullScreen() ? "yes" : "no");
}

void Controller::disable()
{
    if (!m_active) return;
    m_active = false;
    m_timer.stop();
    Q_FOREACH (const QPointer<QWidget> &w, m_guarded) {
        if (w) w->removeEventFilter(this);
    }
    m_guarded.clear();
    QMainWindow *q = window();
    if (m_host) m_host->removeEventFilter(this);
    if (q) q->removeEventFilter(this);
    destroyWidgets();
    if (!q) return;

    if (q->isFullScreen() && !(m_saved.window & Qt::WindowFullScreen)) {
        q->setWindowState(m_saved.window);        // first: Krita hides its menus in full screen
    }
    q->restoreState(m_saved.state);
    q->menuBar()->setVisible(true);               // a Krita without its menus is never wanted
    q->statusBar()->setVisible(m_saved.statusbar);
    Q_FOREACH (const QPointer<QToolBar> &tb, m_saved.toolbars) {
        if (tb) tb->show();
    }
    restoreSafeLayout(q);
    // Krita puts its menu bar back the way it was when full screen started (hidden by us) a moment
    // after leaving full screen: show it again after that.
    QPointer<QMainWindow> qp(q);
    for (int ms : {300, 1000}) {
        QTimer::singleShot(ms, this, [this, qp] {
            if (!m_active && qp) restoreSafeLayout(qp);
        });
    }
    m_saved = Saved();
    setSettingBool("active", false);
    qInfo().noquote() << QString("TabletMode: off (menu bar %1)").arg(q->menuBar()->isHidden() ? "hidden" : "shown");
}

void Controller::requestExit()
{
    if (m_toggle && m_toggle->isChecked()) {
        m_toggle->setChecked(false);              // the action's toggled() turns the mode off
    } else {
        disable();
    }
}

void Controller::recoverLayout()
{
    QMainWindow *q = window();
    if (!q) return;
    const QString data = setting("normal_state");
    if (!data.isEmpty()) {
        q->restoreState(QByteArray::fromBase64(data.toLatin1()));
    }
    q->statusBar()->setVisible(settingBool("normal_statusbar", true));
    restoreSafeLayout(q);
    setSettingBool("active", false);
}

// ------------------------------------------------------------ building

void Controller::build()
{
    QWidget *h = m_host;
    m_top = new TopBar(h);
    m_strip = new SideStrip(h);

    connect(m_top, &TopBar::exitRequested, this, &Controller::requestExit);
    connect(m_strip, &SideStrip::sizeChanged, this, [this](qreal px) {
        if (m_vm && m_vm->canvasResourceProvider()) m_vm->canvasResourceProvider()->setSize(px);
    });
    connect(m_strip, &SideStrip::opacityChanged, this, [this](qreal op) {
        if (m_vm && m_vm->canvasResourceProvider()) m_vm->canvasResourceProvider()->setOpacity(op);
    });
    auto act = [this](const char *name) {
        if (!m_vm || !m_vm->actionCollection()) return;
        QAction *a = m_vm->actionCollection()->action(QString::fromLatin1(name));
        if (a) a->trigger();
    };
    connect(m_strip, &SideStrip::undoClicked, this, [act] { act("edit_undo"); });
    connect(m_strip, &SideStrip::redoClicked, this, [act] { act("edit_redo"); });

    // Children added to an already-visible window stay hidden until shown explicitly.
    m_top->show();
    m_strip->show();
}

void Controller::destroyWidgets()
{
    for (QWidget *w : {static_cast<QWidget *>(m_top), static_cast<QWidget *>(m_strip)}) {
        if (w) {
            w->hide();
            w->deleteLater();
        }
    }
    m_top = nullptr;
    m_strip = nullptr;
}

void Controller::rebuild()
{
    // Krita's colour scheme changed: everything is built again in the new colours.
    destroyWidgets();
    reloadTheme();
    clearIcons();
    build();
    relayout();
}

// ------------------------------------------------------------ layout

bool Controller::eventFilter(QObject *obj, QEvent *ev)
{
    if (!m_active) return false;
    if (ev->type() == QEvent::Show) {
        Q_FOREACH (const QPointer<QWidget> &w, m_guarded) {
            if (w == obj) {
                m_dirty = true;          // Krita is bringing it back: the next tick decides
                break;
            }
        }
    }
    if (obj == window() && ev->type() == QEvent::Close) {
        // restore the normal layout before Krita saves the window state
        requestExit();
    } else if (obj == m_host && ev->type() == QEvent::Resize) {
        relayout();
    }
    return false;
}

void Controller::relayout()
{
    if (!m_host || !m_top || !m_strip) return;
    const int W = m_host->width();
    const int H = m_host->height();
    const bool mir = mirrored();
    auto X = [W, mir](int x, int w) {
        // Left-handed layout: everything that sits against one side goes to the other.
        return mir ? W - x - w : x;
    };
    m_top->setLayoutDirection(mir ? Qt::RightToLeft : Qt::LeftToRight);
    m_top->setGeometry(6, 6, W - 12, m_top->sizeHint().height());
    const int y0 = m_top->height() + 14;

    const int bottom = H - MARGIN;
    const int avail = bottom - y0;
    const int sh = qMax(int(280 * sizes().scale), qMin(m_strip->preferredHeight(), avail));
    m_strip->fit(sh);
    m_strip->setGeometry(X(MARGIN, m_strip->width()), y0, m_strip->width(), sh);

    m_top->raise();
    m_strip->raise();
}

void Controller::keepClean()
{
    // Krita brings its own menus, toolbars and dockers back (leaving the start page, opening a picture),
    // so hiding them once is not enough. Runs only when one of them is shown.
    m_dirty = false;
    for (int i = m_guarded.size() - 1; i >= 0; --i) {
        QWidget *w = m_guarded[i];
        if (!w) {
            m_guarded.removeAt(i);
            continue;
        }
        QDockWidget *d = qobject_cast<QDockWidget *>(w);
        if (w->isHidden() || (d && d->isFloating())) continue;
        w->hide();
    }
}

void Controller::tick()
{
    if (!m_active) return;
    ++m_ticks;
    if (m_ticks % 20 == 0) {          // Krita's colour scheme was changed: look again
        const QPalette pal = QApplication::palette();
        const QString sig = pal.color(QPalette::Window).name() + pal.color(QPalette::WindowText).name();
        if (!m_palSig.isEmpty() && m_palSig != sig) {
            m_palSig = sig;
            rebuild();
            return;
        }
        m_palSig = sig;
    }
    if (m_dirty) keepClean();
    if (!m_top || !m_strip || !m_vm) return;

    KisDocument *doc = m_vm->document();
    KisCanvasResourceProvider *rp = m_vm->canvasResourceProvider();
    if (doc && rp && !m_strip->size->dragging() && !m_strip->opacity->dragging()) {
        m_strip->sync(rp->size(), rp->opacity());
    }
    m_top->sync(doc, false);
    if (doc && !m_hadDoc && settingBool("fullscreen", true) && window() && !window()->isFullScreen()) {
        window()->showFullScreen();
    }
    if (doc != nullptr && !m_hadDoc) m_fullScreenRetries = 0;
    m_hadDoc = doc != nullptr;
#ifdef Q_OS_ANDROID
    // Android brings its status and navigation bars back when a dialog (e.g. New Image) closes, while Qt
    // still believes the window is full screen: ask again. A few tries only, so a refusal cannot flicker.
    QMainWindow *q = window();
    if (m_ticks % 10 == 0 && q && q->screen() && settingBool("fullscreen", true) && !QApplication::activeModalWidget()) {
        const bool covered = q->height() < q->screen()->size().height() - 4;
        if (covered && m_fullScreenRetries < 3) {
            ++m_fullScreenRetries;
            qInfo().noquote() << QString("TabletMode: full screen again (window %1x%2)").arg(q->width()).arg(q->height());
            q->setWindowState(q->windowState() & ~Qt::WindowFullScreen);
            q->showFullScreen();
        } else if (!covered) {
            m_fullScreenRetries = 0;
        }
    }
#endif
}

}
