// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QSettings>

// Preferências em ~/.config/Perspicio/PZip.conf ($XDG_CONFIG_HOME respeitado).
class Settings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY changed)          // system, light, dark
    Q_PROPERTY(QString format READ format WRITE setFormat NOTIFY changed)       // zip, 7z, tar, gz, xz, bz2
    Q_PROPERTY(int level READ level WRITE setLevel NOTIFY changed)              // 0, 2, 6, 9
    Q_PROPERTY(bool ownFolder READ ownFolder WRITE setOwnFolder NOTIFY changed) // extrair numa pasta com o nome do arquivo

public:
    // Sem construtor padrão: com ele, o QML criaria outra instância em vez de usar create()
    explicit Settings(const QString &file, QObject *parent = nullptr);
    static Settings *instance();
    static Settings *create(QQmlEngine *, QJSEngine *);

    QString theme() const { return choice("view/theme", {"system", "light", "dark"}); }
    void setTheme(const QString &v) { set("view/theme", v); }
    QString format() const { return choice("archive/format", {"zip", "7z", "tar", "gz", "xz", "bz2"}); }
    void setFormat(const QString &v) { set("archive/format", v); }
    int level() const { return choice("archive/level", {"6", "0", "2", "9"}).toInt(); }
    void setLevel(int v) { set("archive/level", v); }
    bool ownFolder() const { return m_s.value(QStringLiteral("extract/ownFolder"), true).toBool(); }
    void setOwnFolder(bool v) { set("extract/ownFolder", v); }

signals:
    void changed();

private:
    // Valor guardado, se for um dos conhecidos; senão, o primeiro da lista (o padrão)
    QString choice(const char *key, std::initializer_list<const char *> known) const;
    void set(const char *key, const QVariant &value);

    QSettings m_s;
};
