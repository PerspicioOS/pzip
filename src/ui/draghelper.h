// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once
#include <QObject>
#include <QQuickItem>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

// Arrasto "de verdade" do sistema: permite soltar arquivos em outra janela do Fine
// ou em outros programas (Dolphin, navegador, e-mail...).
class DragHelper : public QObject
{
    Q_OBJECT
    QML_ELEMENT

public:
    explicit DragHelper(QObject *parent = nullptr);

    // Bloqueia até o arrasto terminar. Devolve a ação feita (Qt::DropAction); 0 = cancelado.
    Q_INVOKABLE int start(QQuickItem *source, const QStringList &urls, const QString &label);
};
