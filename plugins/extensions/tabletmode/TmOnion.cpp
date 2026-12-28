/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmOnion.h"

#include <QDebug>
#include <QElapsedTimer>

#include <QCoreApplication>
#include <QMainWindow>
#include <QPointer>
#include <QRunnable>
#include <QPainter>
#include <QSet>

#include <cmath>

#include <KisView.h>
#include <kis_canvas2.h>
#include <kis_coordinates_converter.h>
#include <kis_image.h>
#include <kis_node.h>

#include "TmController.h"
#include "TmKapi.h"
#include "TmNodes.h"
#include "TmTopBar.h"

namespace Tm {

namespace {
QString ghostKey(const QString &node, int t)
{
    return node + "|" + QString::number(t);
}

// how dark each pixel would look on white paper becomes the ghost's opacity (white and see-through parts
// vanish), in the ghost's colour, premultiplied; then 1/2, 1/4 and 1/8 copies for a zoomed-out view.
// Runs in the background thread: touches nothing but its own images.
QVector<QImage> tint(const QImage &src, QRgb color)
{
    const int w = src.width(), h = src.height();
    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    const int cr = qRed(color), cg = qGreen(color), cb = qBlue(color);
    for (int y = 0; y < h; ++y) {
        const QRgb *in = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        QRgb *out = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const QRgb p = in[x];
            const int a = qAlpha(p);
            if (!a) {
                out[x] = 0;
                continue;
            }
            const int lum = (qRed(p) * 77 + qGreen(p) * 151 + qBlue(p) * 28) >> 8;
            const int d = a * (255 - lum) / 255;
            out[x] = qRgba(cr * d / 255, cg * d / 255, cb * d / 255, d);
        }
    }
    QVector<QImage> lv{img};
    for (int i = 1; i < 4; ++i) {
        const QImage &up = lv.last();
        lv << up.scaled(qMax(1, up.width() / 2), qMax(1, up.height() / 2), Qt::IgnoreAspectRatio,
                        Qt::SmoothTransformation);
    }
    return lv;
}
}

OnionOverlay::OnionOverlay(Controller *ctrl, QWidget *parent)
    : QWidget(parent)
    , c(ctrl)
{
    setObjectName("tmOnion");
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    hide();
    m_watch.setInterval(40);
    connect(&m_watch, &QTimer::timeout, this, &OnionOverlay::watch);
    m_settle.setSingleShot(true);
    m_settle.setInterval(220);
    connect(&m_settle, &QTimer::timeout, this, [this] {
        m_smooth = true;
        follow();
    });
    m_prefetch.setSingleShot(true);
    m_prefetch.setInterval(30);
    connect(&m_prefetch, &QTimer::timeout, this, &OnionOverlay::prefetchStep);
    m_calm.setSingleShot(true);
    m_calm.setInterval(130);
    connect(&m_calm, &QTimer::timeout, this, [this] {
        m_hurry = false;
        m_compSig.clear();
        follow();
    });
    m_pool.setMaxThreadCount(1);        // one helper: the rest of the tablet keeps drawing smoothly
    m_ready.setSingleShot(true);
    m_ready.setInterval(15);
    connect(&m_ready, &QTimer::timeout, this, [this] {
        m_compSig.clear();
        follow();
    });
}

void OnionOverlay::watch()
{
    // cheap checks only; follow() does the work when something really changed
    KisImageSP image = c->image();
    if (!image || !on || playing) return;
    const int cur = Tl::shownFrame(c->canvas(), image);
    QTransform tr;
    const bool moved = transform(&tr) && tr != m_lastTr;
    if (cur != m_lastCur || moved) follow();
}

void OnionOverlay::prefetchStep()
{
    KisImageSP image = c->image();
    KisNodeSP node = image ? c->activeNode() : KisNodeSP();
    if (!node || !on || playing || m_wanted.isEmpty()) return;
    if (m_hurry) {                      // still flipping fast: later
        m_prefetch.start();
        return;
    }
    const auto w = m_wanted.takeFirst();
    ghost(node, image, w.first, QColor::fromRgb(w.second));
    if (!m_wanted.isEmpty()) m_prefetch.start();
}

// ------------------------------------------------------------ outside events
void OnionOverlay::setOn(bool o)
{
    on = o;
    changed();
    follow();
}

void OnionOverlay::changed()
{
    m_ghosts.clear();
    m_keysOfSet = false;
    m_opts = Tl::OnionOptions();
    gen += 1;
    m_compSig.clear();
}

