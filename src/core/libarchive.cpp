// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "core/libarchive.h"

#include "core/paths.h"

#include <QFile>
#include <QFileInfo>

#include <archive.h>
#include <archive_entry.h>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <zlib.h>

namespace pzip::la {

namespace {

constexpr size_t kBlock = 256 * 1024;
constexpr size_t kMaxEntries = 1000000;
constexpr qint64 kCountUpTo = 64 * 1024 * 1024;     // .gz sozinho até este tamanho: o tamanho real é medido

using EntryPtr = std::unique_ptr<archive_entry, decltype(&archive_entry_free)>;

QString text(archive *a) { return QString::fromLocal8Bit(archive_error_string(a)); }

QString pick(const char *utf8, const char *raw)
{
    return utf8 ? QString::fromUtf8(utf8) : raw ? decodeName(raw) : QString();
}
QString rawPath(archive_entry *e) { return pick(archive_entry_pathname_utf8(e), archive_entry_pathname(e)); }

// Traduz o erro da libarchive; senha e formato sem suporte têm tratamento próprio
Failure failure(archive *a, bool hasPassword)
{
    const QString t = text(a);
    if (t.contains(QLatin1String("passphrase"), Qt::CaseInsensitive))
        return hasPassword ? Failure{Err::WrongPassword, QStringLiteral("Senha incorreta")}
                           : Failure{Err::PasswordNeeded, QStringLiteral("Este arquivo é protegido por senha")};
    if (t.contains(QLatin1String("encrypt"), Qt::CaseInsensitive) || t.contains(QLatin1String("unsupported"), Qt::CaseInsensitive)
        || t.contains(QLatin1String("not supported"), Qt::CaseInsensitive))
        return {Err::Unsupported, QStringLiteral("Recurso sem suporte neste arquivo (%1)").arg(t)};
    if (archive_errno(a) == ENOMEM)
        return {Err::Io, QStringLiteral("Memória insuficiente para ler este arquivo")};
    return {Err::Corrupt, QStringLiteral("Arquivo danificado ou incompleto (%1)").arg(t)};
}

// Descompactação separada da leitura do TAR, por dois motivos: a libarchive não confere a soma de
// verificação do GZIP (a zlib confere), e ela para no fim do TAR, sem chegar à soma final do arquivo.
class Decoder
{
public:
    virtual ~Decoder() = default;
    virtual la_ssize_t read(const void **data) = 0;     // 0 = fim; lança Failure se houver dano
    virtual qint64 position() const = 0;
};

class GzipDecoder : public Decoder
{
public:
    explicit GzipDecoder(const QString &file)
        : m_f(gzopen(QFile::encodeName(file).constData(), "rbe")), m_buf(kBlock)
    {
        if (!m_f)
            throw Failure{Err::Io, QStringLiteral("Não foi possível abrir o arquivo")};
        gzbuffer(m_f, kBlock);
    }
    ~GzipDecoder() override { gzclose(m_f); }
    la_ssize_t read(const void **data) override
    {
        const int n = gzread(m_f, m_buf.data(), unsigned(m_buf.size()));
        int code = Z_OK;
        gzerror(m_f, &code);
        if (n < 0 || (code != Z_OK && code != Z_STREAM_END))
            throw Failure{Err::Corrupt, QStringLiteral("Arquivo danificado ou incompleto")};
        *data = m_buf.data();
        return n;
    }
    qint64 position() const override { return gzoffset(m_f); }

private:
    gzFile m_f;
    std::vector<char> m_buf;
};

class FilterDecoder : public Decoder      // XZ e BZIP2
{
public:
    explicit FilterDecoder(const QString &file) : m_a(archive_read_new())
    {
        archive_read_support_filter_xz(m_a);
        archive_read_support_filter_bzip2(m_a);
        archive_read_support_format_raw(m_a);
        archive_entry *e;
        if (archive_read_open_filename(m_a, QFile::encodeName(file).constData(), kBlock) != ARCHIVE_OK
            || archive_read_next_header(m_a, &e) < ARCHIVE_WARN) {
            archive_read_free(m_a);
            throw Failure{Err::Corrupt, QStringLiteral("Arquivo danificado ou incompleto")};
        }
    }
    ~FilterDecoder() override { archive_read_free(m_a); }
    la_ssize_t read(const void **data) override
    {
        size_t n = 0;
        la_int64_t off;
        const int r = archive_read_data_block(m_a, data, &n, &off);
        if (r == ARCHIVE_EOF)
            return 0;
        if (r != ARCHIVE_OK)
            throw Failure{Err::Corrupt, QStringLiteral("Arquivo danificado ou incompleto (%1)").arg(text(m_a))};
        return la_ssize_t(n);
    }
    qint64 position() const override { return archive_filter_bytes(m_a, -1); }

private:
    archive *m_a;
};

class Reader
{
public:
    Reader(const QString &file, Format magic, const Context &ctx, bool rawOnly = false)
        : m_a(archive_read_new())
        , m_hasPassword(!ctx.password.isEmpty())
        , m_size(qMax<qint64>(QFileInfo(file).size(), 1))
    {
        switch (magic) {
        case Format::Zip: archive_read_support_format_zip_seekable(m_a); break;
        case Format::Rar:
            archive_read_support_format_rar(m_a);
            archive_read_support_format_rar5(m_a);
            break;
        case Format::Gz: case Format::Xz: case Format::Bz2:
            try {
                if (magic == Format::Gz)
                    m_decoder = std::make_unique<GzipDecoder>(file);
                else
                    m_decoder = std::make_unique<FilterDecoder>(file);
            } catch (...) {
                archive_read_free(m_a);
                throw;
            }
            archive_read_support_format_raw(m_a);
            if (!rawOnly) {
                archive_read_support_format_tar(m_a);
                archive_read_support_format_gnutar(m_a);
            }
            break;
        default:
            archive_read_support_filter_all(m_a);
            archive_read_support_format_tar(m_a);
            archive_read_support_format_gnutar(m_a);
            break;
        }
        if (m_hasPassword)
            archive_read_add_passphrase(m_a, ctx.password.toUtf8().constData());
        const int opened = m_decoder ? archive_read_open(m_a, this, nullptr, &Reader::pull, nullptr)
                                     : archive_read_open_filename(m_a, QFile::encodeName(file).constData(), kBlock);
        if (opened != ARCHIVE_OK) {
            const Failure f = failure(m_a, m_hasPassword);
            archive_read_free(m_a);
            throw f;
        }
    }
    ~Reader() { archive_read_free(m_a); }
    Reader(const Reader &) = delete;

