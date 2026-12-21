// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include "app/entrymodel.h"
#include "cli.h"

#include <QElapsedTimer>
#include <QMutex>
#include <QQmlEngine>
#include <QTemporaryDir>
#include <QUrl>
#include <QWaitCondition>

#include <memory>

class QThread;

// Liga a janela ao motor: guarda o arquivo aberto e roda uma operação por vez, em outra thread.
class Session : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(EntryModel *model READ model CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(bool loaded READ loaded NOTIFY archiveChanged)
    Q_PROPERTY(QString fileName READ fileName NOTIFY archiveChanged)
    Q_PROPERTY(QString baseName READ baseName NOTIFY archiveChanged)
    Q_PROPERTY(QString folder READ folder NOTIFY archiveChanged)
    Q_PROPERTY(QString summary READ summary NOTIFY archiveChanged)
    Q_PROPERTY(bool editable READ editable NOTIFY archiveChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString activity READ activity NOTIFY busyChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)

public:
    explicit Session(const Request &request, QObject *parent = nullptr);
    ~Session() override;
    static void setRequest(const Request &r);
    static Session *create(QQmlEngine *, QJSEngine *);

    EntryModel *model() { return &m_model; }
    QString version() const { return QStringLiteral(PZIP_VERSION); }
    bool loaded() const { return m_listing != nullptr; }
    QString fileName() const;
    QString baseName() const;
    QString folder() const;
    QString summary() const;
    bool editable() const;
    bool busy() const { return m_thread != nullptr; }
    QString activity() const { return m_activity; }
    double progress() const { return m_progress; }

    Q_INVOKABLE void start();       // o que a linha de comando pediu
    Q_INVOKABLE void open(const QUrl &url);
    Q_INVOKABLE void close();
    Q_INVOKABLE bool isArchive(const QUrl &url) const;

    Q_INVOKABLE void extract(const QVariantList &rows, const QString &dest);
    Q_INVOKABLE void extractForDrag(const QVariantList &rows);
    Q_INVOKABLE void add(const QList<QUrl> &urls);
    Q_INVOKABLE QStringList existing(const QList<QUrl> &urls) const;    // nomes que já estão na pasta aberta
    Q_INVOKABLE void remove(const QVariantList &rows);

    // Criar: nome sugerido, extensão resultante e gravação
    Q_INVOKABLE QVariantMap suggest(const QList<QUrl> &urls, const QString &format) const;
    Q_INVOKABLE bool pathExists(const QString &path) const;
    Q_INVOKABLE void compress(const QList<QUrl> &urls, const QString &path, int level, const QString &password);

    Q_INVOKABLE QString toLocal(const QUrl &url) const { return url.toLocalFile(); }
    Q_INVOKABLE QUrl toUrl(const QString &path) const { return QUrl::fromLocalFile(path); }

    Q_INVOKABLE void cancel();
    Q_INVOKABLE void submitPassword(const QString &password);
    Q_INVOKABLE void allowLarge();
    Q_INVOKABLE void dropPending();     // desistiu da senha ou do conteúdo grande demais
    Q_INVOKABLE void answerConflict(const QString &action, bool all);

signals:
    void archiveChanged();
    void busyChanged();
    void progressChanged();

    void message(const QString &text);
    void failed(const QString &text);
    void reported(const QString &title, const QStringList &blocked, const QStringList &problems);
    void passwordNeeded(bool wrong);
    void largeContent(const QString &text);
    void conflictAsked(const QString &name, const QString &folder);
    void dragReady(const QStringList &urls);
    void compressRequested(const QList<QUrl> &urls, const QString &path);
    void taskFinished();                // operação do menu de contexto concluída sem problemas

private:
    struct Job {
        QString label;
        std::function<void(pzip::Context &)> work;
        std::function<void()> done;
        bool opening = false;
    };
    void run(Job job);
    void finished(const Job &job, const std::shared_ptr<pzip::Failure> &failure);
    void openPath(const QString &path, std::function<void()> then = {}, const QString &password = {});
    void reload(const QString &note);
    void showReport(const pzip::Report &r, const QString &ok);
    void nextTask();

    Request m_request;
    QStringList m_queue;
    QString m_lastDest;
    bool m_task = false, m_taskClean = true;

    std::shared_ptr<const pzip::Listing> m_listing;
    int m_files = 0;
    EntryModel m_model;
    QString m_password, m_newPassword;
    bool m_allowLarge = false;

    QThread *m_thread = nullptr;
    std::unique_ptr<pzip::Context> m_ctx;
    std::unique_ptr<Job> m_pending;
    QString m_activity;
    double m_progress = -1;

    QMutex m_mutex;
    QWaitCondition m_answered;
    pzip::ConflictAnswer m_answer;
    bool m_hasAnswer = false;

    std::vector<std::unique_ptr<QTemporaryDir>> m_dragDirs;
    QElapsedTimer m_lastDrag;
};
