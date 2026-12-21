// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "core/engine.h"

#include "core/libarchive.h"
#include "core/paths.h"
#include "core/sevenzip.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace pzip {

namespace {

// Saída temporária ao lado do arquivo final: o original só é trocado quando a nova versão está pronta
class TempOutput
{
public:
    explicit TempOutput(const QString &finalPath)
        : m_final(finalPath)
        , m_dir(QFileInfo(finalPath).absolutePath() + QStringLiteral("/.pzip-XXXXXX"))
    {
        if (!m_dir.isValid())
            throw Failure{Err::Io, QStringLiteral("Sem permissão para gravar em “%1”").arg(QFileInfo(finalPath).absolutePath())};
        m_path = m_dir.filePath(QStringLiteral("novo") + suffixOf(formatFromName(finalPath)));
    }
    QString path() const { return m_path; }
    int open()
    {
        m_fd = Fd(::open(QFile::encodeName(m_path).constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666));
        if (!m_fd)
            throw Failure{Err::Io, QStringLiteral("Não foi possível criar o arquivo: %1").arg(QString::fromLocal8Bit(std::strerror(errno)))};
        return m_fd.get();
    }
    void commit(bool overwrite)
    {
        m_fd.reset();
        const QByteArray from = QFile::encodeName(m_path), to = QFile::encodeName(m_final);
        struct stat st{};
        const bool existed = ::stat(to.constData(), &st) == 0;
        if (existed && overwrite)
            ::chmod(from.constData(), st.st_mode & 0777);
        const int r = overwrite ? ::rename(from.constData(), to.constData())
                                : ::renameat2(AT_FDCWD, from.constData(), AT_FDCWD, to.constData(), RENAME_NOREPLACE);
        if (r != 0) {
            if (errno == EINVAL && !existed && ::rename(from.constData(), to.constData()) == 0)
                return;     // sistema de arquivos sem RENAME_NOREPLACE
            if (errno == EEXIST)
                throw Failure{Err::Exists, QStringLiteral("Já existe um arquivo chamado “%1”").arg(QFileInfo(m_final).fileName())};
            throw Failure{Err::Io, QStringLiteral("Não foi possível gravar “%1”: %2")
                              .arg(QFileInfo(m_final).fileName(), QString::fromLocal8Bit(std::strerror(errno)))};
        }
    }

private:
    QString m_final, m_path;
    QTemporaryDir m_dir;
    Fd m_fd;
};

void requireEditable(const Listing &l)
{
    if (!canEdit(l.format))
        throw Failure{Err::Unsupported, QStringLiteral("Arquivos deste tipo só podem ser extraídos")};
    if (!QFileInfo(l.file).isWritable())
        throw Failure{Err::Io, QStringLiteral("Sem permissão para alterar “%1”").arg(QFileInfo(l.file).fileName())};
}

// O 7-Zip troca o arquivo por um novo; as permissões do original são mantidas e, se ele for
// interrompido à força, o temporário dele é apagado
struct KeepOriginal {
    explicit KeepOriginal(const QString &f)
        : file(QFile::encodeName(f)), hadTemp(::access((file + ".tmp").constData(), F_OK) == 0)
    {
        ok = ::stat(file.constData(), &st) == 0;
    }
    ~KeepOriginal()
    {
        if (ok)
            ::chmod(file.constData(), st.st_mode & 0777);
        if (!hadTemp)
            ::unlink((file + ".tmp").constData());
    }
    QByteArray file;
    bool hadTemp, ok = false;
    struct stat st{};
};

bool ascii(const QString &s)
{
    return std::all_of(s.begin(), s.end(), [](QChar c) { return c.unicode() >= 0x20 && c.unicode() < 0x7f; });
}

} // namespace

