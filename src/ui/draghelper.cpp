// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
// Baseado no DragHelper do Fine 0.1.4; aqui só copia (o original fica no arquivo compactado).
#include "ui/draghelper.h"

#include <QDrag>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QMimeData>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <QUrl>

namespace {

// Etiqueta arredondada com o nome do item (ou "N itens"), na cor de destaque do sistema
QPixmap badge(const QString &text)
{
    QFont font = QGuiApplication::font();
    font.setPixelSize(13);
    font.setWeight(QFont::DemiBold);
    const QFontMetrics fm(font);

    const int w = qMax(110, qMin(320, fm.horizontalAdvance(text) + 32));
    const int h = 36;
    const qreal dpr = qMax<qreal>(1.0, QGuiApplication::primaryScreen()
                                           ? QGuiApplication::primaryScreen()->devicePixelRatio() : 1.0);

    QPixmap pix(int(w * dpr), int(h * dpr));
    pix.setDevicePixelRatio(dpr);
    pix.fill(Qt::transparent);

    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing);
    const QPalette pal = QGuiApplication::palette();
    QColor bg = pal.color(QPalette::Highlight);
    bg.setAlpha(235);
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(QRectF(0, 0, w, h), h / 2.0, h / 2.0);
    p.setPen(pal.color(QPalette::HighlightedText));
    p.setFont(font);
    p.drawText(QRectF(0, 0, w, h), Qt::AlignCenter, fm.elidedText(text, Qt::ElideMiddle, w - 24));
    return pix;
}

} // namespace

DragHelper::DragHelper(QObject *parent)
    : QObject(parent)
{
}

int DragHelper::start(QQuickItem *source, const QStringList &urls, const QString &label)
{
    if (!source || urls.isEmpty())
        return 0;

    QList<QUrl> list;
    for (const QString &u : urls)
        list << QUrl::fromEncoded(u.toLatin1());

    auto *mime = new QMimeData;
    mime->setUrls(list);

    auto *drag = new QDrag(source->window() ? static_cast<QObject *>(source->window())
                                            : static_cast<QObject *>(source));
    drag->setMimeData(mime);
    const QPixmap pix = badge(label);
    drag->setPixmap(pix);
    drag->setHotSpot(QPoint(pix.width() / int(pix.devicePixelRatio()) / 2,
                            pix.height() / int(pix.devicePixelRatio()) / 2));

    return int(drag->exec(Qt::CopyAction, Qt::CopyAction));
}
