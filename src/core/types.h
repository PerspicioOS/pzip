// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include <QByteArray>
#include <QSet>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <vector>

namespace pzip {

enum class Err {
    Cancelled,
    PasswordNeeded,
    WrongPassword,
    Unsupported,
    Corrupt,
    Io,
    NoSpace,
    Suspicious,     // tamanho desproporcional ("bomba"); o usuário pode autorizar
    Exists,
    Invalid
};

// Falha que interrompe a operação inteira (o texto vai para o usuário)
struct Failure {
    Err code;
    QString text;
};

enum class Format { Unknown, Zip, SevenZip, Tar, TarGz, TarXz, TarBz2, TarOther, Gz, Xz, Bz2, Rar };

struct Entry {
    QString path;           // caminho seguro, relativo, sem "/" no fim
    QString raw;            // nome como está no arquivo (para o 7-Zip)
    QString linkTarget;
    qint64 size = 0;        // -1 = desconhecido
    qint64 mtime = 0;
    bool isDir = false;
    bool isLink = false;
    bool encrypted = false;
};

struct Listing {
    QString file;
    Format format = Format::Unknown;
    std::vector<Entry> entries;
    qint64 archiveSize = 0;
    qint64 totalSize = 0;
    int blocked = 0;            // entradas com caminho perigoso, que nunca são extraídas
    bool encrypted = false;
    bool useSevenZip = false;   // lido pelo 7-Zip em vez da libarchive
};

// O que fazer quando já existe um arquivo com o mesmo nome
enum class Conflict { Ask, Replace, Skip, KeepBoth, Cancel };
struct ConflictAnswer {
    Conflict action = Conflict::Cancel;
    bool all = false;
};

// Resultado por item: nada some em silêncio
struct Report {
    int files = 0;
    QStringList skipped;    // o usuário mandou ignorar
    QStringList blocked;    // recusados por segurança
    QStringList failed;     // "caminho: motivo"
    bool damaged = false;
    bool clean() const { return blocked.isEmpty() && failed.isEmpty() && !damaged; }
};

// Ligação da operação com quem a pediu. As funções são chamadas na thread de trabalho.
struct Context {
    std::atomic<bool> cancel{false};
    QString password;
    bool allowLarge = false;
    Conflict policy = Conflict::Ask;
    std::function<void(double)> progress;                           // 0 a 1; negativo = indeterminado
    std::function<ConflictAnswer(const QString &path)> onConflict;

    void check() const
    {
        if (cancel.load(std::memory_order_relaxed))
            throw Failure{Err::Cancelled, QStringLiteral("Operação cancelada")};
    }
    void report(double v) const
    {
        if (progress)
            progress(v);
    }
};

// Itens escolhidos: vazio = tudo; uma pasta vale por todo o seu conteúdo
class Selection
{
public:
    Selection() = default;
    explicit Selection(const QStringList &paths) : m_paths(paths.begin(), paths.end()) {}
    bool all() const { return m_paths.isEmpty(); }
    bool has(const QString &path) const
    {
        if (all())
            return true;
        if (m_paths.contains(path))
            return true;
        for (qsizetype i = path.lastIndexOf(QLatin1Char('/')); i > 0; i = path.lastIndexOf(QLatin1Char('/'), i - 1))
            if (m_paths.contains(path.left(i)))
                return true;
        return false;
    }

private:
    QSet<QString> m_paths;
};

} // namespace pzip
