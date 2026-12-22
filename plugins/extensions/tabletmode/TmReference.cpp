/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmReference.h"

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QImageReader>
#include <QMenu>
#include <QTimer>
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

#include <KoFileDialog.h>
#include <kis_annotation.h>
#include <kis_image.h>

#include "TmController.h"
#include "TmIcons.h"
#include "TmKapi.h"
#include "TmSettings.h"
#include "TmWebRefs.h"

namespace Tm {

RefBoard::RefBoard(ReferenceWindow *panel)
    : QWidget(panel)
    , m_panel(panel)
{
    setObjectName("tmRefBoard");
    setAttribute(Qt::WA_AcceptTouchEvents, true);
}

// ---- data
static const QString ANNOTATION = QStringLiteral("tabletmode-references");
static const quint32 MAGIC = 0x544d5246;        // "TMRF"
static const int MAX_SIDE = 2048;

static QImage decode(const QByteArray &bytes, QByteArray *format = nullptr)
{
    QBuffer buf(const_cast<QByteArray *>(&bytes));
    buf.open(QIODevice::ReadOnly);
    QImageReader r(&buf);
    r.setAutoTransform(true);
    if (format) *format = r.format().toLower();
    return r.read();
}

/// the picture as it will be kept: PNG / JPEG of at most 2048 px (kept unchanged when it already is one)
static bool prepare(QByteArray &bytes, QImage &img)
{
    QByteArray fmt;
    img = decode(bytes, &fmt);
    if (img.isNull()) return false;
    const bool small = qMax(img.width(), img.height()) <= MAX_SIDE;
    if (small && (fmt == "png" || fmt == "jpeg" || fmt == "jpg")) return true;
    if (!small) img = img.scaled(MAX_SIDE, MAX_SIDE, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    const bool alpha = img.hasAlphaChannel();
    if (!img.save(&buf, alpha ? "PNG" : "JPG", alpha ? -1 : 92)) return false;
    bytes = out;
    return true;
}

bool RefBoard::add(const QString &path)
{
    QFile f(path);                     // Qt reads content:// addresses on Android too
    if (!f.open(QIODevice::ReadOnly)) return false;
    return addData(f.readAll());
}

bool RefBoard::addData(QByteArray bytes, const QString &src, const QString &url, bool hasPos, qreal x, qreal y,
                       qreal s, bool m, qreal r)
{
    QImage img;
    if (!prepare(bytes, img)) return false;
    const QPixmap pm = QPixmap::fromImage(img);
    if (s < 0) s = qMin(1.0, 0.9 * qMin(qreal(width()) / pm.width(), qreal(height()) / pm.height()) / zoom);
    if (!hasPos) {
        const int n = items.size();
        const QPointF cc = toBoard(QPointF(width() / 2.0, height() / 2.0));
        x = cc.x() + 24 * n;
        y = cc.y() + 24 * n;
    }
    RefItem it;
    it.data = bytes;
    it.src = src;
    it.url = url;
    it.pm = pm;
    it.x = x;
    it.y = y;
    it.s = s;
    it.m = m;
    it.r = r;
    items << it;
    sel = items.size() - 1;
    ++gen;
    update();
    return true;
}

void RefBoard::arrange(int from)
{
    const int n = items.size() - from;
    if (n <= 0) return;
    QRectF vr(toBoard(QPointF(0, 0)), toBoard(QPointF(width(), height())));
    if (vr.width() < 10 || vr.height() < 10) vr = QRectF(0, 0, 340, 250);
    const int cols = qBound(1, int(std::lround(std::sqrt(n * vr.width() / vr.height()))), n);
    const int rows = (n + cols - 1) / cols;
    const qreal cw = vr.width() / cols, ch = vr.height() / rows;
    for (int k = 0; k < n; ++k) {
        RefItem &it = items[from + k];
        const int col = k % cols, row = k / cols;
        it.s = qMax(0.02, qMin(cw * 0.92 / it.pm.width(), ch * 0.92 / it.pm.height()));
        it.x = vr.left() + cw * (col + 0.5);
        it.y = vr.top() + ch * (row + 0.5);
        it.r = 0;
    }
    sel = -1;
    update();
}

QString RefBoard::itemsJson() const
{
    QJsonArray a;
    for (const RefItem &it : items)
        a.append(QJsonObject{{"x", it.x}, {"y", it.y}, {"s", it.s}, {"m", it.m}, {"r", it.r}, {"src", it.src},
                             {"url", it.url}});
    return QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact));
}

