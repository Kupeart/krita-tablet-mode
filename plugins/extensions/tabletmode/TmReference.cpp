/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmReference.h"

#include <QFileDialog>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPainter>
#include <QTouchEvent>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <cmath>

#include "TmController.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmSettings.h"

namespace Tm {

RefBoard::RefBoard(ReferenceWindow *panel)
    : QWidget(panel)
    , m_panel(panel)
{
    setObjectName("tmRefBoard");
    setAttribute(Qt::WA_AcceptTouchEvents, true);
}

// ---- data
bool RefBoard::add(const QString &path, bool hasPos, qreal x, qreal y, qreal s, bool m, qreal r)
{
    QPixmap pm(path);
    if (pm.isNull()) return false;
    if (qMax(pm.width(), pm.height()) > 2048) pm = pm.scaled(2048, 2048, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    if (s < 0) s = qMin(1.0, 0.9 * qMin(qreal(width()) / pm.width(), qreal(height()) / pm.height()));
    if (!hasPos) {
        const int n = items.size();
        const QPointF cc = toBoard(QPointF(width() / 2.0, height() / 2.0));
        x = cc.x() + 24 * n;
        y = cc.y() + 24 * n;
    }
    RefItem it;
    it.path = path;
    it.pm = pm;
    it.x = x;
    it.y = y;
    it.s = s;
    it.m = m;
    it.r = r;
    items << it;
    sel = items.size() - 1;
    update();
    return true;
}

void RefBoard::save()
{
    QJsonArray a;
    for (const RefItem &it : items)
        a.append(QJsonObject{{"path", it.path}, {"x", it.x}, {"y", it.y}, {"s", it.s}, {"m", it.m}, {"r", it.r}});
    setSetting("ref_items", QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact)));
}

void RefBoard::load()
{
    const QJsonDocument d = QJsonDocument::fromJson(setting("ref_items", "[]").toUtf8());
    for (const QJsonValue &v : d.array()) {
        const QJsonObject o = v.toObject();
        if (!o.contains("path")) continue;
        add(o.value("path").toString(), o.contains("x"), o.value("x").toDouble(), o.value("y").toDouble(),
            o.contains("s") ? o.value("s").toDouble() : -1, o.value("m").toBool(), o.value("r").toDouble());
    }
    sel = -1;
}

// ---- geometry
QPointF RefBoard::toBoard(const QPointF &p) const
{
    return (p - off) / zoom;
}

QPointF RefBoard::local(const RefItem &it, const QPointF &b) const
{
    // a board point in the picture's own (turned) coordinates, centre = 0,0
    QTransform t;
    t.translate(it.x, it.y).rotate(it.r);
    bool ok = false;
    const QTransform inv = t.inverted(&ok);
    return ok ? inv.map(b) : b;
}

int RefBoard::at(const QPointF &pos) const
{
    const QPointF b = toBoard(pos);
    for (int i = items.size() - 1; i >= 0; --i) {
        const RefItem &it = items[i];
        const qreal w = it.pm.width() * it.s, h = it.pm.height() * it.s;
        if (QRectF(-w / 2, -h / 2, w, h).contains(local(it, b))) return i;
    }
    return -1;
}

// the transform box: corners scale, the round knob above turns, the button below flips this picture
QList<QPair<QString, QPointF>> RefBoard::handles(const RefItem &it, qreal *rad) const
{
    const qreal w = it.pm.width() * it.s, h = it.pm.height() * it.s;
    const qreal k = 1.0 / zoom;
    *rad = 13 * k;
    return {{"tl", QPointF(-w / 2, -h / 2)}, {"tr", QPointF(w / 2, -h / 2)}, {"bl", QPointF(-w / 2, h / 2)},
            {"br", QPointF(w / 2, h / 2)}, {"rot", QPointF(0, -h / 2 - 34 * k)}, {"flip", QPointF(0, h / 2 + 30 * k)}};
}

QString RefBoard::handleAt(const RefItem &it, const QPointF &pos) const
{
    const QPointF b = local(it, toBoard(pos));
    qreal rad = 0;
    for (const auto &hc : handles(it, &rad))
        if (std::hypot(b.x() - hc.second.x(), b.y() - hc.second.y()) <= rad * 1.6) return hc.first;
    return QString();
}

