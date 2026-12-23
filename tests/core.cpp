// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
// Testes essenciais do motor: ida e volta em todos os formatos, senha, edição, integridade e segurança.
#include "core/engine.h"
#include "core/paths.h"
#include "core/sevenzip.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QTemporaryDir>

#include <archive.h>
#include <archive_entry.h>
#include <cstdio>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

using namespace pzip;

static int g_failed = 0, g_total = 0;
#define CHECK(c) do { ++g_total; if (!(c)) { ++g_failed; std::fprintf(stderr, "FALHOU %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)

static void put(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size())
        qFatal("não gravou %s", qPrintable(path));
}
static QByteArray get(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<não existe>");
}

// Impressão digital de uma pasta: nomes, tipos, conteúdos e datas dos arquivos
static QMap<QString, QByteArray> snapshot(const QString &root)
{
    QMap<QString, QByteArray> r;
    QDirIterator it(root, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo i(it.next());
        const QString rel = QDir(root).relativeFilePath(i.filePath());
        if (i.isSymLink())
            r[rel] = "link " + i.readSymLink().toUtf8();
        else if (i.isDir())
            r[rel] = "pasta";
        else
            r[rel] = QCryptographicHash::hash(get(i.filePath()), QCryptographicHash::Sha256).toHex() + ' '
                     + QByteArray::number(i.lastModified().toSecsSinceEpoch()) + (i.isExecutable() ? " x" : "");
    }
    return r;
}

template<typename F>
static int code(F &&f)
{
    try {
        f();
    } catch (const Failure &e) {
        return int(e.code);
    }
    return -1;
}

struct Item { const char *path; const char *data = ""; int type = AE_IFREG; const char *link = nullptr; const char *hard = nullptr; };
static void craft(const QString &out, const std::vector<Item> &items, bool zip = false)
{
    archive *a = archive_write_new();
    if (zip) archive_write_set_format_zip(a); else archive_write_set_format_pax_restricted(a);
    archive_write_open_filename(a, QFile::encodeName(out).constData());
    for (const Item &i : items) {
        archive_entry *e = archive_entry_new();
        archive_entry_copy_pathname(e, i.path);
        archive_entry_set_filetype(e, unsigned(i.type));
        archive_entry_set_perm(e, 04755);
        archive_entry_set_size(e, i.type == AE_IFREG && !i.hard ? la_int64_t(strlen(i.data)) : 0);
        if (i.link) archive_entry_copy_symlink(e, i.link);
        if (i.hard) archive_entry_copy_hardlink(e, i.hard);
        archive_write_header(a, e);
        if (i.type == AE_IFREG && !i.hard) archive_write_data(a, i.data, strlen(i.data));
        archive_entry_free(e);
    }
    archive_write_free(a);
}

