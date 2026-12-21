// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include "core/types.h"

namespace pzip {

// Nome vindo de um arquivo compactado -> caminho relativo seguro.
// false = perigoso ("..", nome longo demais). Vazio e true = a própria raiz ("./").
bool safePath(const QString &raw, QString *out);

// O destino do link fica dentro da pasta de extração? (análise do texto; o disco é
// conferido de novo pelo SafeWriter)
bool safeLinkTarget(const QString &linkPath, const QString &target);

// Bytes de um nome antigo, sem marca de UTF-8: UTF-8 se for válido, senão CP850 (Windows)
QString decodeName(const char *bytes);

// Para mostrar: troca controles e marcas de direção que disfarçam a extensão
QString displayName(const QString &name);
// O mesmo, para avisos que aceitam texto formatado: "<" não vira marcação (nem busca imagens)
QString labelName(const QString &name);

Format formatFromName(const QString &fileName);
Format formatFromMagic(const QString &file);
QString suffixOf(Format f);                 // ".tar.gz"
QString formatName(Format f);               // "TAR.GZ"
QString stripSuffix(const QString &fileName);
bool canEdit(Format f);
bool canEncrypt(Format f);

// "nome", "nome (2)", "nome (3)"… que ainda não existe em dir
QString freeName(const QString &dir, const QString &name);

} // namespace pzip