    bool next(archive_entry **e)
    {
        const int r = archive_read_next_header(m_a, e);
        if (r == ARCHIVE_EOF)
            return false;
        if (r < ARCHIVE_WARN)
            throw failure(m_a, m_hasPassword);
        return true;
    }
    archive *get() const { return m_a; }
    bool hasPassword() const { return m_hasPassword; }
    double position() const
    {
        const qint64 p = m_decoder ? m_decoder->position() : archive_filter_bytes(m_a, -1);
        return qMin(1.0, double(p) / double(m_size));
    }
    // Lê até o fim de verdade, onde fica a soma de verificação
    void verifyEnd(const Context &ctx)
    {
        const void *data;
        while (m_decoder && m_decoder->read(&data) > 0)
            ctx.check();
    }
    bool isRaw() const { return (archive_format(m_a) & ARCHIVE_FORMAT_BASE_MASK) == ARCHIVE_FORMAT_RAW; }

private:
    static la_ssize_t pull(archive *a, void *self, const void **data)
    {
        try {
            return static_cast<Reader *>(self)->m_decoder->read(data);
        } catch (const Failure &f) {
            archive_set_error(a, EINVAL, "%s", f.text.toUtf8().constData());
            return -1;
        }
    }
    archive *m_a;
    std::unique_ptr<Decoder> m_decoder;
    bool m_hasPassword;
    qint64 m_size;
};

// Nome da única entrada de um .gz/.xz/.bz2: o do próprio arquivo, sem a extensão
QString singleName(const QString &file) { return stripSuffix(QFileInfo(file).fileName()); }

Format realFormat(const Reader &r, Format magic)
{
    switch (magic) {
    case Format::Zip: case Format::Rar: return magic;
    case Format::Gz: return r.isRaw() ? Format::Gz : Format::TarGz;
    case Format::Xz: return r.isRaw() ? Format::Xz : Format::TarXz;
    case Format::Bz2: return r.isRaw() ? Format::Bz2 : Format::TarBz2;
    default: return archive_filter_code(r.get(), 0) == ARCHIVE_FILTER_NONE ? Format::Tar : Format::TarOther;
    }
}

qint64 drain(Reader &r, const Context &ctx)
{
    qint64 total = 0;
    const void *buf;
    size_t n;
    la_int64_t off;
    for (;;) {
        ctx.check();
        const int c = archive_read_data_block(r.get(), &buf, &n, &off);
        if (c == ARCHIVE_EOF)
            return total;
        if (c != ARCHIVE_OK)
            throw failure(r.get(), r.hasPassword());
        total = off + qint64(n);
    }
}

// ---------- Gravação ----------

class Writer
{
public:
    Writer(int fd, Format format, int level, const Context &ctx)
        : m_a(archive_write_new())
    {
        const QByteArray lv = QByteArray::number(level);
        const auto ok = [this](int r) {
            if (r < ARCHIVE_WARN) {
                const Failure f{Err::Unsupported, text(m_a)};
                archive_write_free(m_a);
                m_a = nullptr;
                throw f;
            }
        };
        switch (format) {
        case Format::Zip:
            ok(archive_write_set_format_zip(m_a));
            archive_write_set_format_option(m_a, "zip", "hdrcharset", "UTF-8");
            if (level == 0)
                ok(archive_write_set_format_option(m_a, "zip", "compression", "store"));
            else
                ok(archive_write_set_format_option(m_a, "zip", "compression-level", lv.constData()));
            if (!ctx.password.isEmpty()) {
                ok(archive_write_set_format_option(m_a, "zip", "encryption", "aes256"));
                ok(archive_write_set_passphrase(m_a, ctx.password.toUtf8().constData()));
            }
            break;
        case Format::Gz: case Format::Xz: case Format::Bz2:
            ok(archive_write_set_format_raw(m_a));
            break;
        default:
            ok(archive_write_set_format_pax_restricted(m_a));
            archive_write_set_format_option(m_a, "pax", "hdrcharset", "UTF-8");
        }
        switch (format) {
        case Format::Gz: case Format::TarGz:
            ok(archive_write_add_filter_gzip(m_a));
            ok(archive_write_set_filter_option(m_a, "gzip", "compression-level", lv.constData()));
            archive_write_set_filter_option(m_a, "gzip", "timestamp", nullptr);
            break;
        case Format::Xz: case Format::TarXz: {
            ok(archive_write_add_filter_xz(m_a));
            ok(archive_write_set_filter_option(m_a, "xz", "compression-level", lv.constData()));
            // Cada thread do XZ usa bastante memória: no máximo 4, e uma só no nível máximo
            const unsigned t = level >= 8 ? 1 : std::clamp(std::thread::hardware_concurrency(), 1u, 4u);
            archive_write_set_filter_option(m_a, "xz", "threads", QByteArray::number(t).constData());
            break;
        }
        case Format::Bz2: case Format::TarBz2:
            ok(archive_write_add_filter_bzip2(m_a));
            ok(archive_write_set_filter_option(m_a, "bzip2", "compression-level", QByteArray::number(qMax(1, level)).constData()));
            break;
        default: break;
        }
        archive_write_set_bytes_in_last_block(m_a, 1);
        ok(archive_write_open_fd(m_a, fd));
    }
    ~Writer()
    {
        if (m_a) {
            archive_write_fail(m_a);
            archive_write_free(m_a);
        }
    }
    Writer(const Writer &) = delete;