static void roundTrips(const QString &t)
{
    const QString src = t + "/origem/Dados é ção";
    QByteArray noise(300000, '\0');
    for (int i = 0; i < noise.size(); ++i)
        noise[i] = char((i * 7919 + (i >> 5) * 31) & 0xff);
    put(src + "/texto.txt", QByteArray("Olá, Perspicio!\n").repeated(5000));
    put(src + "/sub/pasta [1]/nome * estranho?.bin", noise);
    put(src + "/-traço 😀.txt", "x");
    put(src + "/.oculto", "segredo");
    put(src + "/vazio", "");
    put(src + "/roda.sh", "#!/bin/sh\n");
    ::chmod(QFile::encodeName(src + "/roda.sh").constData(), 0755);
    QDir().mkpath(src + "/pasta vazia");
    ::symlink("sub/pasta [1]/nome * estranho?.bin", QFile::encodeName(src + "/atalho").constData());
    const auto want = snapshot(t + "/origem");

    struct Case { const char *ext; int level; const char *password; };
    for (const Case &c : std::vector<Case>{{"zip", 6, ""}, {"zip", 0, ""}, {"zip", 9, "sénha ção"}, {"7z", 6, ""}, {"7z", 0, ""}, {"7z", 9, "sénha ção"},
                                          {"tar", 6, ""}, {"tar.gz", 2, ""}, {"tar.xz", 6, ""}, {"tar.bz2", 9, ""}}) {
        const QString file = QStringLiteral("%1/a-%2-%3.%4").arg(t).arg(c.level).arg(*c.password ? "s" : "").arg(QLatin1String(c.ext));
        const QString out = file + ".out";
        std::fprintf(stderr, "ida e volta: %s\n", qPrintable(QFileInfo(file).fileName()));
        Context w;
        w.password = QString::fromUtf8(c.password);
        const Report made = createArchive(file, {src}, formatFromName(file), c.level, false, w);
        CHECK(made.clean() && made.files == 7 - (QLatin1String(c.ext) == QLatin1String("7z") ? 0 : 1));
        CHECK(code([&] { createArchive(file, {src}, formatFromName(file), c.level, false, w); }) == int(Err::Exists));

        Context r;
        if (*c.password) {
            CHECK(code([&] { extractTo(openArchive(file, r), {}, out, r); }) == int(Err::PasswordNeeded));
            r.password = "errada";
            CHECK(code([&] { extractTo(openArchive(file, r), {}, out, r); }) == int(Err::WrongPassword));
            CHECK(!QFileInfo::exists(out));
            r.password = w.password;
        }
        Listing l = openArchive(file, r);
        CHECK(l.encrypted == (*c.password != 0));
        const Report rep = extractTo(l, {}, out, r);
        CHECK(rep.clean());
        CHECK(snapshot(out) == want);
        if (snapshot(out) != want)
            for (auto it = want.begin(); it != want.end(); ++it)
                if (snapshot(out).value(it.key()) != it.value())
                    std::fprintf(stderr, "   %s: %s != %s\n", qPrintable(it.key()), snapshot(out).value(it.key()).constData(), it.value().constData());

        // Seletiva
        const QString part = file + ".parte";
        extractTo(l, Selection({"Dados é ção/sub"}), part, r);
        CHECK(snapshot(part).size() == 4);

        // Adicionar dentro de uma subpasta, substituir e remover
        put(t + "/novos/novo é.txt", "novo");
        put(t + "/novos/pasta nova/a.txt", "a");
        put(t + "/novos/texto.txt", "trocado");
        CHECK(addTo(l, {t + "/novos/novo é.txt", t + "/novos/pasta nova"}, "Dados é ção/sub", 6, r).clean());
        l = openArchive(file, r);
        CHECK(addTo(l, {t + "/novos/texto.txt"}, "Dados é ção", 6, r).clean());
        l = openArchive(file, r);
        CHECK(l.encrypted == (*c.password != 0));
        removeFrom(l, Selection({"Dados é ção/sub/pasta [1]", "Dados é ção/vazio", "Dados é ção/atalho"}), 6, r);
        l = openArchive(file, r);
        const QString after = file + ".depois";
        CHECK(extractTo(l, {}, after, r).clean());
        const auto now = snapshot(after);
        CHECK(get(after + "/Dados é ção/sub/novo é.txt") == "novo");
        CHECK(get(after + "/Dados é ção/sub/pasta nova/a.txt") == "a");
        CHECK(get(after + "/Dados é ção/texto.txt") == "trocado");
        CHECK(!now.contains("Dados é ção/vazio") && !now.contains("Dados é ção/atalho") && !now.contains("Dados é ção/sub/pasta [1]"));
        CHECK(get(after + "/Dados é ção/.oculto") == "segredo");
    }
    for (const char *ext : {"gz", "xz", "bz2"}) {
        const QString file = t + "/texto.txt." + ext;
        Context c;
        createArchive(file, {src + "/texto.txt"}, formatFromName(file), 6, false, c);
        const Listing l = openArchive(file, c);
        CHECK(l.entries.size() == 1 && l.entries[0].path == "texto.txt" && l.entries[0].size == QFileInfo(src + "/texto.txt").size());
        extractTo(l, {}, t + "/um-" + ext, c);
        CHECK(get(t + "/um-" + ext + "/texto.txt") == get(src + "/texto.txt"));
        CHECK(code([&] { createArchive(t + "/pasta." + ext, {src}, formatFromName(file), 6, false, c); }) == int(Err::Invalid));
    }
}

