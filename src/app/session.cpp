// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "app/session.h"

#include "core/engine.h"
#include "core/paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QStandardPaths>
#include <QThread>

using namespace pzip;

namespace {

Request g_request;

QStringList toPaths(const QList<QUrl> &urls)
{
    QStringList r;
    for (const QUrl &u : urls)
        if (u.isLocalFile())
            r << QDir::cleanPath(u.toLocalFile());
    return r;
}

QString plural(int n, const QString &one, const QString &many) { return n == 1 ? one : many.arg(n); }

} // namespace

Session::Session(const Request &request, QObject *parent)
    : QObject(parent)
    , m_request(request)
    , m_model(this)
{
    // Sobras de arrastos de execuções anteriores
    const QDir cache(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/pzip"));
    for (const QFileInfo &i : cache.entryInfoList({QStringLiteral("drag-*")}, QDir::Dirs | QDir::NoSymLinks))
        if (!QFileInfo::exists(QStringLiteral("/proc/") + i.fileName().section(QLatin1Char('-'), 1, 1)))
            QDir(i.absoluteFilePath()).removeRecursively();
}

Session::~Session()
{
    if (m_thread) {
        cancel();
        m_thread->wait();
        delete m_thread;
    }
    // Quem recebeu o último arrasto ainda pode estar copiando: fica para a próxima abertura
    if (m_lastDrag.isValid() && m_lastDrag.elapsed() < 30000)
        m_dragDirs.back()->setAutoRemove(false);
}

void Session::setRequest(const Request &r) { g_request = r; }

Session *Session::create(QQmlEngine *, QJSEngine *) { return new Session(g_request); }

QString Session::fileName() const { return m_listing ? labelName(QFileInfo(m_listing->file).fileName()) : QString(); }
QString Session::baseName() const { return m_listing ? stripSuffix(QFileInfo(m_listing->file).fileName()) : QString(); }
bool Session::editable() const { return m_listing && canEdit(m_listing->format) && QFileInfo(m_listing->file).isWritable(); }

QString Session::folder() const
{
    if (!m_listing)
        return QDir::homePath();
    const QFileInfo dir(QFileInfo(m_listing->file).absolutePath());
    return dir.isWritable() ? dir.filePath() : QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
}

QString Session::summary() const
{
    if (!m_listing)
        return {};
    QStringList p{plural(m_files, tr("1 arquivo"), tr("%1 arquivos")),
                  QLocale().formattedDataSize(m_listing->totalSize, 1, QLocale::DataSizeTraditionalFormat),
                  formatName(m_listing->format)};
    if (m_listing->encrypted)
        p << tr("protegido por senha");
    if (m_listing->blocked > 0)
        p << plural(m_listing->blocked, tr("1 item perigoso bloqueado"), tr("%1 itens perigosos bloqueados"));
    return p.join(QStringLiteral("  ·  "));
}

// ---------- Execução ----------

void Session::run(Job job)
{
    if (m_thread)
        return;
    m_pending.reset();
    m_ctx = std::make_unique<Context>();
    m_ctx->password = job.opening ? m_newPassword : m_password;
    m_ctx->allowLarge = m_allowLarge;
    auto last = std::make_shared<std::atomic<int>>(-2);
    m_ctx->progress = [this, last](double v) {
        // A janela só é avisada quando a porcentagem muda
        const int pc = v < 0 ? -1 : int(v * 200);
        if (last->exchange(pc) != pc)
            QMetaObject::invokeMethod(this, [this, v] {
                if (m_ctx && !m_ctx->cancel) {
                    m_progress = v;
                    emit progressChanged();
                }
            }, Qt::QueuedConnection);
    };
    m_ctx->onConflict = [this](const QString &path) {
        QMutexLocker lock(&m_mutex);
        m_hasAnswer = false;
        const QString name = labelName(QFileInfo(path).fileName());
        const QString dir = labelName(QFileInfo(m_lastDest + QLatin1Char('/') + path).dir().dirName());
        QMetaObject::invokeMethod(this, [this, name, dir] { emit conflictAsked(name, dir); }, Qt::QueuedConnection);
        while (!m_hasAnswer && !m_ctx->cancel)
            m_answered.wait(&m_mutex, 200);
        return m_hasAnswer ? m_answer : ConflictAnswer{};
    };

    m_activity = job.label;
    m_progress = -1;
    auto failure = std::make_shared<std::shared_ptr<Failure>>();
    const auto work = job.work;
    m_thread = QThread::create([this, work, failure] {
        try {
            work(*m_ctx);
        } catch (const Failure &f) {
            *failure = std::make_shared<Failure>(f);
        } catch (const std::bad_alloc &) {
            *failure = std::make_shared<Failure>(Failure{Err::Io, QStringLiteral("Memória insuficiente")});
        } catch (const std::exception &e) {
            *failure = std::make_shared<Failure>(Failure{Err::Io, QString::fromLocal8Bit(e.what())});
        }
    });
    connect(m_thread, &QThread::finished, this, [this, job, failure] {
        m_thread->deleteLater();
        m_thread = nullptr;
        finished(job, *failure);
        emit busyChanged();
    });
    emit busyChanged();
    emit progressChanged();
    m_thread->start();
}

void Session::finished(const Job &job, const std::shared_ptr<Failure> &failure)
{
    m_allowLarge = false;
    if (!failure) {
        if (job.done)
            job.done();
        return;
    }
    switch (failure->code) {
    case Err::PasswordNeeded:
    case Err::WrongPassword:
        m_pending = std::make_unique<Job>(job);
        emit passwordNeeded(failure->code == Err::WrongPassword);
        return;
    case Err::Suspicious:
        m_pending = std::make_unique<Job>(job);
        emit largeContent(failure->text);
        return;
    case Err::Cancelled:
        m_queue.clear();
        m_task = false;
        emit message(tr("Cancelado"));
        return;
    default:
        m_queue.clear();
        m_task = false;
        emit failed(failure->text);
    }
}

void Session::cancel()
{
    if (m_ctx)
        m_ctx->cancel = true;
    m_answered.wakeAll();
    if (m_thread) {
        // O XZ e o 7Z só param no fim do bloco em andamento: a janela avisa que o pedido foi recebido
        m_activity = tr("Cancelando…");
        m_progress = -1;
        emit busyChanged();
        emit progressChanged();
    }
}

void Session::submitPassword(const QString &password)
{
    if (!m_pending)
        return;
    const Job job = *m_pending;
    (job.opening ? m_newPassword : m_password) = password;
    run(job);
}

void Session::allowLarge()
{
    if (!m_pending)
        return;
    m_allowLarge = true;
    run(Job(*m_pending));
}

void Session::dropPending()
{
    if (m_pending && !m_pending->opening)
        m_password.clear();
    m_pending.reset();
    m_queue.clear();
    m_task = false;
}

void Session::answerConflict(const QString &action, bool all)
{
    const QMutexLocker lock(&m_mutex);
    m_answer = {action == QLatin1String("replace") ? Conflict::Replace : action == QLatin1String("skip") ? Conflict::Skip
                : action == QLatin1String("keep") ? Conflict::KeepBoth : Conflict::Cancel, all};
    m_hasAnswer = true;
    m_answered.wakeAll();
}

void Session::showReport(const Report &r, const QString &ok)
{
    if (r.clean()) {
        emit message(r.skipped.isEmpty() ? ok : ok + QStringLiteral("  ·  ")
                     + plural(int(r.skipped.size()), tr("1 item ignorado"), tr("%1 itens ignorados")));
        return;
    }
    m_taskClean = false;
    QStringList blocked, failed;
    for (const QString &s : r.blocked)
        blocked << displayName(s);
    for (const QString &s : r.failed)
        failed << displayName(s);
    if (r.damaged)
        failed << tr("O arquivo está danificado ou incompleto. O que estava inteiro foi aproveitado.");
    emit reported(ok, blocked, failed);
}

// ---------- Abrir ----------

void Session::openPath(const QString &path, std::function<void()> then, const QString &password)
{
    if (busy())
        return;
    struct Result { std::shared_ptr<Listing> listing; std::shared_ptr<EntryTree> tree; };
    auto result = std::make_shared<Result>();
    m_newPassword = password;
    run({tr("Abrindo “%1”").arg(labelName(QFileInfo(path).fileName())),
         [path, result](Context &ctx) {
             result->listing = std::make_shared<Listing>(openArchive(path, ctx));
             result->tree = std::make_shared<EntryTree>(*result->listing);
         },
         [this, result, then] {
             m_listing = result->listing;
             m_password = std::exchange(m_newPassword, {});
             m_files = result->tree->files;
             m_model.setTree(result->tree, {});
             emit archiveChanged();
             if (then)
                 then();
         },
         true});
}

void Session::open(const QUrl &url) { openPath(url.toLocalFile()); }

void Session::reload(const QString &note)
{
    struct Result { std::shared_ptr<Listing> listing; std::shared_ptr<EntryTree> tree; };
    auto result = std::make_shared<Result>();
    const QString path = m_listing->file, dir = m_model.dir();
    run({tr("Atualizando"),
         [path, result](Context &ctx) {
             result->listing = std::make_shared<Listing>(openArchive(path, ctx));
             result->tree = std::make_shared<EntryTree>(*result->listing);
         },
         [this, result, dir, note] {
             m_listing = result->listing;
             m_files = result->tree->files;
             m_model.setTree(result->tree, dir);
             emit archiveChanged();
             if (!note.isEmpty())
                 emit message(note);
         }});
}

void Session::close()
{
    if (busy())
        return;
    m_listing.reset();
    m_password.clear();
    m_model.setTree(nullptr, {});
    emit archiveChanged();
}

bool Session::isArchive(const QUrl &url) const
{
    const QFileInfo i(url.toLocalFile());
    if (!i.isFile())
        return false;
    try {
        return formatFromMagic(i.filePath()) != Format::Unknown;
    } catch (const Failure &) {
        return false;
    }
}

// ---------- Extrair ----------

void Session::extract(const QVariantList &rows, const QString &dest)
{
    if (!m_listing || busy())
        return;
    auto report = std::make_shared<Report>();
    const auto listing = m_listing;
    const Selection sel(m_model.pathsAt(rows));
    m_lastDest = dest;
    run({tr("Extraindo “%1”").arg(fileName()),
         [listing, sel, dest, report](Context &ctx) { *report = extractTo(*listing, sel, dest, ctx); },
         [this, dest, report] { showReport(*report, tr("Extraído em “%1”").arg(labelName(QDir(dest).dirName()))); }});
}

void Session::extractForDrag(const QVariantList &rows)
{
    if (!m_listing || busy() || rows.isEmpty())
        return;
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/pzip");
    QDir().mkpath(cache);
    // Uma pasta só do usuário (0700), apagada quando o PZip fecha
    auto dir = std::make_unique<QTemporaryDir>(cache + QStringLiteral("/drag-%1-XXXXXX").arg(QCoreApplication::applicationPid()));
    if (!dir->isValid())
        return;
    const QString path = dir->path();
    m_dragDirs.push_back(std::move(dir));
    const auto listing = m_listing;
    const QStringList picked = m_model.pathsAt(rows);
    auto report = std::make_shared<Report>();
    m_lastDest = path;
    run({tr("Preparando para arrastar"),
         [listing, picked, path, report](Context &ctx) { *report = extractTo(*listing, Selection(picked), path, ctx); },
         [this, picked, path, report] {
             if (!report->clean())
                 showReport(*report, tr("Arrastar"));
             QStringList urls;
             for (const QString &p : picked)
                 if (const QString f = path + QLatin1Char('/') + p; QFileInfo::exists(f))
                     urls << QString::fromLatin1(QUrl::fromLocalFile(f).toEncoded());
             m_lastDrag.start();
             emit dragReady(urls);
         }});
}

// ---------- Alterar ----------

QStringList Session::existing(const QList<QUrl> &urls) const
{
    QStringList r;
    for (const QString &p : toPaths(urls))
        if (const QString n = QFileInfo(p).fileName(); m_model.hasName(n))
            r << labelName(n);
    return r;
}

void Session::add(const QList<QUrl> &urls)
{
    const QStringList paths = toPaths(urls);
    if (!m_listing || busy() || paths.isEmpty())
        return;
    auto report = std::make_shared<Report>();
    const auto listing = m_listing;
    const QString dir = m_model.dir();
    run({tr("Adicionando a “%1”").arg(fileName()),
         [listing, paths, dir, report](Context &ctx) { *report = addTo(*listing, paths, dir, 6, ctx); },
         [this, report] {
             const QString ok = plural(report->files, tr("1 arquivo adicionado"), tr("%1 arquivos adicionados"));
             if (!report->clean())
                 showReport(*report, ok);
             reload(report->clean() ? ok : QString());
         }});
}

void Session::remove(const QVariantList &rows)
{
    const QStringList paths = m_model.pathsAt(rows);
    if (!m_listing || busy() || paths.isEmpty())
        return;
    const auto listing = m_listing;
    run({tr("Removendo de “%1”").arg(fileName()),
         [listing, paths](Context &ctx) { removeFrom(*listing, Selection(paths), 6, ctx); },
         [this, paths] { reload(plural(int(paths.size()), tr("1 item removido"), tr("%1 itens removidos"))); }});
}

// ---------- Criar ----------

QVariantMap Session::suggest(const QList<QUrl> &urls, const QString &format) const
{
    const QStringList paths = toPaths(urls);
    if (paths.isEmpty())
        return {};
    const QFileInfo first(paths.constFirst());
    // GZ, XZ e BZ2 guardam um arquivo só; para o resto entra o TAR antes
    const bool single = paths.size() == 1 && first.isFile() && !first.isSymLink();
    const bool stream = format == QLatin1String("gz") || format == QLatin1String("xz") || format == QLatin1String("bz2");
    const QString name = paths.size() > 1 ? first.dir().dirName() : first.isDir() ? first.fileName() : stripSuffix(first.fileName());
    const QString ext = stream && single ? (first.suffix().isEmpty() ? QString() : QLatin1Char('.') + first.suffix()) + QLatin1Char('.') + format
                      : stream ? QStringLiteral(".tar.") + format : QLatin1Char('.') + format;
    return {{QStringLiteral("name"), name.isEmpty() ? tr("Arquivo") : name},
            {QStringLiteral("suffix"), ext},
            {QStringLiteral("folder"), QFileInfo(first.absolutePath()).isWritable() ? first.absolutePath() : QDir::homePath()}};
}

bool Session::pathExists(const QString &path) const { return QFileInfo::exists(path) || QFileInfo(path).isSymLink(); }

void Session::compress(const QList<QUrl> &urls, const QString &path, int level, const QString &password)
{
    const QStringList paths = toPaths(urls);
    if (busy() || paths.isEmpty())
        return;
    auto report = std::make_shared<Report>();
    run({tr("Criando “%1”").arg(labelName(QFileInfo(path).fileName())),
         [=](Context &ctx) {
             ctx.password = password;
             *report = createArchive(path, paths, formatFromName(path), level, true, ctx);
         },
         [this, report, path, password] {
             showReport(*report, tr("Criado “%1”").arg(labelName(QFileInfo(path).fileName())));
             // Abre o que acabou de criar; a senha já é conhecida
             openPath(path, {}, password);
         }});
}

// ---------- Linha de comando com janela ----------

void Session::start()
{
    if (m_request.files.isEmpty())
        return;
    if (m_request.kind == Request::Open)
        return openPath(m_request.files.constFirst());
    if (m_request.kind == Request::Compress) {
        QList<QUrl> urls;
        for (const QString &f : std::as_const(m_request.files))
            urls << QUrl::fromLocalFile(f);
        emit compressRequested(urls, m_request.target);
        return;
    }
    m_task = true;
    m_queue = m_request.files;
    nextTask();
}

void Session::nextTask()
{
    if (m_queue.isEmpty()) {
        m_task = false;
        if (m_taskClean)
            emit taskFinished();
        return;
    }
    openPath(m_queue.takeFirst(), [this] {
        // Depois de abrir: roda quando a thread anterior já terminou
        QMetaObject::invokeMethod(this, [this] {
            auto report = std::make_shared<Report>();
            auto dest = std::make_shared<QString>(m_request.target);
            const auto listing = m_listing;
            const bool here = m_request.kind == Request::ExtractHere;
            m_lastDest = here ? folder() : m_request.target;
            run({tr("Extraindo “%1”").arg(fileName()),
                 [=](Context &ctx) { *report = here ? extractHere(*listing, ctx, dest.get()) : extractTo(*listing, {}, *dest, ctx); },
                 [this, report, dest] {
                     showReport(*report, tr("Extraído em “%1”").arg(labelName(QDir(*dest).dirName())));
                     QMetaObject::invokeMethod(this, &Session::nextTask, Qt::QueuedConnection);
                 }});
        }, Qt::QueuedConnection);
    });
}
