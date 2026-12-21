// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include "core/types.h"

// Operações completas, independentes da interface. Escolhe entre libarchive e 7-Zip.
// Todas rodam na thread de quem chama e avisam erros com Failure.
namespace pzip {

Listing openArchive(const QString &file, Context &ctx);
void verifyPassword(const Listing &l, Context &ctx);

Report extractTo(const Listing &l, const Selection &sel, const QString &dest, Context &ctx);

// "Extrair aqui": um único item no topo sai direto na pasta; vários vão para uma pasta nova com o
// nome do arquivo. Devolve em dest onde ficou.
Report extractHere(const Listing &l, Context &ctx, QString *dest);

Report createArchive(const QString &out, const QStringList &sources, Format format, int level, bool overwrite, Context &ctx);
Report addTo(const Listing &l, const QStringList &sources, const QString &dir, int level, Context &ctx);
void removeFrom(const Listing &l, const Selection &sel, int level, Context &ctx);

} // namespace pzip