void RefBoard::save()
{
    m_panel->storeInImage();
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
        p.drawText(rect().adjusted(12, 0, -12, 0), Qt::AlignCenter | Qt::TextWordWrap,
                   m_panel->c->image() ? QStringLiteral("Tap + to add images")
                                       : QStringLiteral("Open a picture: its references are kept inside it"));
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
    addBtn = btn("tmRefAdd", "plus", "Add images (from the device or the web)", [this] { addImages(); });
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
    hide();
    // the board belongs to the open picture: follow the active one, and take in pictures applied in the browser
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] {
        syncImage();
        if (++m_ticks % 4 == 0) importWeb();
    });
    timer->start(500);
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState st) {
        if (st == Qt::ApplicationActive) QTimer::singleShot(400, this, [this] { importWeb(); });
    });
    syncImage();
}

// ---- the board inside the picture
void ReferenceWindow::storeInImage()
{
    KisImageSP im = m_img;
    if (!im) return;
    const QString json = board->itemsJson();
    if (json == m_lastJson && board->gen == m_lastGen) return;      // only the view moved: the picture is unchanged
    m_lastJson = json;
    m_lastGen = board->gen;
    if (board->items.isEmpty()) {
        if (im->annotation(ANNOTATION)) im->removeAnnotation(ANNOTATION);
        return;
    }
    const QJsonObject head{{"v", 1}, {"zoom", board->zoom}, {"ox", board->off.x()}, {"oy", board->off.y()},
                           {"items", QJsonDocument::fromJson(json.toUtf8()).array()}};
    QByteArray blob;
    QDataStream ds(&blob, QIODevice::WriteOnly);
    ds.setVersion(QDataStream::Qt_5_12);
    ds << MAGIC << quint32(1) << QJsonDocument(head).toJson(QJsonDocument::Compact) << quint32(board->items.size());
    for (const RefItem &it : board->items) ds << it.data;
    im->addAnnotation(KisAnnotationSP(new KisAnnotation(ANNOTATION, QStringLiteral("Tablet Mode reference images"),
                                                        blob)));
}

void ReferenceWindow::syncImage()
{
    KisImageSP cur = c->image();
    if (cur.data() == m_imgRaw && (!cur || m_img.isValid())) return;
    stopPick();
    m_img = cur;
    m_imgRaw = cur.data();
    board->items.clear();
    board->sel = -1;
    board->off = QPointF(0, 0);
    board->zoom = 1.0;
    KisAnnotationSP a = cur ? cur->annotation(ANNOTATION) : KisAnnotationSP();
    if (a) {
        QByteArray blob = a->annotation();
        QDataStream ds(&blob, QIODevice::ReadOnly);
        ds.setVersion(QDataStream::Qt_5_12);
        quint32 magic = 0, version = 0, n = 0;
        QByteArray json;
        ds >> magic >> version >> json >> n;
        if (magic == MAGIC && version == 1) {
            const QJsonObject head = QJsonDocument::fromJson(json).object();
            const QJsonArray its = head.value("items").toArray();
            board->zoom = head.value("zoom").toDouble(1.0);
            board->off = QPointF(head.value("ox").toDouble(), head.value("oy").toDouble());
            for (quint32 i = 0; i < n && ds.status() == QDataStream::Ok; ++i) {
                QByteArray data;
                ds >> data;
                const QJsonObject o = its.at(int(i)).toObject();
                board->addData(data, o.value("src").toString(), o.value("url").toString(), true,
                               o.value("x").toDouble(), o.value("y").toDouble(), o.value("s").toDouble(1.0),
                               o.value("m").toBool(), o.value("r").toDouble());
            }
        }
    }
    board->sel = -1;
    m_lastJson = board->itemsJson();
    m_lastGen = board->gen;
    board->update();
}

