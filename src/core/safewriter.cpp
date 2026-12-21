// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "core/safewriter.h"

#include "core/paths.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <utility>

namespace pzip {

namespace {

constexpr qint64 kMiB = 1024 * 1024;
constexpr qint64 kLargeFrom = 1024 * kMiB;      // abaixo de 1 GiB nunca é suspeito
constexpr qint64 kLargeRatio = 200;             // vezes o tamanho do arquivo compactado
constexpr qint64 kReserve = 200 * kMiB;         // sempre sobra isto no disco

QString reason(int e) { return QString::fromLocal8Bit(std::strerror(e)); }

QByteArray dirPart(const QByteArray &p)
{
    const qsizetype i = p.lastIndexOf('/');
    return i < 0 ? QByteArray() : p.left(i);
}
QByteArray namePart(const QByteArray &p) { return p.mid(p.lastIndexOf('/') + 1); }

void setTimes(int dirFd, const char *name, qint64 mtime)
{
    if (mtime <= 0)
        return;
    const timespec t[2] = {{0, UTIME_OMIT}, {time_t(mtime), 0}};
    utimensat(dirFd, name, t, AT_SYMLINK_NOFOLLOW);
}

} // namespace

void Fd::reset()
{
    if (m_fd >= 0)
        ::close(m_fd);
    m_fd = -1;
}

Fd openDirNoFollow(int base, const QByteArray &rel)
{
    Fd cur(::openat(base, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (rel.isEmpty())
        return cur;
    for (const QByteArray &c : rel.split('/')) {
        if (!cur)
            break;
        cur = Fd(::openat(cur.get(), c.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    }
    return cur;
}

SafeWriter::SafeWriter(const QString &dest, qint64 archiveSize, Context &ctx, Report &report)
    : m_dest(QDir::cleanPath(QDir(dest).absolutePath()))
    , m_ctx(ctx)
    , m_report(report)
    , m_archiveSize(qMax<qint64>(archiveSize, 1))
{
    const QByteArray d = QFile::encodeName(m_dest);
    m_baseCreated = !QFileInfo::exists(m_dest);
    if (!QDir().mkpath(m_dest))
        throw Failure{Err::Io, QStringLiteral("Não foi possível criar a pasta “%1”").arg(m_dest)};
    m_base = Fd(::open(d.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (!m_base || ::faccessat(m_base.get(), ".", W_OK | X_OK, AT_EACCESS) != 0)
        throw Failure{Err::Io, QStringLiteral("Sem permissão para gravar em “%1”").arg(m_dest)};
}

SafeWriter::~SafeWriter() { abortFile(); }

void SafeWriter::checkSpace()
{
    struct statvfs v{};
    if (::fstatvfs(m_base.get(), &v) == 0 && qint64(v.f_bavail) * qint64(v.f_frsize) < kReserve)
        throw Failure{Err::NoSpace, QStringLiteral("Não há espaço suficiente no disco")};
}

void SafeWriter::checkDeclared(qint64 total)
{
    if (!m_ctx.allowLarge && total > kLargeFrom && total / m_archiveSize > kLargeRatio)
        throw Failure{Err::Suspicious, QStringLiteral("O conteúdo é %1 vezes maior que o arquivo compactado, o que é "
                                                      "comum em arquivos feitos para encher o disco.").arg(total / m_archiveSize)};
    struct statvfs v{};
    if (::fstatvfs(m_base.get(), &v) == 0 && total > qint64(v.f_bavail) * qint64(v.f_frsize) - kReserve)
        throw Failure{Err::NoSpace, QStringLiteral("Não há espaço suficiente no disco para extrair")};
}

// O cabeçalho pode mentir: os bytes que saem de verdade também são contados
void SafeWriter::count(qint64 bytes)
{
    m_total += bytes;
    m_sinceCheck += bytes;
    if (!m_ctx.allowLarge && m_total > kLargeFrom && m_total / m_archiveSize > kLargeRatio)
        throw Failure{Err::Suspicious, QStringLiteral("O conteúdo já passou de %1 vezes o tamanho do arquivo compactado, o que é "
                                                      "comum em arquivos feitos para encher o disco.").arg(kLargeRatio)};
    if (m_sinceCheck > 32 * kMiB) {
        m_sinceCheck = 0;
        checkSpace();
    }
}

void SafeWriter::fail(const QString &path, int error)
{
    if (error == ENOSPC || error == EDQUOT)
        throw Failure{Err::NoSpace, QStringLiteral("Não há espaço suficiente no disco")};
    if (error == EROFS || error == EIO)
        throw Failure{Err::Io, QStringLiteral("Erro ao gravar no disco: %1").arg(reason(error))};
    if (error == ELOOP)
        m_report.blocked << QStringLiteral("%1: o caminho passa por um link").arg(path);
    else
        m_report.failed << QStringLiteral("%1: %2").arg(path, reason(error));
}

int SafeWriter::parentOf(const QByteArray &path)
{
    const QByteArray dir = dirPart(path);
    if (m_parent && dir == m_parentPath)
        return m_parent.get();
    Fd cur(::openat(m_base.get(), ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    QByteArray done;
    if (!dir.isEmpty()) {
        for (const QByteArray &c : dir.split('/')) {
            done += done.isEmpty() ? c : '/' + c;
            const int flags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
            int fd = ::openat(cur.get(), c.constData(), flags);
            if (fd < 0 && errno == ENOENT) {
                if (::mkdirat(cur.get(), c.constData(), 0777) != 0)
                    return -1;
                m_createdDirs.push_back(done);
                fd = ::openat(cur.get(), c.constData(), flags);
            }
            if (fd < 0) {
                const int e = errno;
                struct stat st{};
                errno = e == ENOTDIR && ::fstatat(cur.get(), c.constData(), &st, AT_SYMLINK_NOFOLLOW) == 0
                                && S_ISLNK(st.st_mode) ? ELOOP : e;
                return -1;
            }
            cur = Fd(fd);
        }
    }
    m_parentPath = dir;
    m_parent = std::move(cur);
    return m_parent.get();
}

void SafeWriter::makeDir(const QString &path, int mode, qint64 mtime)
{
    const QByteArray p = QFile::encodeName(path);
    const int parent = parentOf(p);
    if (parent < 0)
        return fail(path, errno);
    const QByteArray name = namePart(p);
    if (::mkdirat(parent, name.constData(), mode_t((mode & 0777) | 0700)) == 0) {
        m_createdDirs.push_back(p);
        m_dirTimes.push_back({p, mtime});
    } else if (errno == EEXIST) {
        struct stat st{};
        if (::fstatat(parent, name.constData(), &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISDIR(st.st_mode))
            fail(path, S_ISLNK(st.st_mode) ? ELOOP : ENOTDIR);
    } else {
        fail(path, errno);
    }
}

bool SafeWriter::resolve(const QString &path, QByteArray *final)
{
    *final = QFile::encodeName(path);
    const int parent = parentOf(*final);
    if (parent < 0) {
        fail(path, errno);
        return false;
    }
    const QByteArray name = namePart(*final);
    struct stat st{};
    if (::fstatat(parent, name.constData(), &st, AT_SYMLINK_NOFOLLOW) != 0)
        return true;
    if (m_written.contains(path)) {     // nome repetido dentro do próprio arquivo: vale o último
        *final = m_written.value(path);
        return true;
    }

    Conflict action = m_ctx.policy;
    if (action == Conflict::Ask) {
        const ConflictAnswer a = m_ctx.onConflict ? m_ctx.onConflict(path) : ConflictAnswer{};
        action = a.action;
        if (a.all)
            m_ctx.policy = action;
    }
    switch (action) {
    case Conflict::Replace:
        if (S_ISDIR(st.st_mode)) {
            m_report.failed << QStringLiteral("%1: já existe uma pasta com esse nome").arg(path);
            return false;
        }
        return true;
    case Conflict::KeepBoth: {
        const QByteArray dir = dirPart(*final);
        const QString free = freeName(QFile::decodeName(QFile::encodeName(m_dest) + '/' + dir), QFile::decodeName(name));
        *final = (dir.isEmpty() ? QByteArray() : dir + '/') + QFile::encodeName(free);
        return true;
    }
    case Conflict::Skip:
        m_report.skipped << path;
        return false;
    default:
        throw Failure{Err::Cancelled, QStringLiteral("Operação cancelada")};
    }
}

bool SafeWriter::beginFile(const QString &path, int mode, qint64 mtime)
{
    abortFile();
    if (!resolve(path, &m_final))
        return false;
    const int parent = parentOf(m_final);
    // Sem setuid/setgid/sticky; o dono sempre pode ler e gravar; a umask vale
    const mode_t m = mode_t((mode & 0777) ? (mode & 0777) | 0600 : 0666);
    for (int i = 0; i < 100; ++i) {
        m_temp = ".pzip-" + QByteArray::number(qint64(::getpid())) + '-' + QByteArray::number(m_createdFiles.size() + size_t(i)) + ".tmp";
        m_file = Fd(::openat(parent, m_temp.constData(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, m));
        if (m_file || errno != EEXIST)
            break;
    }
    if (!m_file) {
        fail(path, errno);
        return false;
    }
    m_path = path;
    m_mtime = mtime;
    m_filePos = 0;
    return true;
}

void SafeWriter::write(const void *data, size_t size, qint64 offset)
{
    // Trechos vazios (arquivos esparsos) também contam no limite
    if (offset + qint64(size) > m_filePos) {
        count(offset + qint64(size) - m_filePos);
        m_filePos = offset + qint64(size);
    }
    const char *p = static_cast<const char *>(data);
    while (size > 0) {
        const ssize_t n = ::pwrite(m_file.get(), p, size, offset);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            const int e = errno;
            if (e == ENOSPC || e == EDQUOT)
                throw Failure{Err::NoSpace, QStringLiteral("Não há espaço suficiente no disco")};
            throw Failure{Err::Io, QStringLiteral("Erro ao gravar “%1”: %2").arg(m_path, reason(e))};
        }
        p += n;
        offset += n;
        size -= size_t(n);
    }
}

void SafeWriter::commit(int fromFd, const QByteArray &from, const QString &path, const QByteArray &final)
{
    const int parent = parentOf(final);
    const QByteArray name = namePart(final);
    struct stat st{};
    const bool existed = parent >= 0 && ::fstatat(parent, name.constData(), &st, AT_SYMLINK_NOFOLLOW) == 0;
    if (parent < 0 || ::renameat(fromFd, from.constData(), parent, name.constData()) != 0) {
        const int e = errno;
        ::unlinkat(fromFd, from.constData(), 0);
        return fail(path, e);
    }
    if (!existed)
        m_createdFiles.push_back(final);
    if (!m_written.contains(path))
        ++m_report.files;
    m_written.insert(path, final);
}

void SafeWriter::endFile(qint64 logicalSize)
{
    if (!m_file)
        return;
    if (logicalSize > m_filePos) {
        count(logicalSize - m_filePos);
        if (::ftruncate(m_file.get(), logicalSize) != 0)
            return fail(m_path, errno);
    }
    if (m_mtime > 0) {
        const timespec t[2] = {{0, UTIME_OMIT}, {time_t(m_mtime), 0}};
        ::futimens(m_file.get(), t);
    }
    m_file.reset();
    const QByteArray temp = std::exchange(m_temp, {});
    commit(parentOf(m_final), temp, m_path, m_final);
}

void SafeWriter::abortFile()
{
    m_file.reset();
    if (!m_temp.isEmpty()) {
        ::unlinkat(parentOf(m_final), m_temp.constData(), 0);
        m_temp.clear();
    }
}

void SafeWriter::addSymlink(const QString &path, const QString &target)
{
    if (!safeLinkTarget(path, target))
        m_report.blocked << QStringLiteral("%1: link para fora da pasta (%2)").arg(path, target);
    else
        m_links.push_back({path, target});
}

void SafeWriter::addHardlink(const QString &path, const QString &target)
{
    // Só vale para um arquivo que esta mesma extração gravou
    const QByteArray source = m_written.value(target);
    if (source.isEmpty()) {
        m_report.failed << QStringLiteral("%1: depende de “%2”, que não foi extraído").arg(path, target);
        return;
    }
    QByteArray final;
    if (!resolve(path, &final))
        return;
    const Fd from = openDirNoFollow(m_base.get(), dirPart(source));
    const int parent = parentOf(final);
    const QByteArray temp = ".pzip-link.tmp";
    if (!from || parent < 0 || ::linkat(from.get(), namePart(source).constData(), parent, temp.constData(), 0) != 0)
        return fail(path, errno);
    commit(parent, temp, path, final);
}

void SafeWriter::adopt(int stageFd, const QString &raw, const QString &path, qint64 mtime)
{
    const QByteArray src = QFile::encodeName(raw);
    const Fd dir = openDirNoFollow(stageFd, dirPart(src));
    const QByteArray name = namePart(src);
    struct stat st{};
    if (!dir || ::fstatat(dir.get(), name.constData(), &st, AT_SYMLINK_NOFOLLOW) != 0)
        return void(m_report.failed << QStringLiteral("%1: não foi extraído pelo 7-Zip").arg(path));
    if (S_ISLNK(st.st_mode)) {
        QByteArray target(4096, '\0');
        const ssize_t n = ::readlinkat(dir.get(), name.constData(), target.data(), size_t(target.size()));
        target.truncate(qMax<ssize_t>(n, 0));
        return addSymlink(path, QFile::decodeName(target));
    }
    if (!S_ISREG(st.st_mode))
        return void(m_report.blocked << QStringLiteral("%1: tipo especial de arquivo").arg(path));
    count(st.st_size);
    QByteArray final;
    if (!resolve(path, &final))
        return;
    static const mode_t mask = [] { const mode_t m = ::umask(022); ::umask(m); return m; }();
    ::fchmodat(dir.get(), name.constData(), ((st.st_mode & 0777) | 0600) & ~mask, 0);
    setTimes(dir.get(), name.constData(), mtime);
    commit(dir.get(), name, path, final);
}

void SafeWriter::finish()
{
    // Links só depois de todos os arquivos: nenhum arquivo pode ser gravado através deles
    std::vector<QByteArray> made;
    for (const Pending &l : m_links) {
        QByteArray final;
        if (!resolve(l.path, &final))
            continue;
        const int parent = parentOf(final);
        const QByteArray temp = ".pzip-link.tmp";
        if (parent < 0 || ::symlinkat(QFile::encodeName(l.target).constData(), parent, temp.constData()) != 0) {
            fail(l.path, errno);
            continue;
        }
        commit(parent, temp, l.path, final);
        made.push_back(final);
    }
    // Conferência no disco: combinações de links também não podem sair da pasta
    namespace fs = std::filesystem;
    const fs::path base = fs::canonical(fs::path(QFile::encodeName(m_dest).toStdString()));
    for (const QByteArray &p : made) {
        std::error_code ec;
        const fs::path real = fs::weakly_canonical(base / p.toStdString(), ec);
        const auto diff = std::mismatch(base.begin(), base.end(), real.begin(), real.end());
        if (ec || diff.first != base.end()) {
            const int parent = parentOf(p);
            ::unlinkat(parent, namePart(p).constData(), 0);
            --m_report.files;
            m_report.blocked << QStringLiteral("%1: link para fora da pasta").arg(QFile::decodeName(p));
        }
    }
    for (auto it = m_dirTimes.rbegin(); it != m_dirTimes.rend(); ++it)
        if (const int parent = parentOf(it->path); parent >= 0)
            setTimes(parent, namePart(it->path).constData(), it->mtime);
}

void SafeWriter::rollback()
{
    abortFile();
    for (const QByteArray &p : m_createdFiles)
        if (const Fd dir = openDirNoFollow(m_base.get(), dirPart(p)))
            ::unlinkat(dir.get(), namePart(p).constData(), 0);
    for (auto it = m_createdDirs.rbegin(); it != m_createdDirs.rend(); ++it)
        if (const Fd dir = openDirNoFollow(m_base.get(), dirPart(*it)))
            ::unlinkat(dir.get(), namePart(*it).constData(), AT_REMOVEDIR);
    if (m_baseCreated)
        ::rmdir(QFile::encodeName(m_dest).constData());
    m_report.files = 0;
}

} // namespace pzip
