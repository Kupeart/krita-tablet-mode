/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_ONION_H
#define TM_ONION_H

#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QPoint>
#include <QThreadPool>
#include <QTimer>
#include <QTransform>
#include <QWidget>

#include <kis_types.h>
#include <kis_node.h>

#include "TmTlBridge.h"

class KisImage;

/// Our own onion skin (port of onion.py): ghosts of the neighbouring drawings of the active layer, drawn
/// over the canvas. Krita's own onion skin vanishes when the current frame is opaque (white paper); here
/// every ghost is made from the drawn lines only (white becomes see-through), tinted for before and after.
/// Counted in drawings (keyframes), from the drawing that is on screen. paintEvent only copies one ready
/// picture; it is made again only when the drawing, zoom or pan changed. Hidden while the animation plays.
/// Speed: a ghost holds only the drawn part of its frame (read straight from the layer, no colour conversion),
/// keeps smaller copies for a zoomed-out view, and the ghosts the next flip will need are made ahead of time.
/// A frame change is seen within 40 ms (own watch timer), and while the view moves the picture is drawn fast
/// and made smooth once the view stays still.
namespace Tm {

class Controller;

class OnionOverlay : public QWidget
{
    Q_OBJECT
public:
    OnionOverlay(Controller *c, QWidget *parent);

    void setOn(bool on);
    void changed();            ///< drawings or keyframes changed from outside the canvas (undo, moves)
    void edited();             ///< a stroke (or Clear) changed the drawing on screen
    void optionsChanged();
    void setPlaying(bool playing);
    void follow();             ///< from the tick: show, hide, or make the picture again
    void lowerUnderBars();

    /// (active key, before keys nearest first, after keys nearest first)
    void neighbours(KisNodeSP node, KisImageSP image, const Tl::OnionOptions &opts, int *act,
                    QList<int> *before, QList<int> *after);

    bool on = false;
    bool playing = false;
    int gen = 0;

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    QList<int> keys(KisNodeSP node, KisImageSP image);
    static int activeKey(const QList<int> &keys, int cur);
    struct Ghost {
        QImage img[4];          ///< full size, 1/2, 1/4, 1/8 (made when first needed)
        QPoint off;             ///< top left of the drawn part, in image pixels
        QRgb color = 0;
        bool none = true;       ///< nothing to draw (yet: pending = being made in the background)
        bool pending = false;
        quint64 serial = 0;
    };
    Ghost *ghost(KisNodeSP node, KisImageSP image, int t, const QColor &color);
    Ghost *cachedGhost(KisNodeSP node, int t, const QColor &color);     ///< nullptr = not made yet
    static const QImage &level(Ghost *g, int lv);
    void watch();
    void prefetchStep();
    Tl::OnionOptions options();
    QWidget *canvasWidget() const;
    bool transform(QTransform *out) const;
    bool compose(KisImageSP image, KisNodeSP node, QWidget *cv);
    void ghostMade(const QString &k, quint64 serial, const QVector<QImage> &levels);

    Controller *c;
    QHash<QString, Ghost> m_ghosts;     ///< "node id|frame"
    QTimer m_watch;                     ///< 40 ms: notices a new frame or a moving view at once
    QTimer m_settle;                    ///< the view stopped moving: draw the smooth picture
    QTimer m_prefetch;
    QList<QPair<int, QRgb>> m_wanted;   ///< ghosts to make ahead (frame, colour)
    int m_lastCur = -1;
    QTransform m_lastTr;
    QElapsedTimer m_trMoved;
    bool m_smooth = true;
    QElapsedTimer m_optsTime;
    QList<int> m_keys;
    QString m_keysOf;
    bool m_keysOfSet = false;
    int m_keysAt = -1;
    Tl::OnionOptions m_opts;
    QImage m_comp;
    QPoint m_compAt;
    QString m_compSig;
    // 12-28: ghosts are tinted (and made smaller) in the background: on the tablet doing it on the main
    // thread froze drawing and flipping for a moment each time
    QThreadPool m_pool;
    QTimer m_ready;                     ///< ghosts arrived: show them (several at once = one redraw)
    quint64 m_serial = 0;
    // 12-28: flipping fast = only the ghosts already made are drawn; the rest once the hand pauses
    QElapsedTimer m_flipT;
    bool m_hurry = false;
    QTimer m_calm;
};

}

#endif