void OnionOverlay::edited()
{
    KisImageSP image = c->image();
    KisNodeSP node = c->activeNode();
    if (!node || !image || !on) {
        m_keysOfSet = false;
        return;
    }
    const QString id = nid(node);
    const int cur = Tl::shownFrame(c->canvas(), image);
    // painting on a held frame with auto-key on makes a new key: read the keys again
    m_keysOfSet = false;
    const int act = activeKey(keys(node, image), cur);
    bool dropped = false;
    for (int t : {act, cur}) {
        const QString pre = ghostKey(id, t) + "|";
        for (auto it = m_ghosts.begin(); it != m_ghosts.end();) {
            if (it.key().startsWith(pre)) {
                it = m_ghosts.erase(it);
                dropped = true;
            } else {
                ++it;
            }
        }
    }
    if (dropped) gen += 1;
}

void OnionOverlay::optionsChanged()
{
    m_opts = Tl::OnionOptions();
    follow();
}

void OnionOverlay::setPlaying(bool p)
{
    if (p != playing) {
        playing = p;
        follow();
    }
}

// ------------------------------------------------------------ data
QList<int> OnionOverlay::keys(KisNodeSP node, KisImageSP image)
{
    const QString who = QString::number(quintptr(image.data())) + "|" + nid(node);
    const int cur = Tl::shownFrame(c->canvas(), image);
    if (!m_keysOfSet || m_keysOf != who || (!m_keys.isEmpty() && cur > m_keys.last() && cur != m_keysAt)) {
        m_keys = keyTimes(node);
        m_keysOf = who;
        m_keysOfSet = true;
        m_keysAt = cur;
    }
    return m_keys;
}

int OnionOverlay::activeKey(const QList<int> &keys, int cur)
{
    int best = -1;
    for (int t : keys)
        if (t <= cur) best = t;
    return best;
}

void OnionOverlay::neighbours(KisNodeSP node, KisImageSP image, const Tl::OnionOptions &opts, int *act,
                              QList<int> *before, QList<int> *after)
{
    const QList<int> ks = keys(node, image);
    const int cur = Tl::shownFrame(c->canvas(), image);
    *act = activeKey(ks, cur);
    before->clear();
    after->clear();
    for (int i = ks.size() - 1; i >= 0 && before->size() < opts.before; --i)
        if (*act >= 0 && ks[i] < *act) *before << ks[i];
    for (int t : ks) {
        if (after->size() >= opts.after) break;
        if (t > cur) *after << t;
    }
}

OnionOverlay::Ghost *OnionOverlay::ghost(KisNodeSP node, KisImageSP image, int t, const QColor &color)
{
    // one entry per frame and colour: the drawing on screen is wanted in both colours (it turns "before"
    // when flipping forward and "after" when flipping back)
    const QString k = ghostKey(nid(node), t) + "|" + QString::number(color.rgb());
    auto it = m_ghosts.find(k);
    if (it != m_ghosts.end()) return &it.value();
    Ghost g;
    g.color = color.rgb();
    QPoint off;
    // reading the drawing has to happen here (Krita's data); the slow per-pixel work goes to the helper
    QElapsedTimer perf;
    perf.start();
    const QImage src = frameDrawing(node, t, QRect(0, 0, image->width(), image->height()), &off);
    if (perf.elapsed() > 8) qWarning() << "TmPerf: reading drawing" << t << "for the onion took" << perf.elapsed() << "ms";
    if (!src.isNull()) {
        g.off = off;
        g.pending = true;
        g.serial = ++m_serial;
        const quint64 serial = g.serial;
        const QRgb col = g.color;
        QPointer<OnionOverlay> self(this);
        m_pool.start(QRunnable::create([self, k, serial, src, col] {
            const QVector<QImage> lv = tint(src, col);
            QMetaObject::invokeMethod(qApp, [self, k, serial, lv] {
                if (self) self->ghostMade(k, serial, lv);
            }, Qt::QueuedConnection);
        }));
    }
    return &m_ghosts.insert(k, g).value();
}

void OnionOverlay::ghostMade(const QString &k, quint64 serial, const QVector<QImage> &levels)
{
    auto it = m_ghosts.find(k);
    if (it == m_ghosts.end() || it->serial != serial || levels.isEmpty()) return;     // dropped meanwhile
    for (int i = 0; i < 4 && i < levels.size(); ++i) it->img[i] = levels[i];
    it->pending = false;
    it->none = false;
    if (!m_ready.isActive()) m_ready.start();
}

