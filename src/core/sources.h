// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include "core/types.h"

namespace pzip {

// Arquivo ou pasta do disco que vai entrar num arquivo compactado
struct Source {
    QByteArray disk;        // caminho absoluto
    QString name;           // nome dentro do arquivo
    qint64 size = 0;
    qint64 mtime = 0;
    int mode = 0;
    bool isDir = false;
    bool isLink = false;
};

struct SourceList {
    std::vector<Source> items;
    qint64 total = 0;
};

// Percorre os itens escolhidos sem seguir links. Itens especiais (dispositivos, soquetes) e sem
// permissão de leitura ficam de fora e entram no relatório. exclude = o próprio arquivo de saída.
SourceList scanSources(const QStringList &paths, const QString &prefix, const QString &exclude,
                       Context &ctx, Report &report);

} // namespace pzip
