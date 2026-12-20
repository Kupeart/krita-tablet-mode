/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmSideStrip.h"
#include "TmIcons.h"
#include "TmSettings.h"

#include <QMouseEvent>
#include <QPainter>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>

namespace Tm {

static const qreal MAX_SIZE = 1000.0;

qreal sizeToUnit(qreal px)
{
    return qBound(0.0, qLn(qMax(1.0, px)) / qLn(MAX_SIZE), 1.0);
}

qreal unitToSize(qreal u)
{
    const qreal v = qPow(MAX_SIZE, qBound(0.0, u, 1.0));
    return qMax(1.0, qRound(v * 10.0) / 10.0);
}

QString fmtSize(qreal px)
{
    return px < 10 ? QString("%1 px").arg(px, 0, 'f', 1) : QString("%1 px").arg(qRound(px));
}

// ------------------------------------------------------------------ VSlider

VSlider::VSlider(const QString &label, QWidget *parent)
    : QWidget(parent)
    , m_label(label)
{
    m_hold.setSingleShot(true);
    connect(&m_hold, &QTimer::timeout, this, &VSlider::held);
    setMinimumHeight(int(70 * sizes().scale));
    setFixedWidth(int(34 * sizes().scale));
    setCursor(Qt::SizeVerCursor);
}

void VSlider::setValue(qreal v, const QString &text)
{
    v = qBound(0.0, v, 1.0);
    if (!m_drag && (qAbs(v - m_value) > 1e-4 || text != m_text)) {
        m_value = v;
        m_text = text;
        update();
    }
}

void VSlider::setText(const QString &text)
{
    if (text != m_text) {
        m_text = text;
        update();
    }
}

void VSlider::setOff(const QString &why)
{
    if (why != m_off) {
        m_off = why;
        setToolTip(why);
        update();
    }
}

void VSlider::setMarks(QList<qreal> marks)
{
    std::sort(marks.begin(), marks.end());
    if (marks != m_marks) {
        m_marks = marks;
        update();
    }
}

qreal VSlider::yOf(qreal v) const
{
    const qreal r = height() - 2;
    return 1 + r - r * v;
}

bool VSlider::markNear(qreal y, qreal *mark) const
{
    qreal best = -1;
    for (qreal m : m_marks) {
        const qreal d = qAbs(yOf(m) - y);
        if (d <= 9 * sizes().scale && (best < 0 || d < best)) {
            best = d;
            *mark = m;
        }
    }
    return best >= 0;
}

void VSlider::mousePressEvent(QMouseEvent *e)
{
    if (e->button() != Qt::LeftButton) return;
    if (!m_off.isEmpty()) {
        Q_EMIT refused();
        return;
    }
    m_drag = true;
    m_moved = false;
    m_heldDone = false;
    m_y0 = e->pos().y();
    m_v0 = m_value;
    m_hold.start(HOLD_MS);
    Q_EMIT pressed();
}

void VSlider::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_drag) return;
    if (qAbs(e->pos().y() - m_y0) > 6) {
        m_moved = true;
        m_hold.stop();
    }
    if (!m_moved || m_heldDone) return;
    const qreal v = qBound(0.0, m_v0 - (e->pos().y() - m_y0) / qMax(80.0, height() * 0.9), 1.0);
    if (qAbs(v - m_value) > 1e-4) {
        m_value = v;
        update();
        Q_EMIT valueChanged(v);
    }
}

void VSlider::mouseReleaseEvent(QMouseEvent *)
{
    m_hold.stop();
    if (!m_drag) return;
    m_drag = false;
    if (!m_moved && !m_heldDone) {
        qreal m;
        if (markNear(m_y0, &m)) Q_EMIT markTapped(m);
    }
    Q_EMIT released();
}

void VSlider::held()
{
    if (!m_drag || m_moved) return;
    m_heldDone = true;
    qreal m;
    if (markNear(m_y0, &m)) {
        Q_EMIT heldOnMark(m);
    } else {
        Q_EMIT heldElsewhere();
    }
}

void VSlider::mouseDoubleClickEvent(QMouseEvent *)
{
    m_drag = false;
    m_hold.stop();
    Q_EMIT doubleTapped();
}

