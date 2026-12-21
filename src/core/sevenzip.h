// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include "core/safewriter.h"
#include "core/sources.h"

// Uso do programa 7-Zip (pacote 7zip) para o que a libarchive não faz: 7Z e RAR protegidos,
// e mudanças em ZIP/7Z sem recompactar tudo. A senha vai pela entrada padrão, nunca na linha
// de comando (que qualquer processo do computador pode ver).
namespace pzip::sz {

bool available();
Listing list(const QString &file, Format format, Context &ctx);
void extract(const Listing &l, const Selection &sel, SafeWriter &out, Context &ctx, Report &report);
void checkPassword(const Listing &l, Context &ctx);
void add(const QString &archive, Format format, const SourceList &src, int level, Context &ctx, Report &report);
void remove(const Listing &l, const Selection &sel, Context &ctx);

} // namespace pzip::sz
