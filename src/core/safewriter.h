// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include "core/types.h"

#include <QHash>

#include <ctime>

namespace pzip {

// Descritor de arquivo que se fecha sozinho
class Fd
{
public:
    Fd() = default;
    explicit Fd(int fd) : m_fd(fd) {}
    Fd(Fd &&o) noexcept : m_fd(o.m_fd) { o.m_fd = -1; }
    Fd &operator=(Fd &&o) noexcept { std::swap(m_fd, o.m_fd); return *this; }
    ~Fd() { reset(); }
    void reset();
    int get() const { return m_fd; }
    explicit operator bool() const { return m_fd >= 0; }

private:
    int m_fd = -1;
};

// Abre a pasta relativa a base sem atravessar links simbólicos
Fd openDirNoFollow(int base, const QByteArray &rel);

// Única porta de saída da extração. Tudo é aberto a partir da pasta de destino (openat) e sem
// seguir links, então nada consegue ser gravado fora dela. Cada arquivo nasce com nome
// temporário e só assume o nome final quando está completo e conferido.
class SafeWriter
{
public:
    SafeWriter(const QString &dest, qint64 archiveSize, Context &ctx, Report &report);
    ~SafeWriter();

    void checkDeclared(qint64 total);   // tamanho anunciado: desproporcional ou sem espaço?
    void checkSpace();

    void makeDir(const QString &path, int mode, qint64 mtime);
    bool beginFile(const QString &path, int mode, qint64 mtime);    // false = ignorado ou recusado
    void write(const void *data, size_t size, qint64 offset);
    void endFile(qint64 logicalSize);
    void abortFile();

    void addSymlink(const QString &path, const QString &target);    // criado só no fim
    void addHardlink(const QString &path, const QString &target);
    void adopt(int stageFd, const QString &raw, const QString &path, qint64 mtime);   // move da área temporária

    void finish();
    void rollback();    // apaga o que esta extração criou (não toca no que já existia)

    const QString &dest() const { return m_dest; }

private:
    struct Pending { QString path, target; };
    struct DirTime { QByteArray path; qint64 mtime; };

    int parentOf(const QByteArray &path);
    bool resolve(const QString &path, QByteArray *final);   // aplica a regra de conflito
    void commit(int fromFd, const QByteArray &from, const QString &path, const QByteArray &final);
    void fail(const QString &path, int error);
    void count(qint64 bytes);

    QString m_dest;
    Context &m_ctx;
    Report &m_report;
    qint64 m_archiveSize;
    qint64 m_total = 0;
    qint64 m_sinceCheck = 0;
    Fd m_base;
    bool m_baseCreated = false;

    QByteArray m_parentPath;
    Fd m_parent;

    Fd m_file;
    QString m_path;
    QByteArray m_final, m_temp;
    qint64 m_mtime = 0, m_filePos = 0;

    QHash<QString, QByteArray> m_written;
    std::vector<QByteArray> m_createdFiles, m_createdDirs;
    std::vector<Pending> m_links;
    std::vector<DirTime> m_dirTimes;
};

} // namespace pzip