void RefBoard::paintEvent(QPaintEvent *)
{
    const Theme &T = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.fillRect(rect(), T.chip);
    if (items.isEmpty()) {
        p.setPen(T.dim);
        p.drawText(rect(), Qt::AlignCenter, "Tap + to add images");
        return;
    }
    p.translate(off);
    p.scale(zoom, zoom);
    for (int i = 0; i < items.size(); ++i) {
        const RefItem &it = items[i];
        QPixmap pm = it.pm;
        if (it.m) pm = pm.transformed(QTransform().scale(-1, 1));
        const qreal w = pm.width() * it.s, h = pm.height() * it.s;
        p.save();
        p.translate(it.x, it.y);
        p.rotate(it.r);
        const QRectF r(-w / 2, -h / 2, w, h);
        p.drawPixmap(r, pm, QRectF(pm.rect()));
        if (i == sel && !picking) {
            const qreal k = 1.0 / zoom;
            p.setPen(pen(T.fill, 2 * k));
            p.setBrush(Qt::NoBrush);
            p.drawRect(r);
            qreal rad = 0;
            const auto hs = handles(it, &rad);
            QPointF rot;
            for (const auto &hc : hs)
                if (hc.first == "rot") rot = hc.second;
            p.drawLine(QPointF(0, -h / 2), rot);
            for (const auto &hc : hs) {
                const QPointF cc = hc.second;
                p.setPen(pen(T.fill, 2 * k));
                p.setBrush(hc.first == "rot" || hc.first == "flip" ? QBrush(T.chip) : QBrush(QColor(255, 255, 255)));
                if (hc.first == "flip") {
                    p.drawRoundedRect(QRectF(cc.x() - rad * 1.5, cc.y() - rad, rad * 3, rad * 2), 5 * k, 5 * k);
                    p.setPen(pen(T.text, 2 * k));
                    p.drawLine(QPointF(cc.x() - rad * 0.8, cc.y()), QPointF(cc.x() + rad * 0.8, cc.y()));
                    p.drawLine(QPointF(cc.x() - rad * 0.8, cc.y()), QPointF(cc.x() - rad * 0.4, cc.y() - rad * 0.4));
                    p.drawLine(QPointF(cc.x() + rad * 0.8, cc.y()), QPointF(cc.x() + rad * 0.4, cc.y() + rad * 0.4));
                } else {
                    p.drawEllipse(cc, rad * 0.7, rad * 0.7);
                }
            }
        }
        p.restore();
    }
}

// ---- pointer
void RefBoard::pick(const QPointF &pos)
{
    const int i = at(pos);
    if (i < 0) return;
    const RefItem &it = items[i];
    const qreal w = it.pm.width() * it.s, h = it.pm.height() * it.s;
    const QPointF b = local(it, toBoard(pos));
    const QRectF r(-w / 2, -h / 2, w, h);
    qreal u = (b.x() - r.left()) / r.width();
    if (it.m) u = 1 - u;
    const QImage img = it.pm.toImage();
    const int x = qBound(0, int(u * img.width()), img.width() - 1);
    const int y = qBound(0, int((b.y() - r.top()) / r.height() * img.height()), img.height() - 1);
    const QColor col = img.pixelColor(x, y);
    setFg(m_panel->c->vm(), col);
    m_panel->c->flash(QString("Picked colour  %1").arg(col.name()));
    m_panel->stopPick();          // one colour is enough: the eyedropper switches itself off
}

void RefBoard::mousePressEvent(QMouseEvent *e)
{
    const QPointF pos(e->pos());
    if (picking) {
        pick(pos);
        return;
    }
    m_drag.clear();
    if (sel >= 0 && sel < items.size()) {
        const RefItem &it = items[sel];
        const QString hd = handleAt(it, pos);
        if (hd == "flip") {
            m_panel->mirrorSelected();
            return;
        }
        if (!hd.isEmpty()) {
            const QPointF b = toBoard(pos);
            const qreal dist = std::hypot(b.x() - it.x, b.y() - it.y);
            m_drag = hd;
            m_dragDist = dist > 0 ? dist : 1.0;
            m_dragS = it.s;
            m_down = true;
            m_press = pos;
            return;
        }
    }
    sel = at(pos);
    if (sel >= 0) {
        items.append(items.takeAt(sel));
        sel = items.size() - 1;
    }
    m_down = true;
    m_press = pos;
    update();
}

