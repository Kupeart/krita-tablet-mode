/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_LASSO_H
#define TM_LASSO_H

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QPointF>
#include <QTimer>
#include <QWidget>

/// The lasso, extended: drag = draw freehand, tap = a corner joined by a straight line, both in one shape.
/// While you work on a shape the plugin keeps the points and shows the outline. When it is closed the whole
/// path is drawn once into Krita's own lasso tool, so undo, add / subtract and feathering work as usual
/// (port of lasso.py).
/// A shape is never thrown away by accident: changing tool closes it first (straight line back to the start),
/// and a tiny pen bounce just before a drag is part of that drag, not a corner. Only the X button discards.
namespace Tm {

class Controller;
class Lasso;

class LassoOutline : public QWidget
{
    Q_OBJECT
public:
    LassoOutline(Lasso *lasso, QWidget *parent);
protected:
    void paintEvent(QPaintEvent *e) override;
private:
    Lasso *m_lasso;
};

class Lasso : public QObject
{
    Q_OBJECT
public:
    explicit Lasso(Controller *c);
    ~Lasso() override;
    bool pending() const { return !points.isEmpty(); }
    QList<QPointF> imagePoints(const QList<QPointF> &pts) const;
    QList<QPointF> widgetPoints(const QList<QPointF> &pts) const;
    /// Called by the canvas watcher. True = Krita must not see this event.
    bool handle(QObject *canvas, QEvent *ev);
    void cancel();
    void close(bool now = false);
    void closeBeforeToolChange();   ///< the tool is about to change: close a shape in progress
    void drop();            ///< Tablet Mode is being switched off

    QPointer<QWidget> canvas;
    QList<QPointF> points;  ///< image coordinates, so pan and zoom keep the shape in place
    QList<QPointF> stroke;  ///< the drag in progress

private:
    void release(const QPointF &pos);
    void showOutline();
    void hideOutline();
    void followTick();
    void selectDirect(const QList<QPointF> &pts);   ///< the lasso tool is gone: make the selection ourselves
    Controller *c;
    QElapsedTimer m_lastTap;
    bool m_tapStarted = false;      ///< the shape so far is one tap
    bool m_hasDown = false;
    QPointF m_down;
    bool m_far = false;
    QPointer<LassoOutline> m_overlay;
    QTimer m_follow;
};

/// Selection tools on the canvas (user 12-27): a drag that starts inside the selection moves what is selected
/// (the Move tool takes over for that drag, then the selection tool comes back); a tap outside the selection
/// deselects (lasso, rectangle, ellipse), with Undo in a short note.
class SelectAssist : public QObject
{
    Q_OBJECT
public:
    explicit SelectAssist(Controller *c);
    bool handle(QObject *canvas, QEvent *ev);
    bool insideSelection(QObject *canvas, const QPointF &widgetPos) const;
    bool hasSelection() const;
private:
    Controller *c;
    bool m_moving = false;
    QString m_backTo;
    bool m_tapCandidate = false;
    QPointF m_down;
    QElapsedTimer m_downT;
};

}

#endif
