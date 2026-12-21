// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "cli.h"

#include "core/engine.h"
#include "core/paths.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QUrl>

#include <clocale>
#include <csignal>
#include <iostream>
#include <termios.h>
#include <unistd.h>

using namespace pzip;

namespace {

Context *g_ctx = nullptr;

void onInterrupt(int) { g_ctx->cancel.store(true); }

void say(const QString &s) { QTextStream(stdout) << s << '\n'; }
QString files(int n) { return n == 1 ? QStringLiteral("1 arquivo") : QStringLiteral("%1 arquivos").arg(n); }
void warn(const QString &s) { QTextStream(stderr) << "pzip: " << s << '\n'; }

QString readLine()
{
    std::string line;
    std::getline(std::cin, line);
    return QString::fromStdString(line);
}

QString askPassword(const QString &prompt)
{
    if (!::isatty(STDIN_FILENO))
        return {};
    QTextStream(stderr) << prompt;
    termios old{};
    ::tcgetattr(STDIN_FILENO, &old);
    termios quiet = old;
    quiet.c_lflag &= ~tcflag_t(ECHO);
    ::tcsetattr(STDIN_FILENO, TCSANOW, &quiet);
    const QString r = readLine();
    ::tcsetattr(STDIN_FILENO, TCSANOW, &old);
    QTextStream(stderr) << '\n';
    return r;
}

ConflictAnswer askConflict(const QString &path)
{
    if (!::isatty(STDIN_FILENO))
        throw Failure{Err::Exists, QStringLiteral("“%1” já existe. Use --overwrite, --skip ou --keep-both.").arg(displayName(path))};
    for (;;) {
        QTextStream(stderr) << QStringLiteral("“%1” já existe. [s]ubstituir, [i]gnorar, [m]anter os dois, [c]ancelar "
                                              "(maiúscula = para todos): ").arg(displayName(path));
        const QString a = readLine();
        if (!std::cin)
            return {};
        if (a.isEmpty())
            continue;
        const bool all = a[0].isUpper();
        switch (a[0].toLower().unicode()) {
        case 's': return {Conflict::Replace, all};
        case 'i': return {Conflict::Skip, all};
        case 'm': return {Conflict::KeepBoth, all};
        case 'c': return {};
        }
    }
}

int finish(const Report &r, const QString &text)
{
    say(text);
    for (const QString &s : r.blocked)
        warn(QStringLiteral("recusado por segurança: ") + displayName(s));
    for (const QString &s : r.failed)
        warn(displayName(s));
    if (r.damaged)
        warn(QStringLiteral("o arquivo está danificado ou incompleto; só parte dele foi aproveitada"));
    return r.clean() ? 0 : 1;
}

// Repete pedindo a senha enquanto for preciso (só no terminal)
template<typename F>
void withPassword(Context &ctx, F &&f)
{
    for (int tries = 0;; ++tries) {
        try {
            return f();
        } catch (const Failure &e) {
            if ((e.code != Err::PasswordNeeded && e.code != Err::WrongPassword) || tries == 3 || !::isatty(STDIN_FILENO))
                throw;
            if (e.code == Err::WrongPassword)
                warn(e.text);
            ctx.password = askPassword(QStringLiteral("Senha: "));
            if (ctx.password.isEmpty())
                throw;
        }
    }
}

QString toPath(const QString &arg)
{
    const QUrl url = QUrl::fromUserInput(arg, QDir::currentPath(), QUrl::AssumeLocalFile);
    return arg.startsWith(QLatin1String("file:")) && url.isLocalFile() ? url.toLocalFile()
                                                                       : QDir::cleanPath(QDir::current().absoluteFilePath(arg));
}

} // namespace

