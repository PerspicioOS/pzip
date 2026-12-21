// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "app/settings.h"

#include <QStandardPaths>

namespace {
Settings *g_instance = nullptr;
}

Settings::Settings(const QString &file, QObject *parent)
    : QObject(parent)
    , m_s(file, QSettings::IniFormat)
{
    if (!g_instance)
        g_instance = this;
}

Settings *Settings::instance()
{
    if (!g_instance)
        g_instance = new Settings(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                                  + QStringLiteral("/Perspicio/PZip.conf"));
    return g_instance;
}

Settings *Settings::create(QQmlEngine *, QJSEngine *)
{
    QJSEngine::setObjectOwnership(instance(), QJSEngine::CppOwnership);
    return instance();
}

QString Settings::choice(const char *key, std::initializer_list<const char *> known) const
{
    const QString v = m_s.value(QString::fromLatin1(key)).toString();
    for (const char *k : known)
        if (v == QLatin1String(k))
            return v;
    return QString::fromLatin1(*known.begin());
}

void Settings::set(const char *key, const QVariant &value)
{
    const QString k = QString::fromLatin1(key);
    if (m_s.contains(k) && m_s.value(k).toString() == value.toString())
        return;
    m_s.setValue(k, value);
    emit changed();
}