    void header(archive_entry *e) { check(archive_write_header(m_a, e)); }
    void data(const void *p, size_t n)
    {
        const char *c = static_cast<const char *>(p);
        while (n > 0) {
            const la_ssize_t w = archive_write_data(m_a, c, n);
            if (w <= 0)
                check(ARCHIVE_FATAL);
            c += w;
            n -= size_t(w);
        }
    }
    void endEntry() { check(archive_write_finish_entry(m_a)); }
    void close()
    {
        check(archive_write_close(m_a));
        archive_write_free(m_a);
        m_a = nullptr;
    }

private:
    void check(int r)
    {
        if (r >= ARCHIVE_WARN)
            return;
        if (archive_errno(m_a) == ENOSPC || archive_errno(m_a) == EDQUOT)
            throw Failure{Err::NoSpace, QStringLiteral("Não há espaço suficiente no disco")};
        throw Failure{Err::Io, QStringLiteral("Erro ao gravar o arquivo compactado (%1)").arg(text(m_a))};
    }
    archive *m_a;
};

struct Progress {
    const Context &ctx;
    double from, span;
    qint64 total;
    qint64 done = 0;
    void add(qint64 n)
    {
        ctx.check();
        done += n;
        ctx.report(total > 0 ? from + span * qMin(1.0, double(done) / double(total)) : -1);
    }
};

void writeSources(Writer &w, const SourceList &src, Progress &progress, Report &report)
{
    std::vector<char> buf(kBlock);
    for (const Source &s : src.items) {
        progress.add(0);
        EntryPtr e(archive_entry_new(), archive_entry_free);
        archive_entry_set_pathname_utf8(e.get(), (s.isDir ? s.name + QLatin1Char('/') : s.name).toUtf8().constData());
        archive_entry_copy_pathname(e.get(), (s.isDir ? s.name + QLatin1Char('/') : s.name).toUtf8().constData());
        archive_entry_set_mtime(e.get(), s.mtime, 0);
        // Sem nome de usuário, grupo ou atributos estendidos: não dizem respeito a quem recebe
        archive_entry_set_perm(e.get(), mode_t(s.mode));
        if (s.isDir) {
            archive_entry_set_filetype(e.get(), AE_IFDIR);
            w.header(e.get());
            continue;
        }
        if (s.isLink) {
            QByteArray target(4096, '\0');
            const ssize_t n = ::readlink(s.disk.constData(), target.data(), size_t(target.size()));
            if (n <= 0) {
                report.failed << QStringLiteral("%1: link ilegível").arg(s.name);
                continue;
            }
            target.truncate(n);
            archive_entry_set_filetype(e.get(), AE_IFLNK);
            archive_entry_set_size(e.get(), 0);
            archive_entry_copy_symlink(e.get(), target.constData());
            w.header(e.get());
            continue;
        }
        const Fd fd(::open(s.disk.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC));
        struct stat st{};
        if (!fd || ::fstat(fd.get(), &st) != 0 || !S_ISREG(st.st_mode)) {
            report.failed << QStringLiteral("%1: não foi possível ler").arg(s.name);
            continue;
        }
        archive_entry_set_filetype(e.get(), AE_IFREG);
        archive_entry_set_size(e.get(), st.st_size);
        w.header(e.get());
        qint64 left = st.st_size;
        bool changed = false;
        while (left > 0) {
            ssize_t n = ::read(fd.get(), buf.data(), size_t(qMin<qint64>(left, qint64(buf.size()))));
            if (n < 0 && errno == EINTR)
                continue;
            if (n <= 0) {       // encolheu durante a leitura: completa com zeros e avisa
                changed = true;
                n = ssize_t(qMin<qint64>(left, qint64(buf.size())));
                std::fill_n(buf.begin(), n, '\0');
            }
            w.data(buf.data(), size_t(n));
            left -= n;
            progress.add(n);
        }
        w.endEntry();
        if (changed)
            report.failed << QStringLiteral("%1: mudou ou ficou ilegível durante a leitura").arg(s.name);
        else
            ++report.files;
    }
}


bool isSingle(Format f) { return f == Format::Gz || f == Format::Xz || f == Format::Bz2; }

Listing read(const QString &file, Format magic, Context &ctx, bool rawOnly)
{
    Listing l;
    l.file = file;
    l.format = magic;
    l.archiveSize = QFileInfo(file).size();
    Reader r(file, magic, ctx, rawOnly);
    archive_entry *e;
    while (r.next(&e)) {
        ctx.check();
        ctx.report(r.position());
        if (l.entries.size() >= kMaxEntries)
            throw Failure{Err::Unsupported, QStringLiteral("O arquivo tem mais de um milhão de itens")};
        Entry it;
        it.raw = r.isRaw() ? singleName(file) : rawPath(e);
        it.encrypted = archive_entry_is_encrypted(e) != 0;
        l.encrypted |= it.encrypted;
        if (!safePath(it.raw, &it.path)) {
            ++l.blocked;
            continue;
        }
        if (it.path.isEmpty())
            continue;
        it.isDir = archive_entry_filetype(e) == AE_IFDIR;
        it.isLink = archive_entry_filetype(e) == AE_IFLNK;
        it.linkTarget = pick(archive_entry_symlink_utf8(e), archive_entry_symlink(e));
        it.mtime = archive_entry_mtime_is_set(e) ? archive_entry_mtime(e) : 0;
        it.size = archive_entry_size_is_set(e) ? archive_entry_size(e) : r.isRaw() ? -1 : 0;
        if (r.isRaw() && l.archiveSize <= kCountUpTo)
            it.size = drain(r, ctx);
        l.totalSize += qMax<qint64>(it.size, 0);
        l.entries.push_back(std::move(it));
    }
    l.format = realFormat(r, magic);
    // RAR protegido: a libarchive lista, mas não decifra
    if (l.format == Format::Rar && l.encrypted)
        l.useSevenZip = true;
    return l;
}

} // namespace

Listing list(const QString &file, Format magic, Context &ctx)
{
    Listing l = read(file, magic, ctx, false);
    // Um arquivo comum que começa com zeros (imagem de disco) parece um TAR vazio
    if (isSingle(magic) && l.entries.empty() && l.blocked == 0 && isSingle(formatFromName(file)))
        l = read(file, magic, ctx, true);
    return l;
}

void extract(const Listing &l, const Selection &sel, SafeWriter &out, Context &ctx, Report &report, QStringList *unsupported)
{
    qint64 total = 0;
    for (const Entry &e : l.entries)
        if (sel.has(e.path))
            total += qMax<qint64>(e.size, 0);
    out.checkDeclared(total);

    const Format magic = l.format == Format::Zip || l.format == Format::Rar ? l.format : formatFromMagic(l.file);
    Reader r(l.file, magic, ctx, isSingle(l.format));
    const bool byBytes = l.format == Format::Zip && total > 0;   // no ZIP a posição de leitura salta
    qint64 done = 0;
    archive_entry *e;
    try {
        while (r.next(&e)) {
            ctx.check();
            const QString raw = r.isRaw() ? singleName(l.file) : rawPath(e);
            QString path;
            if (!safePath(raw, &path)) {
                if (sel.all())
                    report.blocked << QStringLiteral("%1: caminho para fora da pasta").arg(displayName(raw));
                continue;
            }
            if (path.isEmpty() || !sel.has(path))
                continue;
            const int mode = int(archive_entry_perm(e));
            const qint64 mtime = archive_entry_mtime_is_set(e) ? archive_entry_mtime(e) : 0;
            const QString hard = pick(archive_entry_hardlink_utf8(e), archive_entry_hardlink(e));
            if (!hard.isEmpty()) {
                QString target;
                if (safePath(hard, &target))
                    out.addHardlink(path, target);
                else
                    report.blocked << QStringLiteral("%1: link para fora da pasta").arg(path);
                continue;
            }
            switch (archive_entry_filetype(e)) {
            case AE_IFDIR: out.makeDir(path, mode, mtime); continue;
            case AE_IFLNK: out.addSymlink(path, pick(archive_entry_symlink_utf8(e), archive_entry_symlink(e))); continue;
            case AE_IFREG: case 0: break;
            default:
                report.blocked << QStringLiteral("%1: tipo especial de arquivo").arg(path);
                continue;
            }
            if (!out.beginFile(path, r.isRaw() ? 0 : mode, mtime))
                continue;
            const void *buf;
            size_t n;
            la_int64_t off;
            int c;
            while ((c = archive_read_data_block(r.get(), &buf, &n, &off)) == ARCHIVE_OK) {
                ctx.check();
                out.write(buf, n, off);
                done += qint64(n);
                ctx.report(byBytes ? qMin(1.0, double(done) / double(total)) : r.position());
            }
            if (c == ARCHIVE_EOF) {
                out.endFile(archive_entry_size_is_set(e) ? archive_entry_size(e) : 0);
                continue;
            }
            // Erro (inclusive soma de verificação errada): o arquivo incompleto não fica no disco
            out.abortFile();
            const Failure f = failure(r.get(), r.hasPassword());
            if (f.code == Err::PasswordNeeded || f.code == Err::WrongPassword)
                throw f;
            if (f.code == Err::Unsupported)
                *unsupported << path;
            else
                report.failed << QStringLiteral("%1: danificado").arg(path);
            if (c == ARCHIVE_FATAL)
                throw f;
        }
        r.verifyEnd(ctx);
    } catch (const Failure &f) {
        // Arquivo cortado ou danificado: o que saiu inteiro é aproveitado
        if (f.code != Err::Corrupt)
            throw;
        report.damaged = true;
    }
}

void checkPassword(const Listing &l, Context &ctx)
{
    const Entry *best = nullptr;
    for (const Entry &e : l.entries)
        if (e.encrypted && !e.isDir && e.size > 0 && (!best || e.size < best->size))
            best = &e;
    if (!best)
        return;
    Reader r(l.file, l.format, ctx);
    archive_entry *e;
    while (r.next(&e)) {
        ctx.check();
        if (rawPath(e) != best->raw)
            continue;
        try {
            drain(r, ctx);
        } catch (const Failure &f) {
            // Na criptografia antiga do ZIP, 1 em 256 senhas erradas só aparece como dado inválido
            if (f.code == Err::Corrupt)
                throw Failure{Err::WrongPassword, QStringLiteral("Senha incorreta")};
            if (f.code != Err::Unsupported)
                throw;
        }
        return;
    }
}

void create(int outFd, const SourceList &src, Format format, int level, Context &ctx, Report &report)
{
    Writer w(outFd, format, level, ctx);
    Progress p{ctx, 0, 1, src.total};
    writeSources(w, src, p, report);
    w.close();
}

void rewrite(int outFd, const Listing &l, const Selection *remove, const SourceList &add, int level, Context &ctx, Report &report)
{
    QSet<QString> replaced;
    for (const Source &s : add.items)
        if (!s.isDir)
            replaced.insert(s.name);
    QSet<QString> dirs;
    for (const Entry &e : l.entries)
        if (e.isDir)
            dirs.insert(e.path);

    Context plain;      // só para o Writer: sem senha quando o original não tem
    if (l.encrypted)
        plain.password = ctx.password;
    Writer w(outFd, l.format, level, plain);
    Reader r(l.file, l.format == Format::Zip ? l.format : formatFromMagic(l.file), ctx);
    const double span = add.total > 0 ? 0.5 : 1.0;
    archive_entry *e;
    while (r.next(&e)) {
        ctx.check();
        ctx.report(span * r.position());
        const QString raw = rawPath(e);
        QString path;
        if (safePath(raw, &path) && ((remove && remove->has(path)) || replaced.contains(path)))
            continue;
        EntryPtr copy(archive_entry_clone(e), archive_entry_free);
        if (!archive_entry_pathname_utf8(e))
            archive_entry_copy_pathname(copy.get(), raw.toUtf8().constData());
        w.header(copy.get());
        const void *buf;
        size_t n;
        la_int64_t off, pos = 0;
        int c;
        static const std::vector<char> zeros(kBlock);
        while ((c = archive_read_data_block(r.get(), &buf, &n, &off)) == ARCHIVE_OK) {
            ctx.check();
            for (; pos < off; pos += qMin<qint64>(off - pos, kBlock))
                w.data(zeros.data(), size_t(qMin<qint64>(off - pos, kBlock)));
            w.data(buf, n);
            pos = off + qint64(n);
        }
        if (c != ARCHIVE_EOF)
            throw failure(r.get(), r.hasPassword());
        w.endEntry();
    }
    r.verifyEnd(ctx);
    SourceList fresh;
    fresh.total = add.total;
    for (const Source &s : add.items)
        if (!s.isDir || !dirs.contains(s.name))
            fresh.items.push_back(s);
    Progress p{ctx, 1 - span, span, add.total};
    writeSources(w, fresh, p, report);
    w.close();
}

} // namespace pzip::la