void RefBoard::mouseMoveEvent(QMouseEvent *e)
{
    const QPointF pos(e->pos());
    if (picking) {
        pick(pos);
        return;
    }
    if (!m_down) return;
    const QPointF d = pos - m_press;
    m_press = pos;
    if (!m_drag.isEmpty() && sel >= 0 && sel < items.size()) {
        RefItem &it = items[sel];
        const QPointF b = toBoard(pos);
        if (m_drag == "rot") {
            it.r = std::atan2(b.y() - it.y, b.x() - it.x) * 180.0 / M_PI + 90.0;
        } else {
            const qreal dist = std::hypot(b.x() - it.x, b.y() - it.y);
            it.s = qBound(0.02, m_dragS * dist / m_dragDist, 8.0);
        }
        update();
        return;
    }
    if (sel >= 0 && sel < items.size()) {
        items[sel].x += d.x() / zoom;
        items[sel].y += d.y() / zoom;
    } else {
        off += d;
    }
    update();
}

void RefBoard::mouseReleaseEvent(QMouseEvent *)
{
    m_down = false;
    m_drag.clear();
    save();
}

void RefBoard::scaleAt(const QPointF &center, qreal factor, int item)
{
    if (item >= 0 && item < items.size()) {
        items[item].s = qBound(0.02, items[item].s * factor, 8.0);
    } else {
        const qreal z = qBound(0.1, zoom * factor, 8.0);
        factor = z / zoom;
        off = center - (center - off) * factor;
        zoom = z;
    }
    update();
}

void RefBoard::wheelEvent(QWheelEvent *e)
{
    const QPointF pos = e->position();
    scaleAt(pos, std::pow(1.0015, e->angleDelta().y()), at(pos));
    save();
}

bool RefBoard::event(QEvent *ev)
{
    const QEvent::Type t = ev->type();
    if (t == QEvent::TouchBegin || t == QEvent::TouchUpdate || t == QEvent::TouchEnd) {
        const auto pts = static_cast<QTouchEvent *>(ev)->touchPoints();
        if (pts.size() == 2) {
            m_down = false;
            const QPointF a = pts[0].pos(), b = pts[1].pos();
            const qreal dist = std::hypot(a.x() - b.x(), a.y() - b.y());
            const QPointF mid = (a + b) / 2;
            if (!m_pinchOn) {
                m_pinchOn = true;
                m_pinchDist = dist;
                m_pinchItem = at(mid);
            } else if (m_pinchDist > 0) {
                scaleAt(mid, dist / m_pinchDist, m_pinchItem);
                m_pinchDist = dist;
            }
            ev->accept();
            return true;
        }
        if (t == QEvent::TouchEnd && m_pinchOn) {
            m_pinchOn = false;
            save();
        }
    }
    return QWidget::event(ev);        // one finger / pen arrive as mouse events
}

// ====================================================================== corner
RefCorner::RefCorner(ReferenceWindow *target)
    : QWidget(target)
    , m_t(target)
{
    setFixedSize(24, 24);
    setCursor(Qt::SizeFDiagCursor);
}

void RefCorner::mousePressEvent(QMouseEvent *e)
{
    m_down = true;
    m_p = e->globalPos();
    m_s = m_t->size();
}

void RefCorner::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_down) return;
    const QPoint d = e->globalPos() - m_p;
    m_t->resize(qMax(260, m_s.width() + d.x()), qMax(200, m_s.height() + d.y()));
}

void RefCorner::mouseReleaseEvent(QMouseEvent *)
{
    m_down = false;
    m_t->fullH = m_t->height();
    setSetting("ref_size", QString("%1,%2").arg(m_t->width()).arg(m_t->height()));
}

void RefCorner::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setPen(pen(theme().dim, 2));
    for (int i : {8, 14}) p.drawLine(21, i, i, 21);
}