static void attacks(const QString &t)
{
    Context c;
    QDir().mkpath(t + "/alvo");
    for (const bool zip : {false, true}) {
        const QString evil = t + (zip ? "/mau.zip" : "/mau.tar"), out = t + (zip ? "/z" : "/t") + "/destino";
        craft(evil, {{"../fora.txt", "x"}, {"a/../../fora2.txt", "x"}, {"/abs.txt", "abs"}, {"bom.txt", "bom"}}, zip);
        const Report r = extractTo(openArchive(evil, c), {}, out, c);
        CHECK(r.blocked.size() == 2 && r.files == 2);
        CHECK(get(out + "/abs.txt") == "abs" && get(out + "/bom.txt") == "bom");
        CHECK(!QFileInfo::exists(out + "/../fora.txt") && !QFileInfo::exists(out + "/../fora2.txt") && !QFileInfo::exists("/abs.txt"));
        struct stat st{};
        ::stat(QFile::encodeName(out + "/bom.txt").constData(), &st);
        CHECK((st.st_mode & 07000) == 0);     // sem setuid
    }
    // Link para fora seguido de gravação através dele; cadeias de links; hardlink para fora; dispositivo
    craft(t + "/links.tar", {{"fuga", "", AE_IFLNK, "../../alvo"}, {"fuga/x.txt", "x"},
                             {"abs", "", AE_IFLNK, "/etc"}, {"d/", "", AE_IFDIR}, {"d/e/", "", AE_IFDIR}, {"d/e/l", "", AE_IFLNK, ".."},
                             {"m", "", AE_IFLNK, "d/e/l/../.."}, {"ok", "", AE_IFLNK, "bom.txt"}, {"bom.txt", "bom"},
                             {"hard", "", AE_IFREG, nullptr, "/etc/passwd"}, {"hard2", "", AE_IFREG, nullptr, "../x"},
                             {"hard3", "", AE_IFREG, nullptr, "bom.txt"}, {"fifo", "", AE_IFIFO}});
    const QString out = t + "/links/destino";
    const Report r = extractTo(openArchive(t + "/links.tar", c), {}, out, c);
    CHECK(QDir(t + "/alvo").isEmpty());
    CHECK(!QFileInfo(out + "/abs").isSymLink() && !QFileInfo(out + "/m").isSymLink() && !QFileInfo(out + "/fuga").isSymLink());
    CHECK(get(out + "/ok") == "bom" && get(out + "/hard3") == "bom");
    CHECK(!QFileInfo::exists(out + "/hard") && !QFileInfo::exists(out + "/hard2") && !QFileInfo::exists(out + "/fifo"));
    CHECK(r.blocked.size() == 5 && r.failed.size() >= 1);

    // Dois links inocentes que, juntos, sairiam da pasta
    craft(t + "/dupla.tar", {{"p/q/", "", AE_IFDIR}, {"p/q/sobe", "", AE_IFLNK, "../.."}, {"n", "", AE_IFLNK, "p/q/sobe"}, {"p/x", "", AE_IFLNK, "q/sobe/../alvo"}});
    extractTo(openArchive(t + "/dupla.tar", c), {}, t + "/dupla", c);
    CHECK(!QFileInfo(t + "/dupla/p/x").isSymLink());

    // Link que já existia no destino não é atravessado
    QDir().mkpath(t + "/previo");
    ::symlink(QFile::encodeName(t + "/alvo").constData(), QFile::encodeName(t + "/previo/pasta").constData());
    craft(t + "/previo.tar", {{"pasta/x.txt", "x"}});
    CHECK(extractTo(openArchive(t + "/previo.tar", c), {}, t + "/previo", c).blocked.size() == 1);
    CHECK(QDir(t + "/alvo").isEmpty());

    // Bomba: 2 GiB de zeros. Tamanho anunciado no ZIP; no GZ só se descobre durante a extração
    for (const char *ext : {"zip", "gz", "7z"}) {
        const QString big = t + "/zeros", bomb = t + "/bomba." + ext, dest = t + "/bomba-" + ext;
        put(big, "");
        CHECK(::truncate(QFile::encodeName(big).constData(), 2LL << 30) == 0);
        createArchive(bomb, {big}, formatFromName(bomb), 1, false, c);
        const Listing l = openArchive(bomb, c);
        CHECK(code([&] { extractTo(l, {}, dest, c); }) == int(Err::Suspicious));
        CHECK(!QFileInfo::exists(dest));
        if (QFileInfo::exists(dest)) std::fprintf(stderr, "   %s: %lld bytes\n", ext, (long long)QFileInfo(bomb).size());
        QFile::remove(big);
    }

    // Nome antigo do Windows (CP850) e nome que disfarça a extensão
    CHECK(decodeName("a\x87\xc6o.txt") == QString::fromUtf8("ação.txt"));
    CHECK(!displayName(QString("foto") + QChar(0x202e) + "gpj.exe").contains(QChar(0x202e)));
}