bool ReferenceWindow::importWeb()
{
    const QString dir = WebRefs::dir();
    if (dir.isEmpty()) return false;
    QFile f(QDir(dir).filePath(QStringLiteral("applied.json")));
    if (!f.exists()) return false;
    syncImage();
    if (!m_img.isValid()) {                 // nowhere to keep them yet: they wait for a picture
        if (!m_waitNoted) c->flash(QStringLiteral("Open a picture to add the collected references to it"));
        m_waitNoted = true;
        return false;
    }
    m_waitNoted = false;
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QJsonArray a = QJsonDocument::fromJson(f.readAll()).array();
    f.close();
    f.remove();
    const int from = board->items.size();
    for (const QJsonValue &v : a) {
        const QJsonObject o = v.toObject();
        QFile img(o.value("file").toString());
        if (!img.open(QIODevice::ReadOnly)) continue;
        const QByteArray bytes = img.readAll();
        img.close();
        img.remove();
        const QString page = o.value("page").toString();
        const QString url = o.value("image").toString().isEmpty() ? o.value("url").toString()
                                                                    : o.value("image").toString();
        board->addData(bytes, page.isEmpty() ? url : page, url);
    }
    const int added = board->items.size() - from;
    if (added <= 0) return false;
    if (isHidden()) c->toggleReference();
    board->arrange(from);
    storeInImage();
    c->flash(added == 1 ? QStringLiteral("Added 1 reference") : QStringLiteral("Added %1 references").arg(added));
    return true;
}

QString ReferenceWindow::state() const
{
    QJsonArray a;
    for (const RefItem &it : board->items) {
        const QPointF tl = board->off + QPointF(it.x - it.pm.width() * it.s / 2, it.y - it.pm.height() * it.s / 2) * board->zoom;
        a.append(QJsonObject{{"x", tl.x()}, {"y", tl.y()}, {"w", it.pm.width() * it.s * board->zoom},
                             {"h", it.pm.height() * it.s * board->zoom}, {"src", it.src}, {"pw", it.pm.width()},
                             {"ph", it.pm.height()}});
    }
    return QString::fromUtf8(QJsonDocument(QJsonObject{{"items", a}, {"bw", board->width()}, {"bh", board->height()},
                                                       {"stored", m_img.isValid() && KisImageSP(m_img)->annotation(ANNOTATION)}})
                                 .toJson(QJsonDocument::Compact));
}

void ReferenceWindow::addImages()
{
    QMenu *m = touchMenu(new QMenu(this));
    m->setAttribute(Qt::WA_DeleteOnClose);
    const bool has = bool(c->image());
    QAction *dev = m->addAction(icon("folder"), QStringLiteral("From device…"), this, [this] { addFromDevice(); });
    dev->setEnabled(has);
    if (WebRefs::available()) {
        const bool on = WebRefs::online();
        QString text = on ? QStringLiteral("From web…") : QStringLiteral("From web  (no internet)");
        const int waiting = WebRefs::basketCount();
        if (waiting > 0) text += QStringLiteral("   ·   %1 collected").arg(waiting);
        QAction *web = m->addAction(icon("ref"), text, this, [] { WebRefs::open(); });
        web->setEnabled(has && on);
    }
    const int s = board->sel;
    if (s >= 0 && s < board->items.size() && !board->items[s].src.isEmpty()) {
        const QString src = board->items[s].src;
        m->addSeparator();
        m->addAction(QStringLiteral("Open the source page"), this, [src] { WebRefs::open(src); });
        m->addAction(QStringLiteral("Copy the source link"), this, [this, src] {
            QApplication::clipboard()->setText(src);
            c->flash(QStringLiteral("Link copied"));
        });
    }
    if (!has) m->addAction(QStringLiteral("Open a picture first: references are kept inside it"))->setEnabled(false);
    m->popup(addBtn->mapToGlobal(QPoint(0, addBtn->height())));
}

void ReferenceWindow::addFromDevice()
{
    if (!c->image()) return;
    KoFileDialog dlg(c->qwin, KoFileDialog::OpenFiles, QStringLiteral("tabletmode-references"));
    dlg.setCaption(QStringLiteral("Reference images"));
    dlg.setMimeTypeFilters({"image/png", "image/jpeg", "image/webp", "image/bmp", "image/gif", "image/tiff"});
    const QStringList paths = dlg.filenames();
    const int from = board->items.size();
    int bad = 0;
    for (const QString &p : paths)
        if (!board->add(p)) ++bad;
    if (board->items.size() - from > 1) board->arrange(from);       // several chosen together: a grid
    storeInImage();
    if (bad) c->flash(QStringLiteral("%1 file(s) couldn't be read as pictures").arg(bad));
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
        ++board->gen;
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
