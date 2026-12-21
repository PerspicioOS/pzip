// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "ui/iconprovider.h"

#include <QIcon>

IconProvider::IconProvider()
    : QQuickImageProvider(QQuickImageProvider::Pixmap)
{
}

QPixmap IconProvider::requestPixmap(const QString &id, QSize *size, const QSize &requestedSize)
{
    const int side = requestedSize.isValid() && requestedSize.width() > 0
                         ? requestedSize.width() : 64;

    QIcon icon = QIcon::fromTheme(id);
    if (icon.isNull())
        icon = QIcon::fromTheme(QStringLiteral("text-x-generic"));

    QPixmap pix = icon.pixmap(side, side);
    if (pix.isNull()) {
        // Sem ícone no tema: devolve um quadrado transparente em vez de falhar.
        pix = QPixmap(side, side);
        pix.fill(Qt::transparent);
    }
    if (size)
        *size = pix.size();
    return pix;
}
