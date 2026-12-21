// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "core/sevenzip.h"

#include "core/paths.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringEncoder>
#include <QTemporaryDir>

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace pzip::sz {

namespace {

QString program()
{
    static const QString p = [] {
        for (const char *n : {"7zz", "7z", "7za"})
            if (const QString f = QStandardPaths::findExecutable(QString::fromLatin1(n)); !f.isEmpty())
                return f;
        return QString();
    }();
    return p;
}

struct Output {
    int code = 0;
    QByteArray out, err;
};

Output run(const QStringList &args, const QString &cwd, Context &ctx, const std::function<void()> &tick = {},
           bool progress = false, int passwordLines = 1)
{
    if (program().isEmpty())
        throw Failure{Err::Unsupported, QStringLiteral("Falta o 7-Zip. Instale o pacote “7zip”.")};
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    p.setProcessEnvironment(env);
    if (!cwd.isEmpty())
        p.setWorkingDirectory(cwd);
    p.setChildProcessModifier([] { ::prctl(PR_SET_PDEATHSIG, SIGTERM); });
    p.start(program(), args);
    if (!p.waitForStarted())
        throw Failure{Err::Io, QStringLiteral("Não foi possível iniciar o 7-Zip")};
    for (int i = 0; i < passwordLines; ++i)
        p.write(ctx.password.toUtf8() + '\n');
    p.closeWriteChannel();

    Output o;
    QElapsedTimer t;
    t.start();
    const auto stop = [&] {
        // SIGINT: o 7-Zip apaga o próprio arquivo temporário antes de sair
        if (p.processId() > 0)
            ::kill(pid_t(p.processId()), SIGINT);
        if (!p.waitForFinished(5000)) {
            p.kill();
            p.waitForFinished(2000);
        }
    };
    try {
        while (p.state() != QProcess::NotRunning) {
            p.waitForReadyRead(100);
            o.err += p.readAllStandardError();
            const QByteArray chunk = p.readAllStandardOutput();
            if (progress) {
                // Saída no formato "\b\b\b 42% 3 + nome"
                if (const qsizetype i = chunk.lastIndexOf('%'); i > 0) {
                    qsizetype s = i;
                    while (s > 0 && chunk[s - 1] >= '0' && chunk[s - 1] <= '9')
                        --s;
                    if (s < i)
                        ctx.report(chunk.mid(s, i - s).toInt() / 100.0);
                }
            } else {
                o.out += chunk;
            }
            ctx.check();
            if (tick && t.elapsed() > 500) {
                t.restart();
                tick();
            }
        }
        p.waitForFinished();
    } catch (...) {
        stop();
        throw;
    }
    o.err += p.readAllStandardError();
    if (!progress)
        o.out += p.readAllStandardOutput();
    o.code = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : 255;
    return o;
}

Failure failure(const Output &o, const Context &ctx, Format format)
{
    const QByteArray t = o.err + o.out.right(2000);
    if (t.contains("Wrong password") || t.contains("Break signaled"))
        return ctx.password.isEmpty() ? Failure{Err::PasswordNeeded, QStringLiteral("Este arquivo é protegido por senha")}
                                      : Failure{Err::WrongPassword, QStringLiteral("Senha incorreta")};
    if (t.contains("Unsupported Method") || t.contains("Cannot open the file as archive") || t.contains("Can not open the file as archive")) {
        if (format == Format::Rar)
            return {Err::Unsupported, QStringLiteral("Este RAR usa um recurso que só o descompactador oficial tem. "
                                                     "Instale o pacote “7zip-rar” (não livre) para abri-lo.")};
        return {Err::Corrupt, QStringLiteral("Arquivo danificado ou em formato desconhecido")};
    }
    if (t.contains("No space left") || t.contains("errno=28"))
        return {Err::NoSpace, QStringLiteral("Não há espaço suficiente no disco")};
    if (t.contains("allocate") || t.contains("memory"))
        return {Err::Io, QStringLiteral("Memória insuficiente para esta operação")};
    return {Err::Corrupt, QStringLiteral("O 7-Zip não conseguiu concluir: o arquivo pode estar danificado")};
}

// Lista de nomes em arquivo temporário: sem limite de linha de comando e sem curingas (-spd)
class NameList
{
public:
    NameList()
    {
        if (!m_dir.isValid())
            throw Failure{Err::Io, QStringLiteral("Não foi possível criar um arquivo temporário")};
        m_file.setFileName(m_dir.filePath(QStringLiteral("nomes")));
        if (!m_file.open(QIODevice::WriteOnly))
            throw Failure{Err::Io, QStringLiteral("Não foi possível criar um arquivo temporário")};
    }
    bool add(const QString &n)
    {
        // Quebra de linha ou aspas nas pontas mudariam o sentido da lista
        if (n.contains(QLatin1Char('\n')) || n.contains(QLatin1Char('\r')) || n != n.trimmed() || n.startsWith(QLatin1Char('"')))
            return false;
        // UTF-16: em UTF-8 o 7-Zip 23 recusa listas com emoji
        const QByteArray line = m_encode(n + QLatin1Char('\n'));
        m_file.write(line);
        ++m_count;
        return true;
    }
    int count() const { return m_count; }
    QString arg()
    {
        m_file.close();
        return QLatin1Char('@') + m_file.fileName();
    }

private:
    QStringEncoder m_encode{QStringEncoder::Utf16LE};
    QTemporaryDir m_dir;
    QFile m_file;
    int m_count = 0;
};

const QStringList kCharsets = {QStringLiteral("-sccUTF-8"), QStringLiteral("-scsUTF-16LE")};     // saída e listas

} // namespace

bool available() { return !program().isEmpty(); }

Listing list(const QString &file, Format format, Context &ctx)
{
    ctx.report(-1);
    const Output o = run(QStringList{QStringLiteral("l"), QStringLiteral("-slt"), QStringLiteral("-ba")} + kCharsets + QStringList{file}, {}, ctx);
    if (o.code > 1)
        throw failure(o, ctx, format);

    Listing l;
    l.file = file;
    l.format = format;
    l.archiveSize = QFileInfo(file).size();
    l.useSevenZip = true;
    Entry e;
    bool open = false;
    const auto flush = [&] {
        if (!open)
            return;
        open = false;
        l.encrypted |= e.encrypted;
        if (!safePath(e.raw, &e.path)) {
            ++l.blocked;
            return;
        }
        if (e.path.isEmpty())
            return;
        l.totalSize += e.size;
        l.entries.push_back(e);
    };
    for (const QByteArray &line : o.out.split('\n')) {
        const qsizetype eq = line.indexOf(" = ");
        const QByteArray key = eq > 0 ? line.left(eq) : QByteArray();
        const QByteArray value = eq > 0 ? line.mid(eq + 3) : QByteArray();
        if (key == "Path") {
            flush();
            e = Entry{};
            e.raw = QString::fromUtf8(value);
            open = true;
        } else if (!open) {
            continue;
        } else if (key == "Size") {
            e.size = value.toLongLong();
        } else if (key == "Modified") {
            e.mtime = QDateTime::fromString(QString::fromLatin1(value.left(19)), QStringLiteral("yyyy-MM-dd HH:mm:ss")).toSecsSinceEpoch();
        } else if (key == "Folder") {
            e.isDir |= value == "+";
        } else if (key == "Attributes") {
            e.isDir |= value.startsWith('D');
            const QByteArray mode = value.mid(value.lastIndexOf(' ') + 1);
            e.isLink |= mode.size() == 10 && mode.startsWith('l');
        } else if (key == "Symbolic Link") {
            e.isLink |= !value.isEmpty();
            e.linkTarget = QString::fromUtf8(value);
        } else if (key == "Encrypted") {
            e.encrypted = value == "+";
        }
    }
    flush();
    return l;
}

void extract(const Listing &l, const Selection &sel, SafeWriter &out, Context &ctx, Report &report)
{
    // Nada pode passar por dentro de um link ou de um arquivo do próprio pacote
    QSet<QString> solid;
    for (const Entry &e : l.entries)
        if (!e.isDir)
            solid.insert(e.path);
    const auto throughFile = [&](const QString &p) {
        for (qsizetype i = p.indexOf(QLatin1Char('/')); i > 0; i = p.indexOf(QLatin1Char('/'), i + 1))
            if (solid.contains(p.left(i)))
                return true;
        return false;
    };

    NameList names;
    std::vector<const Entry *> wanted;
    qint64 total = 0;
    for (const Entry &e : l.entries) {
        if (!sel.has(e.path))
            continue;
        if (throughFile(e.path)) {
            report.blocked << QStringLiteral("%1: o caminho passa por um link").arg(e.path);
            continue;
        }
        if (!e.isDir && !names.add(e.raw)) {
            report.failed << QStringLiteral("%1: nome sem suporte no 7-Zip").arg(displayName(e.path));
            continue;
        }
        wanted.push_back(&e);
        total += e.size;
    }
    if (sel.all())
        for (int i = 0; i < l.blocked; ++i)
            report.blocked << QStringLiteral("item com caminho para fora da pasta");
    out.checkDeclared(total);

    // Área temporária ao lado do destino (mesmo disco: depois é só mover)
    QTemporaryDir stage(out.dest() + QStringLiteral("/.pzip-XXXXXX"));
    if (!stage.isValid())
        throw Failure{Err::Io, QStringLiteral("Sem permissão para gravar em “%1”").arg(out.dest())};
    QSet<QString> bad;
    if (names.count() > 0) {
        const Output o = run(QStringList{QStringLiteral("x"), QStringLiteral("-y"), QStringLiteral("-spd"), QStringLiteral("-bso0"),
                                         QStringLiteral("-bsp1")} + kCharsets + QStringList{QStringLiteral("-o") + stage.path(), l.file, names.arg()},
                             {}, ctx, [&] { out.checkSpace(); }, true);
        if (o.code > 1) {
            static const QRegularExpression item(QStringLiteral("^ERROR: (.+?) : (.+)$"), QRegularExpression::MultilineOption);
            if (o.err.contains("Wrong password") || o.err.contains("Break signaled") || o.err.contains("Unsupported Method"))
                throw failure(o, ctx, l.format);
            auto it = item.globalMatch(QString::fromUtf8(o.err));
            while (it.hasNext())
                bad.insert(it.next().captured(2).trimmed());
            if (bad.isEmpty())
                throw failure(o, ctx, l.format);
        }
    }

    const Fd dir(::open(QFile::encodeName(stage.path()).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    for (const Entry *e : wanted) {
        ctx.check();
        if (e->isDir)
            out.makeDir(e->path, 0755, e->mtime);
        else if (bad.contains(e->raw))
            report.failed << QStringLiteral("%1: danificado").arg(e->path);
        else
            out.adopt(dir.get(), e->path, e->path, e->mtime);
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
    NameList names;
    if (!names.add(best->raw))
        return;
    ctx.report(-1);
    const Output o = run(QStringList{QStringLiteral("t"), QStringLiteral("-spd"), QStringLiteral("-bso0"), QStringLiteral("-bsp0")}
                             + kCharsets + QStringList{l.file, names.arg()}, {}, ctx);
    if (o.code > 1)
        throw failure(o, ctx, l.format);
}

void add(const QString &archive, Format format, const SourceList &src, int level, Context &ctx, Report &report)
{
    // Espelho com a estrutura final: pastas de verdade e, para cada arquivo, um link para o original.
    // Assim os nomes e a subpasta de destino ficam exatos sem copiar dados.
    const auto fill = [&](const QTemporaryDir &root, bool links) {
        int n = 0;
        for (const Source &s : src.items) {
            ctx.check();
            const QString path = root.filePath(s.name);
            if (s.isDir) {
                if (!links)
                    QDir().mkpath(path);
                continue;
            }
            if (s.isLink != links)
                continue;
            QDir().mkpath(QFileInfo(path).path());
            QByteArray target = s.disk;
            if (links) {
                target = QByteArray(4096, '\0');
                target.truncate(qMax<ssize_t>(0, ::readlink(s.disk.constData(), target.data(), size_t(target.size()))));
            }
            if (::symlink(target.constData(), QFile::encodeName(path).constData()) == 0)
                ++n;
            else
                report.failed << QStringLiteral("%1: não foi possível preparar").arg(s.name);
        }
        return n;
    };

    QStringList base{QStringLiteral("a"), format == Format::Zip ? QStringLiteral("-tzip") : QStringLiteral("-t7z"),
                     QStringLiteral("-mx=%1").arg(level), QStringLiteral("-spd"), QStringLiteral("-bso0"), QStringLiteral("-bsp1")};
    base += kCharsets;
    if (format == Format::Zip)
        base << QStringLiteral("-mcu=on");
    if (!ctx.password.isEmpty()) {
        base << QStringLiteral("-p");
        base << (format == Format::Zip ? QStringLiteral("-mem=AES256") : QStringLiteral("-mhe=on"));
    }
    const int lines = ctx.password.isEmpty() ? 1 : 2;     // o 7-Zip pede a senha e a confirmação

    for (const bool links : {false, true}) {
        const QTemporaryDir root;
        if (!root.isValid())
            throw Failure{Err::Io, QStringLiteral("Não foi possível criar uma pasta temporária")};
        const int n = fill(root, links);
        if (links && n == 0)
            break;
        NameList names;
        for (const QString &top : QDir(root.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
            if (!names.add(top))
                throw Failure{Err::Unsupported, QStringLiteral("O nome “%1” não tem suporte neste formato").arg(displayName(top))};
        QStringList args = base;
        if (links)
            args << QStringLiteral("-snl");
        args << archive << names.arg();
        const Output o = run(args, root.path(), ctx, {}, true, lines);
        if (o.code > 1)
            throw failure(o, ctx, format);
        if (o.code == 1)
            report.failed << QStringLiteral("O 7-Zip avisou que algum item não pôde ser lido: %1")
                                 .arg(QString::fromUtf8(o.err).simplified().left(200));
        report.files += n;
    }
}

void remove(const Listing &l, const Selection &sel, Context &ctx)
{
    NameList names;
    for (const Entry &e : l.entries)
        if (sel.has(e.path) && !names.add(e.raw.endsWith(QLatin1Char('/')) ? e.raw.chopped(1) : e.raw))
            throw Failure{Err::Unsupported, QStringLiteral("O nome “%1” não tem suporte no 7-Zip").arg(displayName(e.path))};
    if (names.count() == 0)
        return;
    const Output o = run(QStringList{QStringLiteral("d"), QStringLiteral("-spd"), QStringLiteral("-bso0"), QStringLiteral("-bsp1")}
                             + kCharsets + QStringList{l.file, names.arg()}, {}, ctx, {}, true);
    if (o.code > 1)
        throw failure(o, ctx, l.format);
}

} // namespace pzip::sz
