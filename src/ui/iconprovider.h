// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once
#include <QQuickImageProvider>

// Entrega ícones do tema do sistema para o QML: source: "image://icon/folder"
class IconProvider : public QQuickImageProvider
{
public:
    IconProvider();
    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) override;
};
