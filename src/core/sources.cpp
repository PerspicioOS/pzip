// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "core/sources.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

namespace pzip {

namespace {

struct Walker {
    SourceList &list;
    Context &ctx;
    Report &report;
    struct stat excluded{};
    bool hasExcluded = false;

    void visit(const QByteArray &disk, const QString &name)
    {
        ctx.check();
        struct stat st{};
        if (::lstat(disk.constData(), &st) != 0) {
            report.failed << QStringLiteral("%1: não encontrado").arg(QFile::decodeName(disk));
            return;
        }
        if (hasExcluded && st.st_dev == excluded.st_dev && st.st_ino == excluded.st_ino)
            return;
        Source s;
        s.disk = disk;
        s.name = name;
        s.mtime = st.st_mtime;
        s.mode = st.st_mode & 0777;
        if (S_ISLNK(st.st_mode)) {
            s.isLink = true;
        } else if (S_ISREG(st.st_mode)) {
            if (::access(disk.constData(), R_OK) != 0) {
                report.failed << QStringLiteral("%1: sem permissão de leitura").arg(name);
                return;
            }
            s.size = st.st_size;
            list.total += st.st_size;
        } else if (S_ISDIR(st.st_mode)) {
            s.isDir = true;
        } else {
            report.failed << QStringLiteral("%1: tipo especial, não pode ser compactado").arg(name);
            return;
        }
        list.items.push_back(s);
        if (!s.isDir)
            return;

        DIR *d = ::opendir(disk.constData());
        if (!d) {
            report.failed << QStringLiteral("%1: sem permissão de leitura").arg(name);
            return;
        }
        std::vector<QByteArray> names;
        while (const dirent *e = ::readdir(d)) {
            const QByteArray n(e->d_name);
            if (n != "." && n != ".." && !n.startsWith(".pzip-"))
                names.push_back(n);
        }
        ::closedir(d);
        std::sort(names.begin(), names.end());
        for (const QByteArray &n : names)
            visit(disk + '/' + n, name + QLatin1Char('/') + QFile::decodeName(n));
    }
};

} // namespace

SourceList scanSources(const QStringList &paths, const QString &prefix, const QString &exclude,
                       Context &ctx, Report &report)
{
    SourceList list;
    Walker w{list, ctx, report};
    w.hasExcluded = !exclude.isEmpty() && ::lstat(QFile::encodeName(exclude).constData(), &w.excluded) == 0;
    QSet<QString> tops;
    for (const QString &p : paths) {
        const QString abs = QDir::cleanPath(QDir::current().absoluteFilePath(p));
        const QString base = QFileInfo(abs).fileName();
        if (base.isEmpty())
            throw Failure{Err::Invalid, QStringLiteral("Não é possível compactar “%1”").arg(p)};
        if (tops.contains(base))
            throw Failure{Err::Invalid, QStringLiteral("Há dois itens chamados “%1”. Compacte um de cada vez.").arg(base)};
        tops.insert(base);
        w.visit(QFile::encodeName(abs), prefix.isEmpty() ? base : prefix + QLatin1Char('/') + base);
    }
    if (list.items.empty())
        throw Failure{Err::Io, report.failed.isEmpty() ? QStringLiteral("Nada para compactar") : report.failed.constFirst()};
    return list;
}

} // namespace pzip
