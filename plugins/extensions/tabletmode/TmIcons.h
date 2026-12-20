/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_ICONS_H
#define TM_ICONS_H

#include <QIcon>
#include <QString>

/// Icons (port of icons.py): our picked SVG set (Lucide, Bootstrap, Material, Phosphor, Tabler, Krita),
/// tinted with the theme's text colour; a Krita action or Krita icon name also works.
namespace Tm {
QIcon icon(const QString &key);
void clearIcons();          ///< after a theme change
}

#endif
