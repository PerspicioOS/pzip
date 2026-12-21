// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include "core/safewriter.h"
#include "core/sources.h"

// Leitura e gravação com a libarchive: ZIP, TAR (com ou sem GZ/XZ/BZ2), GZ/XZ/BZ2 sozinhos e RAR.
namespace pzip::la {

Listing list(const QString &file, Format magic, Context &ctx);

// Os que a libarchive não sabe descompactar voltam em unsupported (o 7-Zip tenta depois)
void extract(const Listing &l, const Selection &sel, SafeWriter &out, Context &ctx, Report &report, QStringList *unsupported);

// Lê a menor entrada protegida; lança WrongPassword se a senha não serve
void checkPassword(const Listing &l, Context &ctx);

// Grava em outFd. level: 0 (sem compactar) a 9
void create(int outFd, const SourceList &src, Format format, int level, Context &ctx, Report &report);

// Copia l para outFd sem os itens de remove e com os de add no fim
void rewrite(int outFd, const Listing &l, const Selection *remove, const SourceList &add, int level, Context &ctx, Report &report);

} // namespace pzip::la
