/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "TmTopBar.h"
#include "TmIcons.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QSizePolicy>
#include <QVBoxLayout>

#include <KisDocument.h>
#include <KoDocumentInfo.h>
#include <kis_image.h>
#include <kis_image_animation_interface.h>

namespace Tm {

TopBar::TopBar(QWidget *parent)
    : Panel(parent)
{
    QHBoxLayout *lay = new QHBoxLayout(this);
    lay->setContentsMargins(6, 3, 6, 3);
    lay->setSpacing(4);

    lay->addStretch(1);
    QWidget *mid = new QWidget;
    QVBoxLayout *ml = new QVBoxLayout(mid);
    ml->setContentsMargins(0, 0, 0, 0);
    ml->setSpacing(0);
    docLabel = new QLabel;
    docLabel->setObjectName("tmDocLabel");
    docLabel->setAlignment(Qt::AlignCenter);
    docInfo = new QLabel;
    docInfo->setObjectName("tmDocInfo");
    docInfo->setProperty("dim", "true");
    docInfo->setAlignment(Qt::AlignCenter);
    ml->addWidget(docLabel);
    ml->addWidget(docInfo);
    mid->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    lay->addWidget(mid, 3);
    lay->addStretch(1);

    exitBtn = new IconButton(icon("exit"), "Leave Tablet Mode (F9)");
    exitBtn->setObjectName("tmExit");
    connect(exitBtn, &QToolButton::clicked, this, &TopBar::exitRequested);
    lay->addWidget(exitBtn);
}

void TopBar::sync(KisDocument *doc, bool animated)
{
    if (!doc || !doc->image()) {
        docLabel->setText("No image");
        docInfo->setText(QString());
        return;
    }
    QString name = doc->documentInfo()->aboutInfo("title");
    if (name.isEmpty()) name = "[Not Saved]";
    docLabel->setText(name + (doc->isModified() ? " *" : ""));
    KisImageSP img = doc->image();
    QString info = QString::fromUtf8("%1 × %2 px").arg(img->width()).arg(img->height());
    if (animated) {
        info += QString::fromUtf8(" · %1 FPS").arg(img->animationInterface()->framerate());
    }
    docInfo->setText(info);
}

}
