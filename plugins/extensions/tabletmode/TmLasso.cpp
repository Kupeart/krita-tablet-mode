/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmLasso.h"
#include "TmController.h"
#include "TmKapi.h"
#include "TmSettings.h"
#include "TmTheme.h"

#include <QApplication>
#include <QEnterEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTabletEvent>
#include <QWindow>

#include <KisView.h>
#include <KoColor.h>
#include <kis_canvas2.h>
#include <kis_painter.h>
#include <kis_pixel_selection.h>
#include <kis_selection_tool_helper.h>
#include <kis_selection.h>
#include <kis_image.h>
#include <kis_default_bounds.h>
#include <QDebug>
#include "TmKapi.h"
#include <kundo2magicstring.h>
#include <klocalizedstring.h>

#include <cmath>

namespace Tm {

namespace {
const QString TOOL = QStringLiteral("KisToolSelectOutline");
const qreal DRAG_PX = 14;       // further than this is a drag, not a tap
const qreal CLOSE_PX = 26;      // a tap this near the first point closes the shape
}

LassoOutline::LassoOutline(Lasso *lasso, QWidget *parent)
    : QWidget(parent)
    , m_lasso(lasso)
{
    setObjectName("tmLassoOutline");
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    hide();
}

void LassoOutline::paintEvent(QPaintEvent *)
{
    QList<QPointF> pts = m_lasso->widgetPoints(m_lasso->points + m_lasso->stroke);
    if (pts.isEmpty() || !m_lasso->canvas) return;
    const QPoint off = mapFromGlobal(m_lasso->canvas->mapToGlobal(QPoint(0, 0)));
    for (QPointF &p : pts) p += QPointF(off);
    QPainterPath path(pts.first());
    for (int i = 1; i < pts.size(); ++i) path.lineTo(pts[i]);
    QPainter qp(this);
    qp.setRenderHint(QPainter::Antialiasing);
    qp.setBrush(Qt::NoBrush);
    qp.setPen(pen(QColor(0, 0, 0, 200), 3));
    qp.drawPath(path);
    qp.setPen(pen(QColor(255, 255, 255), 1.5, Qt::DashLine));
    qp.drawPath(path);
    if (!m_lasso->points.isEmpty()) {           // where to tap to close
        qp.setPen(pen(QColor(0, 0, 0, 200), 3));
        qp.drawEllipse(pts.first(), 9, 9);
        qp.setPen(pen(QColor(255, 255, 255), 1.5));
        qp.drawEllipse(pts.first(), 9, 9);
    }
}

Lasso::Lasso(Controller *ctrl)
    : QObject(ctrl)
    , c(ctrl)
{
    m_follow.setInterval(60);
    connect(&m_follow, &QTimer::timeout, this, &Lasso::followTick);
}

Lasso::~Lasso()
{
    if (m_overlay) m_overlay->deleteLater();
}

QList<QPointF> Lasso::imagePoints(const QList<QPointF> &pts) const
{
    QList<QPointF> out;
    KisView *v = c->view();
    if (!v) return out;
    for (const QPointF &p : pts) out << widgetToImage(v, p);
    return out;
}

QList<QPointF> Lasso::widgetPoints(const QList<QPointF> &pts) const
{
    QList<QPointF> out;
    KisView *v = c->view();
    if (!v) return out;
    for (const QPointF &p : pts) out << imageToWidget(v, p);
    return out;
}

bool Lasso::handle(QObject *obj, QEvent *ev)
{
    if (!settingBool("lasso_taps", true)) return false;
    const QEvent::Type t = ev->type();
    Qt::MouseButton button = Qt::NoButton;
    Qt::KeyboardModifiers mods = Qt::NoModifier;
    QPointF pos;
    if (t == QEvent::TabletPress || t == QEvent::TabletMove || t == QEvent::TabletRelease) {
        QTabletEvent *te = static_cast<QTabletEvent *>(ev);
        button = te->button();
        mods = te->modifiers();
        pos = te->posF();
    } else if (t == QEvent::MouseButtonPress || t == QEvent::MouseMove || t == QEvent::MouseButtonRelease
               || t == QEvent::MouseButtonDblClick) {
        QMouseEvent *me = static_cast<QMouseEvent *>(ev);
        if (me->source() != Qt::MouseEventNotSynthesized) return false;    // fingers keep panning and zooming
        button = me->button();
        mods = me->modifiers();
        pos = me->localPos();
    } else {
        return false;
    }
    const bool press = t == QEvent::TabletPress || t == QEvent::MouseButtonPress || t == QEvent::MouseButtonDblClick;
    QWidget *cv = qobject_cast<QWidget *>(obj);
    if (press) {
        if (c->currentTool() == TOOL && c->active) {
            qWarning() << "TmLasso press:" << ev->type() << "button" << button << "mods" << mods << "pos" << pos
                       << "on" << (obj ? obj->metaObject()->className() : "?") << "size" << (cv ? cv->size() : QSize())
                       << "points so far" << points.size();
        }
        if (button != Qt::LeftButton || mods != Qt::NoModifier || c->currentTool() != TOOL || !c->active || !cv) {
            return false;
        }
        if (canvas != cv) cancel();
        // a pen landing often bounces: a tap right before this press is part of the same stroke
        if (m_tapStarted && points.size() == 1 && m_lastTap.isValid() && m_lastTap.elapsed() < 350) {
            points.clear();
        }
        m_tapStarted = false;
        canvas = cv;
        m_down = pos;
        m_hasDown = true;
        m_far = false;
        stroke = imagePoints({m_down});
        c->canvasPressed();
    } else if (!m_hasDown) {
        return false;
    } else if (t == QEvent::TabletMove || t == QEvent::MouseMove) {
        const QPointF d = pos - m_down;
        if (std::hypot(d.x(), d.y()) > DRAG_PX) m_far = true;
        stroke += imagePoints({pos});
        showOutline();
    } else {
        release(pos);
    }
    ev->accept();
    return true;
}

void Lasso::release(const QPointF &pos)
{
    const QPointF down = m_down;
    m_hasDown = false;
    const QList<QPointF> st = stroke;
    stroke.clear();
    if (m_far) {
        const bool first = points.isEmpty();
        points += st;
        points += imagePoints({pos});
        if (first) {            // one plain drag behaves like the normal lasso
            close();
            return;
        }
    } else {
        if (points.isEmpty() && c->selAssist && c->selAssist->hasSelection()
            && !c->selAssist->insideSelection(canvas, down)) {
            c->deselectWithUndo();          // a tap outside the selection, no shape started: deselect
            showOutline();
            c->lassoChanged();
            return;
        }
        if (points.size() >= 3) {
            const QList<QPointF> w = widgetPoints(points.mid(0, 1));
            if (!w.isEmpty() && std::hypot(pos.x() - w.first().x(), pos.y() - w.first().y()) <= CLOSE_PX) {
                close();
                return;
            }
        }
        m_tapStarted = points.isEmpty();
        points += imagePoints({down});
        m_lastTap.start();
    }
    showOutline();
    c->lassoChanged();
}

void Lasso::cancel()
{
    const bool had = !points.isEmpty();
    points.clear();
    stroke.clear();
    m_hasDown = false;
    hideOutline();
    if (had) c->lassoChanged();
}

void Lasso::closeBeforeToolChange()
{
    if (points.size() >= 3 && c->currentTool() == TOOL) {
        close(true);
    } else if (points.size() >= 3) {
        const QList<QPointF> pts = points;
        points.clear();
        stroke.clear();
        hideOutline();
        selectDirect(pts);
        c->lassoChanged();
    } else {
        cancel();
    }
}

void Lasso::close(bool now)
{
    const QList<QPointF> pts = points;
    points.clear();
    stroke.clear();
    hideOutline();
    QPointer<QWidget> cv = canvas;
    if (!cv || pts.size() < 3) {
        c->lassoChanged();
        return;
    }
    // 12-27: the selection is made here, not by replaying the shape into Krita's lasso as mouse events:
    // right after a pen lift Krita can still be eating mouse events, and then the shape was simply lost
    auto apply = [this, pts] {
        selectDirect(pts);
        c->canvasReleased();
        c->lassoChanged();
    };
    if (now) apply();
    else QTimer::singleShot(0, this, apply);
}

void Lasso::selectDirect(const QList<QPointF> &pts)
{
    // the same as Krita's lasso does when a shape ends, for when that tool is no longer active
    KisView *v = c->view();
    KisCanvas2 *cv = v ? qobject_cast<KisCanvas2 *>(v->canvasBase()) : nullptr;
    if (!cv || pts.size() < 3) return;
    KisImageSP image = c->image();
    if (!image) return;
    // the image's bounds, exactly like Krita's own lasso (a selection without them can grow to the whole canvas)
    KisPixelSelectionSP tmp = new KisPixelSelection(new KisDefaultBounds(image));
    KisPainter painter(tmp);
    painter.setPaintColor(KoColor(Qt::black, tmp->colorSpace()));
    painter.setFillStyle(KisPainter::FillStyleForegroundColor);
    painter.setStrokeStyle(KisPainter::StrokeStyleNone);
    painter.setAntiAliasPolygonFill(true);
    painter.paintPolygon(QVector<QPointF>(pts.begin(), pts.end()));
    const QString mode = setting(QStringLiteral("sel_mode"), QStringLiteral("selection_tool_mode_replace"));
    SelectionAction action = SELECTION_REPLACE;
    if (mode.endsWith(QLatin1String("_add"))) action = SELECTION_ADD;
    else if (mode.endsWith(QLatin1String("_subtract"))) action = SELECTION_SUBTRACT;
    else if (mode.endsWith(QLatin1String("_intersect"))) action = SELECTION_INTERSECT;
    QPainterPath outline(pts.first());
    for (int i = 1; i < pts.size(); ++i) outline.lineTo(pts[i]);
    outline.closeSubpath();
    tmp->setOutlineCache(outline);
    // 12-28 diagnostics: on the tablet the lasso selected the whole canvas
    qWarning() << "TmLasso select: points" << pts.size() << "box" << outline.boundingRect().toRect()
               << "image" << image->bounds() << "got" << tmp->selectedExactRect() << "mode" << mode;
    KisSelectionToolHelper helper(cv, kundo2_i18n("Select by Outline"));
    helper.selectPixelSelection(tmp, action);
}

void Lasso::showOutline()
{
    QWidget *host = c->host;
    if (!host) return;
    if (!m_overlay) m_overlay = new LassoOutline(this, host);
    m_overlay->setGeometry(host->rect());
    m_overlay->show();
    m_overlay->raise();
    m_overlay->update();
    c->raisePanels();
    if (!m_follow.isActive()) m_follow.start();
}

void Lasso::hideOutline()
{
    m_follow.stop();
    if (m_overlay) m_overlay->hide();
}

void Lasso::followTick()
{
    if (!c->active) {
        cancel();
    } else if (c->currentTool() != TOOL) {
        if (points.size() >= 3) closeBeforeToolChange();     // changed some other way: still keep the shape
        else cancel();
    } else if (m_overlay) {
        m_overlay->update();
    }
}

void Lasso::drop()
{
    points.clear();
    stroke.clear();
    m_hasDown = false;
    m_follow.stop();
    if (m_overlay) {
        m_overlay->hide();
        m_overlay->deleteLater();
        m_overlay = nullptr;
    }
}

// ====================================================================== select assist
namespace {
const char *MOVE_TOOL = "KritaTransform/KisToolMove";
bool dragMovesContent(const QString &tool)
{
    // tools whose taps place corners (polygon, Bezier, magnetic) and the wand keep Krita's own behaviour
    return tool == QLatin1String("KisToolSelectOutline") || tool == QLatin1String("KisToolSelectRectangular")
        || tool == QLatin1String("KisToolSelectElliptical");
}
bool tapDeselects(const QString &tool)
{
    return tool == QLatin1String("KisToolSelectRectangular") || tool == QLatin1String("KisToolSelectElliptical");
}
}

SelectAssist::SelectAssist(Controller *ctrl)
    : QObject(ctrl)
    , c(ctrl)
{
}

bool SelectAssist::hasSelection() const
{
    KisImageSP image = c->image();
    KisSelectionSP sel = image ? image->globalSelection() : KisSelectionSP();
    return sel && !sel->selectedExactRect().isEmpty();
}

bool SelectAssist::insideSelection(QObject *canvas, const QPointF &widgetPos) const
{
    Q_UNUSED(canvas);
    KisImageSP image = c->image();
    KisSelectionSP sel = image ? image->globalSelection() : KisSelectionSP();
    if (!sel || !c->lasso) return false;
    const QList<QPointF> p = c->lasso->imagePoints({widgetPos});
    if (p.isEmpty()) return false;
    const QPoint ip = p.first().toPoint();
    return sel->selectedExactRect().contains(ip) && sel->selected(ip.x(), ip.y()) > 127;
}

bool SelectAssist::handle(QObject *obj, QEvent *ev)
{
    const QEvent::Type t = ev->type();
    const bool press = t == QEvent::TabletPress || t == QEvent::MouseButtonPress;
    const bool release = t == QEvent::TabletRelease || t == QEvent::MouseButtonRelease;
    if (!press && !release) return false;
    if (t == QEvent::MouseButtonPress || t == QEvent::MouseButtonRelease) {
        if (static_cast<QMouseEvent *>(ev)->source() != Qt::MouseEventNotSynthesized) return false;
    }
    if (!settingBool(QStringLiteral("sel_assist"), true) || !c->active) return false;
    const QPointF pos = t == QEvent::TabletPress || t == QEvent::TabletRelease
        ? static_cast<QTabletEvent *>(ev)->posF() : static_cast<QMouseEvent *>(ev)->localPos();
    const Qt::MouseButton b = t == QEvent::TabletPress || t == QEvent::TabletRelease
        ? static_cast<QTabletEvent *>(ev)->button() : static_cast<QMouseEvent *>(ev)->button();
    if (press) {
        m_tapCandidate = false;
        const QString tool = c->currentTool();
        if (b != Qt::LeftButton || (c->lasso && c->lasso->pending())) return false;
        if (dragMovesContent(tool) && hasSelection() && insideSelection(obj, pos)) {
            // the Move tool takes this drag: Krita hands the press to the tool that is active now
            qWarning() << "TmSelectAssist: drag inside the selection moves it" << tool << pos;
            m_backTo = tool;
            m_moving = true;
            act(QString::fromLatin1(MOVE_TOOL));
            return false;
        }
        if (tapDeselects(tool) && hasSelection()) {
            m_tapCandidate = true;
            m_down = pos;
            m_downT.start();
        }
        return false;
    }
    // release
    if (m_moving) {
        m_moving = false;
        const QString back = m_backTo;
        QTimer::singleShot(0, this, [this, back] {
            if (c->active && c->currentTool() == QLatin1String(MOVE_TOOL)) act(back);
        });
        return false;
    }
    if (m_tapCandidate) {
        m_tapCandidate = false;
        const QPointF d = pos - m_down;
        if (std::hypot(d.x(), d.y()) < 10 && m_downT.elapsed() < 350 && !insideSelection(obj, pos)) {
            QTimer::singleShot(0, this, [this] { c->deselectWithUndo(); });
        }
    }
    return false;
}

}
