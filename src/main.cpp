// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include <QApplication>
#include <QFile>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlExtensionPlugin>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTextStream>
#include <QTimer>

#include <time.h>

#include "app/session.h"
#include "cli.h"
#include "ui/iconprovider.h"

Q_IMPORT_QML_PLUGIN(PZipPlugin)

int main(int argc, char *argv[])
{
    // 1) Linha de comando: funciona sem tela
    Request request;
    if (const int code = runCommandLine(argc, argv, &request); code >= 0)
        return code;

    // 2) Interface. QApplication só por causa dos diálogos de arquivo nativos do KDE.
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("PZip"));
    app.setOrganizationName(QStringLiteral("Perspicio"));
    app.setApplicationDisplayName(QStringLiteral("PZip"));
    app.setApplicationVersion(QStringLiteral(PZIP_VERSION));
    QGuiApplication::setDesktopFileName(QStringLiteral("pzip"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("pzip"), QIcon(QStringLiteral(":/pzip/icons/pzip.svg"))));

    QQuickStyle::setStyle(QStringLiteral("Basic"));
    if (QIcon::themeName().isEmpty() || QIcon::themeName() == QLatin1String("hicolor"))
        QIcon::setThemeName(QStringLiteral("breeze"));
    QIcon::setFallbackThemeName(QStringLiteral("hicolor"));

    Session::setRequest(request);
    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("icon"), new IconProvider);
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("PZip", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;

    // Medição: com PZIP_BENCH=1, imprime quando o primeiro quadro apareceu (relógio monotônico,
    // em ms) e a memória dois segundos depois, e sai.
    if (qEnvironmentVariableIsSet("PZIP_BENCH")) {
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        QObject::connect(window, &QQuickWindow::frameSwapped, window, [] {
            timespec t{};
            clock_gettime(CLOCK_MONOTONIC, &t);
            QTextStream(stdout) << "FRAME " << (t.tv_sec * 1000 + t.tv_nsec / 1000000) << Qt::endl;
            QTimer::singleShot(2000, qApp, [] {
                QFile f(QStringLiteral("/proc/self/smaps_rollup"));
                if (f.open(QIODevice::ReadOnly))
                    for (const QByteArray &line : f.readAll().split('\n'))
                        if (line.startsWith("Rss:") || line.startsWith("Pss:") || line.startsWith("Private_"))
                            QTextStream(stdout) << line << '\n';
                QCoreApplication::quit();
            });
        }, Qt::SingleShotConnection);
    }
    return app.exec();
}