static void integrity(const QString &t)
{
    Context c;
    QByteArray data;
    for (int i = 0; i < 60000; ++i)
        data += QByteArray::number(i * 7919) + '\n';
    put(t + "/d/a.txt", data);
    put(t + "/d/b.txt", data + "b");
    for (const char *ext : {"zip", "7z", "tar.gz", "tar.xz"}) {
        const QString good = t + "/bom." + ext, bad = t + "/ruim." + ext;
        createArchive(good, {t + "/d"}, formatFromName(good), 6, false, c);
        QByteArray raw = get(good);
        for (int i = 0; i < 16; ++i)
            raw[raw.size() / 3 + i] = char(raw[raw.size() / 3 + i] ^ 0x5a);
        put(bad, raw);
        bool noticed = false;
        const QString out = t + "/ruim-" + ext;
        try {
            const Report r = extractTo(openArchive(bad, c), {}, out, c);
            noticed = !r.clean();
        } catch (const Failure &f) {
            noticed = f.code == Err::Corrupt;
        }
        CHECK(noticed);
        if (!noticed) std::fprintf(stderr, "   formato %s\n", ext);
        // Um arquivo danificado nunca fica no disco como se estivesse certo. No TAR.GZ a soma é uma
        // só, no fim de tudo: ali o que se garante é o aviso
        if (QLatin1String(ext) != QLatin1String("tar.gz"))
        for (const char *n : {"a.txt", "b.txt"})
            if (QFileInfo::exists(out + "/d/" + n))
                CHECK(get(out + "/d/" + n) == get(t + "/d/" + n));
        for (const QString &k : snapshot(out).keys())
            CHECK(!k.contains(".pzip-"));

        put(bad, get(good).left(get(good).size() / 2));
        noticed = false;
        try {
            noticed = !extractTo(openArchive(bad, c), {}, t + "/corte-" + ext, c).clean();
        } catch (const Failure &) {
            noticed = true;
        }
        CHECK(noticed);
    }
    put(t + "/lixo.zip", "isto não é um zip");
    CHECK(code([&] { openArchive(t + "/lixo.zip", c); }) == int(Err::Unsupported));
}