void VSlider::paintEvent(QPaintEvent *)
{
    const Theme &t = theme();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r(1, 1, width() - 2, height() - 2);
    p.setPen(QPen(t.edge, 1));
    p.setBrush(t.track);
    p.drawRoundedRect(r, 5, 5);
    const qreal fh = m_off.isEmpty() ? r.height() * m_value : 0;
    if (fh > 0.5) {
        p.setPen(Qt::NoPen);
        p.setBrush(t.fill);
        p.drawRoundedRect(QRectF(r.left() + 1, r.bottom() - fh, r.width() - 2, fh), 4, 4);
    }
    for (qreal m : m_marks) {                 // presets: short lines on both edges
        const qreal y = yOf(m);
        p.setPen(QPen(t.text, 2));
        p.drawLine(QPointF(r.left() + 2, y), QPointF(r.left() + 8, y));
        p.drawLine(QPointF(r.right() - 8, y), QPointF(r.right() - 2, y));
    }
    p.setPen(m_off.isEmpty() ? t.text : t.dim);
    Tm::setText(p, -0.5);
    p.translate(width() / 2.0, height() / 2.0);
    p.rotate(-90);
    const qreal h = height();
    const QRectF box(-h / 2 + 8, -width() / 2.0, h - 16, width());
    if (!m_off.isEmpty()) {
        p.drawText(box, Qt::AlignCenter, "No " + m_label.toLower());
        return;
    }
    const QFontMetrics fm = p.fontMetrics();
    if (fm.horizontalAdvance(m_label) + fm.horizontalAdvance(m_text) + 8 <= box.width()) {
        p.drawText(box, Qt::AlignVCenter | Qt::AlignLeft, m_label);
    }
    p.drawText(box, Qt::AlignVCenter | Qt::AlignRight, m_text);     // large text: the value only
}

// ------------------------------------------------------------------ SideStrip

SideStrip::SideStrip(QWidget *parent)
    : Panel(parent)
{
    setObjectName("tmPanel");
    setProperty("tmName", "tmSideStrip");
    QVBoxLayout *lay = new QVBoxLayout(this);
    lay->setContentsMargins(6, 8, 6, 8);
    lay->setSpacing(4);

    size = new VSlider("Size");
    size->setObjectName("tmSizeSlider");
    lay->addWidget(size, 3, Qt::AlignHCenter);
    opacity = new VSlider("Opacity");
    opacity->setObjectName("tmOpacitySlider");
    lay->addWidget(opacity, 3, Qt::AlignHCenter);

    undo = new IconButton(icon("edit_undo"), "Undo (hold = repeat)", nullptr, QString::fromUtf8("↶"));
    undo->setObjectName("tmUndo");
    redo = new IconButton(icon("edit_redo"), "Redo (hold = repeat)", nullptr, QString::fromUtf8("↷"));
    redo->setObjectName("tmRedo");
    for (IconButton *b : {undo, redo}) {
        b->setAutoRepeat(true);
        b->setAutoRepeatDelay(500);
        b->setAutoRepeatInterval(qBound(20, settingInt("hold_repeat_ms", 90), 400) + 50);
        lay->addWidget(b, 0, Qt::AlignHCenter);
    }
    setFixedWidth(sizes().btn + 12);

    connect(size, &VSlider::valueChanged, this, [this](qreal u) {
        const qreal px = unitToSize(u);
        size->setText(fmtSize(px));
        Q_EMIT sizeChanged(px);
    });
    connect(opacity, &VSlider::valueChanged, this, [this](qreal u) {
        opacity->setText(QString("%1%").arg(qRound(u * 100)));
        Q_EMIT opacityChanged(qRound(u * 100) / 100.0);
    });
    connect(undo, &QToolButton::clicked, this, &SideStrip::undoClicked);
    connect(redo, &QToolButton::clicked, this, &SideStrip::redoClicked);
}

QList<IconButton *> SideStrip::buttons() const
{
    return {undo, redo};
}

int SideStrip::preferredHeight() const
{
    return layout()->sizeHint().height() + int(160 * sizes().scale);
}

void SideStrip::fit(int height)
{
    // On a short screen the buttons get a little smaller, so that they never lie on the sliders.
    QVBoxLayout *lay = static_cast<QVBoxLayout *>(layout());
    const QMargins m = lay->contentsMargins();
    const QList<IconButton *> bs = buttons();
    const int other = m.top() + m.bottom() + 6 + lay->spacing() * (lay->count() - 1)
        + size->minimumHeight() + opacity->minimumHeight();
    const int side = qMax(20, qMin(sizes().btn, (height - other) / bs.size()));
    if (side != undo->width()) {
        for (IconButton *b : bs) {
            b->setFixedSize(side, side);
            const int ic = qMin(sizes().icon, side - 8);
            b->setIconSize(QSize(ic, ic));
        }
        lay->activate();
    }
}

void SideStrip::sync(qreal sizePx, qreal op)
{
    size->setValue(sizeToUnit(sizePx), fmtSize(sizePx));
    opacity->setValue(op, QString("%1%").arg(qRound(op * 100)));
}

}
