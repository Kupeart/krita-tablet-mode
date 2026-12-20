/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_THEME_H
#define TM_THEME_H

#include <QColor>
#include <QFrame>
#include <QIcon>
#include <QToolButton>

class QPainter;

/// Shared look (port of common.py): colours come from Krita's active theme (QPalette), sizes from the
/// "ui_scale" / "wheel_scale" / "text_scale" settings.
namespace Tm {

struct Sizes {
    qreal scale = 0.8;   // everything
    int btn = 32;        // touch target in the narrow bars, px
    int row = 35;        // menu / list rows
    int icon = 17;
    qreal wheel = 0.8;
    qreal text = 0.8;
};

const Sizes &sizes();
void reloadSizes();          ///< after Settings > sizes changed

qreal textPt(qreal rel = 0.0);
void setText(QPainter &p, qreal rel = 0.0);

struct Theme {
    bool dark = true;
    QColor bar, panel, chip, edge, track, text, dim, hi, sel, fill, danger;

    void load();
    QString qss() const;
    QString menuQss() const;
    static QString rgba(const QColor &c, int a = 255);
};

Theme &theme();
void reloadTheme();

/// Krita-coloured floating panel.
class Panel : public QFrame
{
    Q_OBJECT
public:
    explicit Panel(QWidget *parent = nullptr);
};

class IconButton : public QToolButton
{
    Q_OBJECT
public:
    IconButton(const QIcon &icon, const QString &tip, QWidget *parent = nullptr,
               const QString &text = QString(), bool checkable = false, int size = -1);
};

/// Move a child overlay to pos, clamped inside its parent.
void keepInside(QWidget *widget, const QPoint &pos);

}

#endif