OnionOverlay::Ghost *OnionOverlay::cachedGhost(KisNodeSP node, int t, const QColor &color)
{
    auto it = m_ghosts.find(ghostKey(nid(node), t) + "|" + QString::number(color.rgb()));
    return it == m_ghosts.end() ? nullptr : &it.value();
}

const QImage &OnionOverlay::level(Ghost *g, int lv)
{
    if (g->img[lv].isNull() && lv > 0) {
        const QImage &up = level(g, lv - 1);
        g->img[lv] = up.scaled(qMax(1, up.width() / 2), qMax(1, up.height() / 2), Qt::IgnoreAspectRatio,
                               Qt::SmoothTransformation);
    }
    return g->img[lv];
}

Tl::OnionOptions OnionOverlay::options()
{
    if (!m_opts.valid || !m_optsTime.isValid() || m_optsTime.elapsed() > 1000) {   // reading Krita's docker is slow
        m_optsTime.start();
        m_opts = Tl::onionOptions(c->qwin);
    }
    return m_opts;
}

// ------------------------------------------------------------ geometry
QWidget *OnionOverlay::canvasWidget() const
{
    for (QWidget *w : canvasWidgets(c->qwin))
        if (w->isVisible()) return w;
    return nullptr;
}

bool OnionOverlay::transform(QTransform *out) const
{
    KisView *v = c->view();
    if (!v || !v->canvasBase()) return false;
    *out = v->canvasBase()->coordinatesConverter()->imageToWidgetTransform();
    return true;
}

void OnionOverlay::follow()
{
    KisImageSP image = c->image();
    KisNodeSP node = image ? c->activeNode() : KisNodeSP();
    QWidget *cv = image ? canvasWidget() : nullptr;
    const bool show = on && !playing && node && cv && parentWidget();
    if (!show) {
        if (!isHidden()) hide();
        if (m_watch.isActive() && (!on || !image)) m_watch.stop();
        if (playing) m_wanted.clear();
        return;
    }
    if (!m_watch.isActive()) m_watch.start();
    if (geometry() != parentWidget()->rect()) setGeometry(parentWidget()->rect());
    if (isHidden()) {
        QWidget::show();
        lowerUnderBars();
    }
    if (compose(image, node, cv)) update();
}

