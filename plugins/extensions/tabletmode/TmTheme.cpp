/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmTheme.h"
#include "TmSettings.h"

#include <QApplication>
#include <QFontInfo>
#include <QPainter>
#include <QPalette>
#include <QtMath>

namespace Tm {

namespace {

const qreal DEFAULT_UI = 0.8;     // "Tiny" is the default button size (the user's choice, 2026-12-15)

qreal readScale(const QString &key)
{
    bool ok = false;
    qreal v = setting(key, "1.0").toDouble(&ok);
    if (!ok) v = 1.0;
    return qBound(0.5, v, 1.5);
}

void defaultTinyOnce()
{
    // Move everyone to Tiny once, when Tiny became the default.
    if (setting("size_default") != "tiny") {
        setSetting("ui_scale", QString::number(DEFAULT_UI, 'f', 2));
        setSetting("size_default", "tiny");
    }
}

Sizes computeSizes()
{
    defaultTinyOnce();
    qreal ui = readScale("ui_scale");
    if (qAbs(ui - 1.0) < 0.001) {
        ui = DEFAULT_UI;   // no size chosen yet
    }
    Sizes s;
    s.scale = ui;
    s.btn = int(40 * ui);
    s.row = int(44 * ui);
    s.icon = int(22 * ui);
    s.wheel = qBound(0.45, ui * readScale("wheel_scale"), 1.7);
    s.text = qBound(0.55, ui * readScale("text_scale"), 1.7);
    return s;
}

Sizes &sizesRef()
{
    static Sizes s = computeSizes();
    return s;
}

QColor mix(const QColor &a, const QColor &b, qreal t)
{
    return QColor(int(a.red() * (1 - t) + b.red() * t), int(a.green() * (1 - t) + b.green() * t),
                  int(a.blue() * (1 - t) + b.blue() * t));
}

qreal basePt()
{
    // QFontInfo, not QFont: on Android Krita gives its font in pixels, and then QFont's point size is -1
    const qreal pt = QFontInfo(QApplication::font()).pointSizeF();
    return pt > 0 ? pt : 9.0;
}

}

const Sizes &sizes()
{
    return sizesRef();
}

void reloadSizes()
{
    sizesRef() = computeSizes();
}

qreal textPt(qreal rel)
{
    return qMax(5.0, (basePt() + rel) * sizes().text);
}

void setText(QPainter &p, qreal rel)
{
    QFont f = p.font();
    f.setPointSizeF(textPt(rel));
    p.setFont(f);
}

void Theme::load()
{
    const QPalette pal = QApplication::palette();
    const QColor win = pal.color(QPalette::Window);
    const QColor txt = pal.color(QPalette::WindowText);
    const QColor hiC = pal.color(QPalette::Highlight);
    dark = win.lightness() < 128;
    bar = dark ? win.lighter(112) : win.darker(104);        // top bar  (#3b3b3b on Krita Dark)
    panel = dark ? win.lighter(104) : win;                  // panels   (#343434)
    chip = dark ? win.darker(118) : win.darker(108);        // buttons  (#2c2c2c)
    edge = dark ? win.darker(180) : win.darker(140);        // borders  (#1c1c1c)
    track = dark ? win.darker(150) : win.darker(125);       // slider track
    text = txt;
    dim = mix(txt, win, 0.38);
    hi = mix(hiC, win, 0.35);                               // selected (#3e6185)
    sel = mix(hiC, win, 0.12);                              // switched on: clearly blue
    fill = mix(hiC, QColor(150, 150, 150), 0.45);           // slider fill (#6f90b6)
    danger = QColor(168, 64, 60);
}

QString Theme::rgba(const QColor &c, int a)
{
    return QString("rgba(%1,%2,%3,%4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(a);
}

QString Theme::qss() const
{
    const Sizes &s = sizes();
    QString q = QStringLiteral(
        "QFrame#tmPanel { background: %panel; border: 1px solid %edge; border-radius: 6px; }\n"
        "QLabel { color: %text; background: transparent; }\n"
        "QLabel, QToolButton, QCheckBox, QComboBox, QLineEdit, QListWidget { font-size: %fptpt; }\n"
        "QLabel[dim=\"true\"] { color: %dim; font-size: %smallpt; }\n"
        "QToolButton { background: transparent; border: none; border-radius: 4px; color: %text; padding: 2px 6px; }\n"
        "QToolButton:hover { background: %hover; }\n"
        "QToolButton:pressed { background: %hi; }\n"
        "QToolButton:checked { background: %sel; border: 1px solid %fill; }\n"
        "QToolButton[chip=\"true\"] { background: %chip; border: 1px solid %edge; padding: 2px 10px; }\n"
        "QToolButton[chip=\"true\"]:pressed { background: %hi; }\n"
        "QToolButton[chip=\"true\"]:checked { background: %sel; border: 1px solid %fill; }\n"
        "QToolButton::menu-indicator { image: none; width: 0; }\n"
        "QComboBox, QLineEdit { background: %chip; color: %text; border: 1px solid %edge; border-radius: 4px;\n"
        "    padding: %pvpx %phpx; min-height: %combopx; }\n"
        "QComboBox QAbstractItemView { background: %panel; color: %text; selection-background-color: %hi; }\n"
        "QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; border: none; }\n"
        "QScrollBar:vertical { background: transparent; width: 8px; }\n"
        "QScrollBar::handle:vertical { background: %dim; border-radius: 4px; min-height: 30px; }\n"
        "QScrollBar::add-line, QScrollBar::sub-line { height: 0; }\n");
    q.replace("%panel", rgba(panel)).replace("%edge", rgba(edge)).replace("%text", rgba(text))
     .replace("%dim", rgba(dim)).replace("%hover", rgba(text, 22)).replace("%hi", rgba(hi))
     .replace("%chip", rgba(chip)).replace("%sel", rgba(sel)).replace("%fill", rgba(fill))
     .replace("%fpt", QString::number(textPt(), 'f', 1)).replace("%small", QString::number(textPt(-1.0), 'f', 1))
     .replace("%pv", QString::number(int(4 * s.scale))).replace("%ph", QString::number(int(10 * s.scale)))
     .replace("%combo", QString::number(qMax(16, int(28 * s.scale))));
    return q;
}

QString Theme::menuQss() const
{
    QString q = QStringLiteral(
        "QMenu { background: %panel; color: %text; border: 1px solid %edge; padding: 4px; font-size: %fptpt; }\n"
        "QMenu::item { padding: 0 28px 0 14px; min-height: %rowpx; border-radius: 4px; }\n"
        "QMenu::item:selected { background: %hi; }\n"
        "QMenu::item:disabled { color: %dim; }\n"
        "QMenu::separator { height: 1px; background: %edge; margin: 4px 8px; }\n"
        "QMenu::icon { padding-left: 8px; }\n");
    q.replace("%panel", rgba(panel)).replace("%edge", rgba(edge)).replace("%text", rgba(text))
     .replace("%dim", rgba(dim)).replace("%hi", rgba(hi))
     .replace("%row", QString::number(sizes().row)).replace("%fpt", QString::number(textPt(0.5), 'f', 1));
    return q;
}

Theme &theme()
{
    static Theme t = [] { Theme x; x.load(); return x; }();
    return t;
}

void reloadTheme()
{
    theme().load();
}

Panel::Panel(QWidget *parent)
    : QFrame(parent)
{
    setObjectName("tmPanel");
    setStyleSheet(theme().qss());
    setAttribute(Qt::WA_StyledBackground, true);
}

IconButton::IconButton(const QIcon &icon, const QString &tip, QWidget *parent, const QString &text,
                       bool checkable, int size)
    : QToolButton(parent)
{
    if (!icon.isNull()) {
        setIcon(icon);
        setIconSize(QSize(sizes().icon, sizes().icon));
    } else if (!text.isEmpty()) {
        setText(text);
    }
    setToolTip(tip);
    const int side = size < 0 ? sizes().btn : size;
    setFixedSize(side, side);
    setCheckable(checkable);
    setFocusPolicy(Qt::NoFocus);
}

void keepInside(QWidget *widget, const QPoint &pos)
{
    QWidget *par = widget->parentWidget();
    if (!par) {
        widget->move(pos);
        return;
    }
    const int x = qMax(0, qMin(pos.x(), par->width() - widget->width()));
    const int y = qMax(0, qMin(pos.y(), par->height() - widget->height()));
    widget->move(x, y);
}

}
