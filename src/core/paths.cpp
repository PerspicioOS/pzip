// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "core/paths.h"

#include <QFile>
#include <QFileInfo>
#include <QStringDecoder>

namespace pzip {

namespace {
constexpr int kMaxName = 255;
constexpr int kMaxPath = 4000;

// Metade alta da CP850, usada pelos ZIPs antigos do Windows em português
const char16_t kCp850[129] =
    u"ÇüéâäàåçêëèïîìÄÅÉæÆôöòûùÿÖÜø£Ø×ƒáíóúñÑªº¿®¬½¼¡«»░▒▓│┤ÁÂÀ©╣║╗╝¢¥┐"
    u"└┴┬├─┼ãÃ╚╔╩╦╠═╬¤ðÐÊËÈıÍÎÏ┘┌█▄¦Ì▀ÓßÔÒõÕµþÞÚÛÙýÝ¯´\u00AD±‗¾¶§÷¸°¨·¹³²■\u00A0";

struct Suffix { const char *text; Format format; };
const Suffix kSuffixes[] = {
    {".tar.gz", Format::TarGz}, {".tgz", Format::TarGz},
    {".tar.xz", Format::TarXz}, {".txz", Format::TarXz},
    {".tar.bz2", Format::TarBz2}, {".tbz2", Format::TarBz2}, {".tbz", Format::TarBz2},
    {".zip", Format::Zip}, {".7z", Format::SevenZip}, {".tar", Format::Tar},
    {".gz", Format::Gz}, {".xz", Format::Xz}, {".bz2", Format::Bz2}, {".rar", Format::Rar},
};
} // namespace

bool safePath(const QString &raw, QString *out)
{
    out->clear();
    QStringList parts;
    for (const QString &c : raw.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        if (c == QLatin1String("."))
            continue;
        if (c == QLatin1String("..") || c.contains(QChar(0)) || c.toUtf8().size() > kMaxName)
            return false;
        parts << c;
    }
    *out = parts.join(QLatin1Char('/'));
    return out->toUtf8().size() <= kMaxPath;
}

bool safeLinkTarget(const QString &linkPath, const QString &target)
{
    if (target.isEmpty() || target.startsWith(QLatin1Char('/')) || target.contains(QChar(0)))
        return false;
    qsizetype depth = linkPath.count(QLatin1Char('/'));
    bool named = false;
    for (const QString &c : target.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        if (c == QLatin1String("."))
            continue;
        if (c == QLatin1String("..")) {
            // ".." depois de um nome poderia atravessar outro link: recusado
            if (named || depth == 0)
                return false;
            --depth;
        } else {
            named = true;
        }
    }
    return true;
}

QString decodeName(const char *bytes)
{
    const QByteArray raw(bytes);
    QStringDecoder utf8(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString s = utf8(raw);
    if (!utf8.hasError())
        return s;
    QString r;
    r.reserve(raw.size());
    for (const char c : raw) {
        const auto u = static_cast<unsigned char>(c);
        r += u < 0x80 ? QChar(u) : QChar(kCp850[u - 0x80]);
    }
    return r;
}

QString displayName(const QString &name)
{
    QString r = name;
    for (QChar &c : r) {
        const char16_t u = c.unicode();
        if (u < 0x20 || (u >= 0x7f && u < 0xa0) || (u >= 0x202a && u <= 0x202e) || (u >= 0x2066 && u <= 0x2069)
            || u == 0x200e || u == 0x200f || u == 0x2028 || u == 0x2029)
            c = QChar(0xfffd);
    }
    return r;
}

QString labelName(const QString &name) { return displayName(name).replace(QLatin1Char('<'), QChar(0x2039)); }

Format formatFromName(const QString &fileName)
{
    for (const Suffix &s : kSuffixes)
        if (fileName.endsWith(QLatin1String(s.text), Qt::CaseInsensitive))
            return s.format;
    return Format::Unknown;
}

Format formatFromMagic(const QString &file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly))
        throw Failure{Err::Io, QStringLiteral("Não foi possível abrir “%1”: %2").arg(QFileInfo(file).fileName(), f.errorString())};
    const QByteArray h = f.read(512);
    if (h.startsWith("PK\x03\x04") || h.startsWith("PK\x05\x06"))
        return Format::Zip;
    if (h.startsWith("7z\xBC\xAF\x27\x1C"))
        return Format::SevenZip;
    if (h.startsWith("Rar!\x1A\x07"))
        return Format::Rar;
    if (h.startsWith("\x1F\x8B"))
        return Format::Gz;
    if (h.startsWith(QByteArray("\xFD" "7zXZ\0", 6)))
        return Format::Xz;
    if (h.startsWith("BZh"))
        return Format::Bz2;
    if (h.mid(257, 5) == "ustar" || formatFromName(file) == Format::Tar)
        return Format::Tar;
    return Format::Unknown;
}

QString suffixOf(Format f)
{
    for (const Suffix &s : kSuffixes)
        if (s.format == f)
            return QString::fromLatin1(s.text);
    return {};
}

QString formatName(Format f)
{
    if (f == Format::TarOther)
        return QStringLiteral("TAR");
    return suffixOf(f).mid(1).toUpper();
}

QString stripSuffix(const QString &fileName)
{
    for (const Suffix &s : kSuffixes) {
        const qsizetype n = qsizetype(qstrlen(s.text));
        if (fileName.size() > n && fileName.endsWith(QLatin1String(s.text), Qt::CaseInsensitive))
            return fileName.chopped(n);
    }
    const qsizetype dot = fileName.lastIndexOf(QLatin1Char('.'));
    return dot > 0 ? fileName.left(dot) : fileName;
}

bool canEdit(Format f)
{
    switch (f) {
    case Format::Zip: case Format::SevenZip: case Format::Tar:
    case Format::TarGz: case Format::TarXz: case Format::TarBz2: return true;
    default: return false;
    }
}

bool canEncrypt(Format f) { return f == Format::Zip || f == Format::SevenZip; }

QString freeName(const QString &dir, const QString &name)
{
    const QString base = dir + QLatin1Char('/');
    const auto taken = [&](const QString &n) { const QFileInfo i(base + n); return i.exists() || i.isSymLink(); };
    if (!taken(name))
        return name;
    // A extensão fica no fim: "foto (2).jpg", "copia (2).tar.gz"
    const QString known = formatFromName(name) != Format::Unknown ? name.mid(stripSuffix(name).size()) : QString();
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    const QString ext = !known.isEmpty() ? known : dot > 0 ? name.mid(dot) : QString();
    const QString stem = name.chopped(ext.size());
    for (int i = 2;; ++i) {
        const QString n = QStringLiteral("%1 (%2)%3").arg(stem).arg(i).arg(ext);
        if (!taken(n))
            return n;
    }
}

} // namespace pzip