bool OnionOverlay::compose(KisImageSP image, KisNodeSP node, QWidget *cv)
{
    QElapsedTimer perf;
    perf.start();
    struct Report {
        QElapsedTimer &t;
        const bool &hurry;
        ~Report() {
            if (t.elapsed() > 8) qWarning() << "TmPerf: onion took" << t.elapsed() << "ms" << (hurry ? "(flipping fast)" : "");
        }
    } report{perf, m_hurry};
    const Tl::OnionOptions opts = options();
    QTransform tr;
    const int shownNow = Tl::shownFrame(c->canvas(), image);
    if (shownNow != m_lastCur) {
        // a new frame less than ~0.1 s after the last one: the hand is flipping fast
        m_hurry = m_flipT.isValid() && m_flipT.elapsed() < 110;
        m_flipT.start();
        if (m_hurry) m_calm.start();
    }
    m_lastCur = shownNow;
    if (!opts.valid || !opts.opacity || !transform(&tr)) {
        const bool was = !m_comp.isNull();
        m_comp = QImage();
        m_compSig.clear();
        return was;
    }
    // while the view moves (zoom, pan, turn) draw fast; smooth once it stays still
    if (tr != m_lastTr) {
        m_lastTr = tr;
        if (m_trMoved.isValid() && m_trMoved.elapsed() < 400) {
            m_smooth = false;
            m_settle.start();
        }
        m_trMoved.start();
    }
    int act = -1;
    QList<int> before, after;
    neighbours(node, image, opts, &act, &before, &after);
    const QColor cols[2] = {Tl::onionColor("back"), Tl::onionColor("fwd")};
    const QPoint tl = cv->mapTo(parentWidget(), QPoint(0, 0));
    const QSize size = cv->size();
    QStringList parts{nid(node), QString::number(act)};
    for (int t : before) parts << "b" + QString::number(t);
    for (int t : after) parts << "a" + QString::number(t);
    parts << QString::number(opts.opacity) << QString::number(cols[0].rgb()) << QString::number(cols[1].rgb());
    for (qreal v : {tr.m11(), tr.m12(), tr.m21(), tr.m22(), tr.dx(), tr.dy()}) parts << QString::number(v, 'g', 10);
    parts << QString::number(tl.x()) << QString::number(tl.y()) << QString::number(size.width())
          << QString::number(size.height()) << QString::number(gen) << QString::number(m_smooth);
    const QString sig = parts.join(',');
    if (sig == m_compSig) return false;
    m_compSig = sig;
    // ghosts the next flip either way will need: the drawing on screen and the next key on each side
    m_wanted.clear();
    {
        const QList<int> ks = keys(node, image);
        if (act >= 0) m_wanted << qMakePair(act, cols[0].rgb()) << qMakePair(act, cols[1].rgb());
        const int lastAfter = after.isEmpty() ? act : after.last();
        const int firstBefore = before.isEmpty() ? act : before.last();
        for (int t : ks) {
            if (t > lastAfter && lastAfter >= 0) {
                m_wanted << qMakePair(t, cols[1].rgb());
                break;
            }
        }
        for (int i = ks.size() - 1; i >= 0; --i) {
            if (firstBefore >= 0 && ks[i] < firstBefore) {
                m_wanted << qMakePair(ks[i], cols[0].rgb());
                break;
            }
        }
        if (!before.isEmpty()) m_wanted << qMakePair(before.first(), cols[1].rgb());   // flip back: it turns "after"
    }
    if (before.isEmpty() && after.isEmpty()) {
        m_comp = QImage();
        if (!m_wanted.isEmpty()) m_prefetch.start();
        return true;
    }
    const qreal dpr = devicePixelRatioF();
    // zoomed out: draw a smaller copy of each ghost (much less to scale on every change)
    const qreal scale = std::sqrt(qAbs(tr.determinant())) * dpr;
    int lv = 0;
    for (qreal s2 = scale; lv < 3 && s2 < 0.6; s2 *= 2) ++lv;
    const qreal base = opts.opacity / 100.0;
    const QList<int> *groups[2] = {&before, &after};
    struct Draw {
        Ghost *g;
        qreal opacity;
    };
    QList<Draw> draws;
    QRectF box;
    for (int gi = 0; gi < 2; ++gi) {
        const QList<int> &group = *groups[gi];
        for (int i = group.size() - 1; i >= 0; --i) {
            Ghost *g = m_hurry ? cachedGhost(node, group[i], cols[gi]) : ghost(node, image, group[i], cols[gi]);
            if (!g || g->none) continue;
            draws << Draw{g, qMax(0.1, base * (1.0 - 0.3 * i))};
            box |= tr.mapRect(QRectF(QPointF(g->off), QSizeF(g->img[0].size())));
        }
    }
    // 12-28: the picture is only as big as the ghosts on screen, not the whole screen: it is drawn again with
    // every update of the canvas under it, so a small one keeps drawing fast
    const QRect area = (box.adjusted(-2, -2, 2, 2) & QRectF(QPointF(0, 0), QSizeF(size))).toAlignedRect();
    if (draws.isEmpty() || area.isEmpty()) {
        m_comp = QImage();
        if (!m_wanted.isEmpty()) m_prefetch.start();
        return true;
    }
    QImage img(int(area.width() * dpr), int(area.height() * dpr), QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio(dpr);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::SmoothPixmapTransform, m_smooth);
    for (const Draw &d : draws) {
        const QImage &im = level(d.g, lv);
        p.setOpacity(d.opacity);
        QTransform t = QTransform::fromScale(1 << lv, 1 << lv);
        t *= QTransform::fromTranslate(d.g->off.x(), d.g->off.y());
        t *= tr;
        t *= QTransform::fromTranslate(-area.x(), -area.y());
        p.setTransform(t);
        p.drawImage(0, 0, im);
    }
    p.end();
    m_comp = img;
    m_compAt = tl + area.topLeft();
    // ghosts of drawings that are not neighbours (or made ahead) any more are let go
    QSet<QString> keep;
    for (int t : before + after) keep.insert(ghostKey(nid(node), t));
    for (const auto &w : m_wanted) keep.insert(ghostKey(nid(node), w.first));
    if (m_ghosts.size() > keep.size() + 4) {
        for (auto it = m_ghosts.begin(); it != m_ghosts.end();) {
            if (keep.contains(it.key().left(it.key().lastIndexOf('|')))) ++it;
            else it = m_ghosts.erase(it);
        }
    }
    if (!m_wanted.isEmpty()) m_prefetch.start();
    return true;
}

void OnionOverlay::lowerUnderBars()
{
    if (c->top) stackUnder(c->top);
}

void OnionOverlay::paintEvent(QPaintEvent *)
{
    if (!on || playing || m_comp.isNull()) return;
    QPainter p(this);
    p.drawImage(m_compAt, m_comp);
}

}