static void conflictsAndCancel(const QString &t)
{
    put(t + "/s/a.txt", "novo");
    put(t + "/s/b.txt", "novo");
    Context c;
    createArchive(t + "/a.zip", {t + "/s/a.txt", t + "/s/b.txt"}, Format::Zip, 6, false, c);
    const Listing l = openArchive(t + "/a.zip", c);
    const auto prepare = [&](const QString &d) { put(d + "/a.txt", "velho"); return d; };

    Context skip; skip.policy = Conflict::Skip;
    QString d = prepare(t + "/ignora");
    CHECK(extractTo(l, {}, d, skip).skipped.size() == 1 && get(d + "/a.txt") == "velho" && get(d + "/b.txt") == "novo");
    Context keep; keep.policy = Conflict::KeepBoth;
    d = prepare(t + "/ambos");
    extractTo(l, {}, d, keep);
    CHECK(get(d + "/a.txt") == "velho" && get(d + "/a (2).txt") == "novo");
    Context ask;
    int asked = 0;
    ask.onConflict = [&](const QString &) { ++asked; return ConflictAnswer{Conflict::Replace, true}; };
    d = prepare(t + "/troca");
    put(d + "/b.txt", "velho");
    extractTo(l, {}, d, ask);
    CHECK(asked == 1 && get(d + "/a.txt") == "novo" && get(d + "/b.txt") == "novo");
    // Sem resposta: cancela e não altera nada
    d = prepare(t + "/cancela");
    Context none;
    CHECK(code([&] { extractTo(l, {}, d, none); }) == int(Err::Cancelled));
    CHECK(get(d + "/a.txt") == "velho" && QDir(d).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size() == 1);

    // Cancelar no meio: nada pela metade, nem temporários; o arquivo original continua igual
    QByteArray noise(40 << 20, '\0');
    quint32 x = 1;
    for (char &b : noise) { x = x * 1664525u + 1013904223u; b = char(x >> 24); }
    put(t + "/g/grande.bin", noise);
    for (const char *ext : {"zip", "7z", "tar.gz"}) {
        const QString f = t + "/g." + ext;
        Context stop;
        stop.progress = [&](double v) { if (v > 0.2) stop.cancel = true; };
        CHECK(code([&] { createArchive(f, {t + "/g"}, formatFromName(f), 6, false, stop); }) == int(Err::Cancelled));
        CHECK(!QFileInfo::exists(f));
        createArchive(f, {t + "/g"}, formatFromName(f), 1, false, c);
        const QByteArray before = get(f);
        Context stop2;
        const Listing lg = openArchive(f, c);
        // O 7-Zip nem sempre informa o progresso a tempo num arquivo pequeno: ali quem cancela é um relógio
        const bool timed = lg.useSevenZip;
        if (!timed)
            stop2.progress = [&](double v) { if (v > 0.2) stop2.cancel = true; };
        std::thread timer([&] { std::this_thread::sleep_for(std::chrono::milliseconds(15)); if (timed) stop2.cancel = true; });
        const int r = code([&] { extractTo(lg, {}, t + "/gx", stop2); });
        timer.join();
        CHECK(r == int(Err::Cancelled) && !QFileInfo::exists(t + "/gx"));
        if (r != int(Err::Cancelled)) std::fprintf(stderr, "   %s: código %d\n", ext, r);
        Context stop3;
        stop3.progress = [&](double v) { if (v > 0.2) stop3.cancel = true; };
        put(t + "/outro.bin", noise.left(20 << 20) + "z");
        CHECK(code([&] { addTo(openArchive(f, c), {t + "/outro.bin"}, "", 6, stop3); }) == int(Err::Cancelled));
        CHECK(get(f) == before);
    }
    const QStringList left = QDir(t).entryList({".pzip-*", "*.tmp"}, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    CHECK(left.isEmpty());

    // "Extrair aqui": vários itens no topo ganham uma pasta; repetir não mistura
    Context h;
    QString dest;
    extractHere(l, h, &dest);
    CHECK(dest == t + "/a" && get(t + "/a/b.txt") == "novo");
    extractHere(l, h, &dest);
    CHECK(dest == t + "/a (2)");
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    if (!sz::available()) {
        std::fprintf(stderr, "Falta o 7-Zip (pacote 7zip)\n");
        return 1;
    }
    const QTemporaryDir tmp;
    const auto step = [&](const char *name, void (*f)(const QString &)) {
        const QString d = tmp.path() + '/' + name;
        QDir().mkpath(d);
        try {
            f(d);
        } catch (const Failure &e) {
            ++g_failed;
            std::fprintf(stderr, "FALHOU %s: %s\n", name, qPrintable(e.text));
        }
    };
    step("formatos", roundTrips);
    step("ataques", attacks);
    step("integridade", integrity);
    step("conflitos", conflictsAndCancel);
    std::fprintf(stderr, "%d verificações, %d falhas\n", g_total, g_failed);
    return g_failed ? 1 : 0;
}