Listing openArchive(const QString &file, Context &ctx)
{
    const QFileInfo info(file);
    if (!info.exists())
        throw Failure{Err::Io, QStringLiteral("“%1” não existe").arg(info.fileName())};
    if (!info.isFile())
        throw Failure{Err::Invalid, QStringLiteral("“%1” não é um arquivo compactado").arg(info.fileName())};
    const QString real = info.canonicalFilePath();
    const Format magic = formatFromMagic(real);

    if (magic == Format::SevenZip)
        return sz::list(real, magic, ctx);
    if (magic == Format::Unknown) {
        // Sem assinatura conhecida: ainda pode ser um TAR com outro compressor
        try {
            return la::list(real, magic, ctx);
        } catch (const Failure &f) {
            if (f.code == Err::Cancelled)
                throw;
            throw Failure{Err::Unsupported, QStringLiteral("“%1” não é um arquivo compactado que o PZip conheça").arg(info.fileName())};
        }
    }
    try {
        return la::list(real, magic, ctx);
    } catch (const Failure &f) {
        // RAR com os nomes protegidos, ou variação que a libarchive não lê
        if (f.code == Err::Cancelled || (magic != Format::Rar && magic != Format::Zip) || !sz::available())
            throw;
        try {
            return sz::list(real, magic, ctx);
        } catch (const Failure &g) {
            if (magic == Format::Rar || g.code == Err::PasswordNeeded || g.code == Err::WrongPassword || g.code == Err::Cancelled)
                throw;
            throw f;
        }
    }
}

void verifyPassword(const Listing &l, Context &ctx)
{
    if (l.useSevenZip)
        sz::checkPassword(l, ctx);
    else if (l.format == Format::Zip)
        la::checkPassword(l, ctx);
}

Report extractTo(const Listing &l, const Selection &sel, const QString &dest, Context &ctx)
{
    if (l.encrypted && ctx.password.isEmpty())
        for (const Entry &e : l.entries)
            if (e.encrypted && sel.has(e.path))
                throw Failure{Err::PasswordNeeded, QStringLiteral("Este arquivo é protegido por senha")};

    Report report;
    SafeWriter out(dest, l.archiveSize, ctx, report);
    try {
        if (l.useSevenZip) {
            sz::extract(l, sel, out, ctx, report);
        } else {
            QStringList unsupported;
            bool everything = false;
            try {
                la::extract(l, sel, out, ctx, report, &unsupported);
            } catch (const Failure &f) {
                if (f.code != Err::Unsupported || !sz::available())
                    throw;
                everything = true;      // a leitura parou no meio: o 7-Zip refaz tudo
            }
            // RAR em volumes ou com variações que a libarchive lê errado: o 7-Zip refaz, se conseguir
            if (l.format == Format::Rar && !everything && unsupported.isEmpty() && !report.clean() && sz::available()
                && (report.damaged || !report.failed.isEmpty())) {
                Report second;
                std::swap(report, second);
                try {
                    sz::extract(sz::list(l.file, l.format, ctx), sel, out, ctx, report);
                    report.files += second.files;
                } catch (const Failure &f) {
                    if (f.code == Err::Cancelled || f.code == Err::NoSpace)
                        throw;
                    std::swap(report, second);
                }
            } else if (everything || !unsupported.isEmpty()) {
                if (!sz::available())
                    throw Failure{Err::Unsupported, QStringLiteral("Para extrair este arquivo, instale o pacote “7zip”.")};
                // Os nomes seguem a leitura do próprio 7-Zip
                sz::extract(sz::list(l.file, l.format, ctx), everything ? sel : Selection(unsupported), out, ctx, report);
            }
        }
        out.finish();
    } catch (const Failure &) {
        out.rollback();
        throw;
    }
    return report;
}

Report extractHere(const Listing &l, Context &ctx, QString *dest)
{
    const QFileInfo info(l.file);
    QSet<QString> tops;
    for (const Entry &e : l.entries)
        tops.insert(e.path.section(QLatin1Char('/'), 0, 0));
    *dest = info.absolutePath();
    if (tops.size() > 1)
        *dest += QLatin1Char('/') + freeName(info.absolutePath(), stripSuffix(info.fileName()));
    return extractTo(l, {}, *dest, ctx);
}

