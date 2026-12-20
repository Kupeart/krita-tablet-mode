/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_SIDESTRIP_H
#define TM_SIDESTRIP_H

#include "TmTheme.h"

#include <QList>
#include <QTimer>
#include <QWidget>

namespace Tm {

qreal sizeToUnit(qreal px);
qreal unitToSize(qreal u);
QString fmtSize(qreal px);

/// Tall touch slider (port of sidebar.VSlider): value 0..1, filled from the bottom, value written inside
/// (rotated). Drag is relative (grab anywhere, move up/down); double tap = type a value.
/// Optional marks (presets): a tap near one jumps to it; holding still on a mark asks to delete it,
/// holding still elsewhere asks to save the current value.
class VSlider : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(qreal value READ value)
    Q_PROPERTY(QString text READ text)
public:
    explicit VSlider(const QString &label, QWidget *parent = nullptr);

    void setValue(qreal v, const QString &text = QString());
    void setText(const QString &text);
    void setOff(const QString &why);
    void setMarks(QList<qreal> marks);
    qreal value() const { return m_value; }
    QString text() const { return m_text; }
    QString label() const { return m_label; }
    void setLabel(const QString &label) { m_label = label; update(); }
    bool dragging() const { return m_drag; }

Q_SIGNALS:
    void valueChanged(qreal v);
    void pressed();
    void released();
    void doubleTapped();
    void markTapped(qreal v);
    void heldOnMark(qreal v);
    void heldElsewhere();
    void refused();

protected:
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void paintEvent(QPaintEvent *e) override;

private:
    qreal yOf(qreal v) const;
    bool markNear(qreal y, qreal *mark) const;
    void held();

    static const int HOLD_MS = 650;
    QString m_label;
    QString m_text;
    QString m_off;            // why the slider does nothing for this brush ("" = it works)
    qreal m_value = 0.5;
    QList<qreal> m_marks;
    bool m_drag = false;
    bool m_moved = false;
    bool m_heldDone = false;
    int m_y0 = 0;
    qreal m_v0 = 0.0;
    QTimer m_hold;
};

/// The side docker (port of sidebar.SideStrip). Stage 1 skeleton: size, opacity, undo, redo.
/// The rest (Shift/Ctrl, pressure, eyedropper, eraser, flow, tools) comes in port round B.
class SideStrip : public Panel
{
    Q_OBJECT
public:
    explicit SideStrip(QWidget *parent = nullptr);

    int preferredHeight() const;
    void fit(int height);
    void sync(qreal sizePx, qreal opacity);

    VSlider *size;
    VSlider *opacity;
    IconButton *undo;
    IconButton *redo;

Q_SIGNALS:
    void sizeChanged(qreal px);
    void opacityChanged(qreal opacity);
    void undoClicked();
    void redoClicked();

private:
    QList<IconButton *> buttons() const;
};

}

#endif