int runCommandLine(int argc, char *argv[], Request *request)
{
    std::setlocale(LC_ALL, "");
    QCoreApplication core(argc, argv);
    core.setApplicationName(QStringLiteral("pzip"));
    core.setApplicationVersion(QStringLiteral(PZIP_VERSION));

    QCommandLineParser p;
    p.setApplicationDescription(QStringLiteral(
        "PZip (Perspicio Zip) - arquivos compactados do Perspicio OS\n\n"
        "  pzip arquivo.zip                         abre na janela\n"
        "  pzip --compress saida.zip itens...       compacta (o formato vem da extensão)\n"
        "  pzip --extract-here arquivo.zip...       extrai na pasta do próprio arquivo\n"
        "  pzip --extract-to pasta arquivo.zip...   extrai na pasta indicada\n\n"
        "Formatos: ZIP, 7Z, TAR, TAR.GZ, TAR.XZ, TAR.BZ2, GZ, XZ, BZ2 e, só para extrair, RAR."));
    const auto opt = [&p](const QStringList &n, const char *text, const char *value = nullptr) {
        QCommandLineOption o(n, QString::fromUtf8(text), value ? QString::fromUtf8(value) : QString());
        p.addOption(o);
        return o;
    };
    const auto compress = opt({"c", "compress"}, "Cria <saída> com os itens indicados.", "saída");
    const auto here = opt({"x", "extract-here"}, "Extrai aqui. Se houver vários itens no topo, cria uma pasta para eles.");
    const auto to = opt({"t", "extract-to"}, "Extrai em <pasta>, criada se não existir.", "pasta");
    const auto level = opt({"l", "level"}, "Nível de compactação, de 0 a 9 (padrão: 6).", "n");
    const auto password = opt({"p", "password"}, "Pede uma senha para proteger o arquivo criado (ZIP e 7Z).");
    const auto passwordStdin = opt({"password-stdin"}, "Lê a senha da entrada padrão.");
    const auto overwrite = opt({"overwrite"}, "Substitui os arquivos que já existem.");
    const auto skip = opt({"skip"}, "Ignora os arquivos que já existem.");
    const auto keep = opt({"keep-both"}, "Mantém os dois quando o arquivo já existe.");
    const auto large = opt({"allow-large"}, "Autoriza extrair conteúdo desproporcionalmente grande.");
    const auto gui = opt({"g", "gui"}, "Faz a operação numa janela, com progresso e perguntas (para menus de contexto).");
    const auto help = opt({"h", "help"}, "Mostra esta ajuda e sai.");
    const auto version = opt({"v", "version"}, "Mostra a versão e sai.");
    p.addPositionalArgument(QStringLiteral("itens"), QStringLiteral("Arquivo compactado, ou itens a compactar."), QStringLiteral("[itens...]"));

    const auto usage = [](const QString &what) {
        warn(what);
        QTextStream(stderr) << "Use pzip --help para ver as opções.\n";
        return 2;
    };
    if (!p.parse(core.arguments()))
        return usage(p.errorText());
    if (p.isSet(help)) {
        QTextStream(stdout) << p.helpText();
        return 0;
    }
    if (p.isSet(version)) {
        QTextStream(stdout) << "pzip " PZIP_VERSION "\n";
        return 0;
    }

    Request &r = *request;
    const int modes = int(p.isSet(compress)) + int(p.isSet(here)) + int(p.isSet(to));
    if (modes > 1)
        return usage(QStringLiteral("escolha só uma operação"));
    if (int(p.isSet(overwrite)) + int(p.isSet(skip)) + int(p.isSet(keep)) > 1)
        return usage(QStringLiteral("escolha só uma entre --overwrite, --skip e --keep-both"));
    r.kind = p.isSet(compress) ? Request::Compress : p.isSet(here) ? Request::ExtractHere
           : p.isSet(to) ? Request::ExtractTo : Request::Open;
    for (const QString &a : p.positionalArguments())
        r.files << toPath(a);
    if (r.kind == Request::Open) {
        if (r.files.size() > 1)
            return usage(QStringLiteral("abra um arquivo por vez"));
        return -1;
    }
    if (r.files.isEmpty())
        return usage(QStringLiteral("faltou indicar os arquivos"));
    r.target = r.kind == Request::Compress ? toPath(p.value(compress)) : r.kind == Request::ExtractTo ? toPath(p.value(to)) : QString();
    r.gui = p.isSet(gui);
    if (r.gui)
        return -1;

    bool okLevel = true;
    const int lv = p.isSet(level) ? p.value(level).toInt(&okLevel) : 6;
    if (!okLevel || lv < 0 || lv > 9)
        return usage(QStringLiteral("o nível vai de 0 a 9"));

    Context ctx;
    g_ctx = &ctx;
    std::signal(SIGINT, onInterrupt);
    std::signal(SIGTERM, onInterrupt);
    ctx.allowLarge = p.isSet(large);
    ctx.policy = p.isSet(overwrite) ? Conflict::Replace : p.isSet(skip) ? Conflict::Skip
               : p.isSet(keep) ? Conflict::KeepBoth : Conflict::Ask;
    ctx.onConflict = askConflict;
    int shown = -1;
    if (::isatty(STDERR_FILENO))
        ctx.progress = [&shown](double v) {
            const int pc = v < 0 ? -1 : int(v * 100);
            if (pc != shown && pc >= 0)
                QTextStream(stderr) << '\r' << pc << "% " << (pc >= 100 ? "\r     \r" : "");
            shown = pc;
        };

    try {
        if (p.isSet(passwordStdin)) {
            ctx.password = readLine();
            if (ctx.password.isEmpty())
                return usage(QStringLiteral("nenhuma senha na entrada padrão"));
        }
        if (r.kind == Request::Compress) {
            const Format f = formatFromName(r.target);
            if (f == Format::Unknown || f == Format::Rar)
                return usage(QStringLiteral("a saída precisa terminar em .zip, .7z, .tar, .tar.gz, .tar.xz, .tar.bz2, .gz, .xz ou .bz2"));
            if (p.isSet(password) && ctx.password.isEmpty()) {
                ctx.password = askPassword(QStringLiteral("Nova senha: "));
                if (ctx.password.isEmpty() || askPassword(QStringLiteral("Repita a senha: ")) != ctx.password)
                    return usage(QStringLiteral("as senhas não são iguais ou estão vazias"));
            }
            const Report rep = createArchive(r.target, r.files, f, lv, p.isSet(overwrite), ctx);
            return finish(rep, QStringLiteral("Criado: %1 (%2)").arg(r.target, files(rep.files)));
        }

        int worst = 0;
        const QString given = ctx.password;
        for (const QString &file : std::as_const(r.files)) {
            try {
                ctx.password = given;
                Listing l;
                withPassword(ctx, [&] { l = openArchive(file, ctx); });
                withPassword(ctx, [&] {
                    QString dest = r.target;
                    const Report rep = r.kind == Request::ExtractHere ? extractHere(l, ctx, &dest) : extractTo(l, {}, dest, ctx);
                    worst = qMax(worst, finish(rep, QStringLiteral("Extraído em %1 (%2)").arg(dest, files(rep.files))));
                });
            } catch (const Failure &f) {
                if (f.code == Err::Cancelled)
                    throw;
                warn(QFileInfo(file).fileName() + QStringLiteral(": ") + f.text
                     + (f.code == Err::Suspicious ? QStringLiteral(" Para extrair mesmo assim, use --allow-large.") : QString()));
                worst = 3;
            }
        }
        return worst;
    } catch (const Failure &f) {
        warn(f.text);
        return 3;
    }
}