// ====================================================================== the window
ReferenceWindow::ReferenceWindow(Controller *ctrl, QWidget *parent)
    : Panel(parent)
    , c(ctrl)
{
    setObjectName("tmReference");
    const int BTN = sizes().btn;
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(6, 2, 6, 6);
    lay->setSpacing(4);
    grip = new DragArea(this, this);
    connect(grip, &DragArea::moved, this, [this] { c->savePos("ref", this); });
    lay->addWidget(grip);
    auto *head = new QHBoxLayout;
    head->setSpacing(2);
    auto btn = [this, head, BTN](const QString &name, const QString &key, const QString &tip, std::function<void()> fn,
                                 bool checkable = false) {
        auto *b = new IconButton(icon(key), tip, nullptr, QString(), checkable, BTN - 6);
        b->setObjectName(name);
        connect(b, &QToolButton::clicked, this, [fn] { fn(); });
        head->addWidget(b);
        return b;
    };
    btn("tmRefAdd", "plus", "Add images", [this] { addImages(); });
    btn("tmRefMirror", "mirrorimg",
        "Flip everything here together (to flip one picture use the button under its box)", [this] { mirror(); });
    pickBtn = btn("tmRefPick", "eyedrop", "Eyedropper: tap an image to take its colour", [this] { togglePick(); }, true);
    btn("tmRefRemove", "delete", "Remove the selected image", [this] { remove(); });
    btn("tmRefFit", "fit", "Reset the view", [this] { resetView(); });
    head->addStretch(1);
    collapseBtn = btn("tmRefCollapse", "collapse", "Collapse / expand", [this] { toggleCollapse(); });
    btn("tmRefClose", "x", "Close", [this] { c->toggleReference(); });
    lay->addLayout(head);
    board = new RefBoard(this);
    lay->addWidget(board, 1);
    corner = new RefCorner(this);
    int w = 360, h = 320;
    const QStringList sz = setting("ref_size", "360,320").split(',');
    if (sz.size() == 2) {
        bool ok1 = false, ok2 = false;
        const int sw = sz[0].toInt(&ok1), sh = sz[1].toInt(&ok2);
        if (ok1 && ok2) {
            w = sw;
            h = sh;
        }
    }
    fullH = h;
    resize(w, h);
    board->resize(w - 12, h - 70);
    board->load();
    hide();
}

void ReferenceWindow::addImages()
{
    const QStringList paths = QFileDialog::getOpenFileNames(
        c->qwin, "Reference images", QString(), "Images (*.png *.jpg *.jpeg *.webp *.bmp *.gif *.tif *.tiff)");
    for (const QString &p : paths) board->add(p);
    board->save();
}

void ReferenceWindow::mirrorSelected()
{
    if (board->sel >= 0 && board->sel < board->items.size()) {
        RefItem &it = board->items[board->sel];
        it.m = !it.m;
        it.r = -it.r;
        board->update();
        board->save();
    }
}

void ReferenceWindow::mirror()
{
    // flip the whole board: every picture turns over and the places swap left and right
    auto &its = board->items;
    if (its.isEmpty()) return;
    qreal lo = its.first().x, hi = its.first().x;
    for (const RefItem &it : its) {
        lo = qMin(lo, it.x);
        hi = qMax(hi, it.x);
    }
    const qreal mid = (lo + hi) / 2;
    for (RefItem &it : its) {
        it.m = !it.m;
        it.x = 2 * mid - it.x;
        it.r = -it.r;
    }
    board->update();
    board->save();
}

void ReferenceWindow::stopPick()
{
    if (board->picking || pickBtn->isChecked()) {
        board->picking = false;
        pickBtn->setChecked(false);
        board->update();
    }
}

void ReferenceWindow::remove()
{
    if (board->sel >= 0 && board->sel < board->items.size()) {
        board->items.removeAt(board->sel);
        board->sel = -1;
        board->update();
        board->save();
    }
}

void ReferenceWindow::resetView()
{
    board->off = QPointF(0, 0);
    board->zoom = 1.0;
    board->update();
}

void ReferenceWindow::togglePick()
{
    board->picking = pickBtn->isChecked();
    board->update();
}

void ReferenceWindow::toggleCollapse()
{
    if (board->isHidden()) {
        board->show();
        corner->show();
        resize(width(), fullH);
        keepInside(this, pos());         // opened again near the bottom edge: not off the screen
    } else {
        fullH = height();
        board->hide();
        corner->hide();
        resize(width(), sizes().btn + 30);
    }
}

void ReferenceWindow::resizeEvent(QResizeEvent *e)
{
    Panel::resizeEvent(e);
    if (corner) {
        corner->move(width() - 24, height() - 24);
        corner->raise();
    }
}

}