Report createArchive(const QString &out, const QStringList &sources, Format format, int level, bool overwrite, Context &ctx)
{
    const QFileInfo info(out);
    if (!overwrite && (info.exists() || info.isSymLink()))
        throw Failure{Err::Exists, QStringLiteral("Já existe um arquivo chamado “%1”").arg(info.fileName())};
    if (!ctx.password.isEmpty() && !canEncrypt(format))
        throw Failure{Err::Unsupported, QStringLiteral("Só ZIP e 7Z aceitam senha")};

    Report report;
    const SourceList src = scanSources(sources, {}, info.absoluteFilePath(), ctx, report);
    const bool single = format == Format::Gz || format == Format::Xz || format == Format::Bz2;
    if (single && (src.items.size() != 1 || src.items.front().isDir || src.items.front().isLink))
        throw Failure{Err::Invalid, QStringLiteral("%1 guarda um único arquivo. Para pastas ou vários arquivos, use TAR.%1.")
                                        .arg(formatName(format))};

    TempOutput temp(info.absoluteFilePath());
    switch (format) {
    case Format::SevenZip:
        sz::add(temp.path(), format, src, level, ctx, report);
        break;
    case Format::Zip: case Format::Tar: case Format::TarGz: case Format::TarXz: case Format::TarBz2:
    case Format::Gz: case Format::Xz: case Format::Bz2:
        la::create(temp.open(), src, format, level, ctx, report);
        break;
    default:
        throw Failure{Err::Unsupported, QStringLiteral("O PZip não cria arquivos deste tipo")};
    }
    temp.commit(overwrite);
    return report;
}

Report addTo(const Listing &l, const QStringList &sources, const QString &dir, int level, Context &ctx)
{
    requireEditable(l);
    if (l.encrypted && ctx.password.isEmpty())
        throw Failure{Err::PasswordNeeded, QStringLiteral("Este arquivo é protegido por senha")};

    if (l.encrypted)
        verifyPassword(l, ctx);     // uma senha diferente deixaria o arquivo com duas

    Report report;
    const SourceList src = scanSources(sources, dir, l.file, ctx, report);
    QHash<QString, bool> kinds;
    for (const Entry &e : l.entries)
        kinds.insert(e.path, e.isDir);
    for (const Source &s : src.items)
        if (const auto it = kinds.constFind(s.name); it != kinds.cend() && *it != s.isDir)
            throw Failure{Err::Invalid, QStringLiteral("“%1” já existe no arquivo com outro tipo").arg(s.name)};

    // Num arquivo sem proteção, o que entra também fica sem
    struct Restore {
        QString &target, saved;
        ~Restore() { target = saved; }
    } restore{ctx.password, ctx.password};
    if (!l.encrypted)
        ctx.password.clear();

    // No ZIP, o 7-Zip só aceita senha sem acentos; nesse caso o arquivo é refeito pela libarchive
    if (l.format == Format::SevenZip || (l.format == Format::Zip && sz::available() && ascii(ctx.password))) {
        const KeepOriginal keep(l.file);
        sz::add(l.file, l.format, src, level, ctx, report);
        return report;
    }
    TempOutput temp(l.file);
    la::rewrite(temp.open(), l, nullptr, src, level, ctx, report);
    temp.commit(true);
    return report;
}

void removeFrom(const Listing &l, const Selection &sel, int level, Context &ctx)
{
    requireEditable(l);
    if (l.format == Format::SevenZip || (l.format == Format::Zip && sz::available())) {
        bool done = false;
        try {
            const KeepOriginal keep(l.file);
            sz::remove(l, sel, ctx);
            done = true;
        } catch (const Failure &f) {
            if (f.code != Err::Unsupported || l.format != Format::Zip)
                throw;
        }
        if (done) {
            // O 7-Zip pode ler um nome antigo de outro jeito: confere se saiu mesmo
            const Listing now = openArchive(l.file, ctx);
            if (std::none_of(now.entries.begin(), now.entries.end(), [&](const Entry &e) { return sel.has(e.path); }))
                return;
            if (l.format != Format::Zip)
                throw Failure{Err::Io, QStringLiteral("Alguns itens não puderam ser removidos")};
        }
        if (l.encrypted && ctx.password.isEmpty())
            throw Failure{Err::PasswordNeeded, QStringLiteral("Este arquivo é protegido por senha")};
    }
    Report report;
    TempOutput temp(l.file);
    la::rewrite(temp.open(), l, &sel, {}, level, ctx, report);
    temp.commit(true);
}

} // namespace pzip
