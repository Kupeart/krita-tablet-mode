/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef TM_TOPBAR_H
#define TM_TOPBAR_H

#include "TmTheme.h"

class QLabel;
class KisDocument;

namespace Tm {

/// The top bar (port of topbar.TopBar). Stage 1 skeleton: the picture's name and size in the middle and
/// the button that leaves Tablet Mode. The other buttons come in port round B.
class TopBar : public Panel
{
    Q_OBJECT
public:
    explicit TopBar(QWidget *parent = nullptr);

    void sync(KisDocument *doc, bool animated);

    IconButton *exitBtn;
    QLabel *docLabel;
    QLabel *docInfo;

Q_SIGNALS:
    void exitRequested();
};

}

#endif
