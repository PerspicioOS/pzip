// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#include "app/entrymodel.h"

#include "core/paths.h"

#include <QCollator>
#include <QLocale>
#include <QMimeDatabase>

#include <algorithm>

EntryTree::EntryTree(const pzip::Listing &l)
{
    nodes.push_back({});
    nodes[0].isDir = true;
    dirs.insert(QString(), 0);
    const auto addNode = [this](const QString &name, int parent, bool dir) {
        const int id = int(nodes.size());
        Node n;
        n.name = name;
        n.parent = parent;
        n.isDir = dir;
        nodes.push_back(std::move(n));
        nodes[size_t(parent)].children.push_back(id);
        return id;
    };
    // Muitos arquivos não trazem as pastas como itens: elas são deduzidas dos caminhos
    const auto dirNode = [&](const QString &path) {
        if (const int id = findDir(path); id >= 0)
            return id;
        int parent = 0;
        for (qsizetype from = 0; from <= path.size();) {
            qsizetype to = path.indexOf(QLatin1Char('/'), from);
            if (to < 0)
                to = path.size();
            const QString part = path.left(to);
            int id = findDir(part);
            if (id < 0) {
                id = addNode(path.mid(from, to - from), parent, true);
                dirs.insert(part, id);
            }
            parent = id;
            from = to + 1;
        }
        return parent;
    };
    QHash<QString, int> seen;
    for (const pzip::Entry &e : l.entries) {
        if (e.isDir) {
            dirNode(e.path);
            continue;
        }
        const qsizetype slash = e.path.lastIndexOf(QLatin1Char('/'));
        int id = seen.value(e.path, -1);
        if (id < 0) {
            const int parent = slash < 0 ? 0 : dirNode(e.path.left(slash));
            id = addNode(e.path.mid(slash + 1), parent, false);
            seen.insert(e.path, id);
            ++files;
        }
        nodes[size_t(id)].size = e.size;
        nodes[size_t(id)].isLink = e.isLink;
    }
    for (size_t i = nodes.size() - 1; i > 0; --i)
        nodes[size_t(nodes[i].parent)].size += qMax<qint64>(nodes[i].size, 0);
}

QString EntryTree::pathOf(int node) const
{
    QString p = nodes[size_t(node)].name;
    for (int i = nodes[size_t(node)].parent; i > 0; i = nodes[size_t(i)].parent)
        p = nodes[size_t(i)].name + QLatin1Char('/') + p;
    return p;
}

void EntryModel::setTree(std::shared_ptr<EntryTree> tree, const QString &dir)
{
    m_tree = std::move(tree);
    QString d = dir;
    while (m_tree && !d.isEmpty() && m_tree->findDir(d) < 0)
        d = d.left(qMax<qsizetype>(0, d.lastIndexOf(QLatin1Char('/'))));
    goTo(d);
}

void EntryModel::goTo(const QString &dir)
{
    beginResetModel();
    m_dir = dir;
    m_rows.clear();
    const int id = m_tree ? m_tree->findDir(dir) : -1;
    if (id >= 0) {
        m_rows = m_tree->nodes[size_t(id)].children;
        QCollator c;
        c.setNumericMode(true);
        c.setCaseSensitivity(Qt::CaseInsensitive);
        std::sort(m_rows.begin(), m_rows.end(), [&](int a, int b) {
            const auto &x = m_tree->nodes[size_t(a)], &y = m_tree->nodes[size_t(b)];
            return x.isDir != y.isDir ? x.isDir : c.compare(x.name, y.name) < 0;
        });
    }
    endResetModel();
    emit dirChanged();
}

bool EntryModel::enter(int row)
{
    if (row < 0 || row >= count() || !m_tree->nodes[size_t(m_rows[size_t(row)])].isDir)
        return false;
    goTo(m_tree->pathOf(m_rows[size_t(row)]));
    return true;
}

const EntryModel::Type &EntryModel::typeOf(const QString &name) const
{
    const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    const QString key = dot > 0 ? name.mid(dot).toLower() : name;
    auto it = m_types.find(key);
    if (it == m_types.end()) {
        if (m_types.size() > 5000)
            m_types.clear();
        static const QMimeDatabase db;
        const QMimeType t = db.mimeTypeForFile(name, QMimeDatabase::MatchExtension);
        it = m_types.insert(key, t.isDefault() ? Type{tr("Arquivo"), QStringLiteral("application-octet-stream")}
                                               : Type{t.comment(), t.iconName()});
    }
    return *it;
}

QVariant EntryModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= count())
        return {};
    const EntryTree::Node &n = m_tree->nodes[size_t(m_rows[size_t(index.row())])];
    switch (role) {
    case NameRole: return pzip::displayName(n.name);
    case SizeRole: return n.size < 0 ? QStringLiteral("—") : QLocale().formattedDataSize(n.size, 1, QLocale::DataSizeTraditionalFormat);
    case TypeRole: return n.isDir ? tr("Pasta") : n.isLink ? tr("Link") : typeOf(n.name).text;
    case IconRole: return n.isDir ? QString() : typeOf(n.name).icon;
    case DirRole: return n.isDir;
    }
    return {};
}

QHash<int, QByteArray> EntryModel::roleNames() const
{
    return {{NameRole, "name"}, {SizeRole, "sizeText"}, {TypeRole, "typeText"}, {IconRole, "iconName"}, {DirRole, "isDir"}};
}

QString EntryModel::nameAt(int row) const
{
    return row >= 0 && row < count() ? pzip::labelName(m_tree->nodes[size_t(m_rows[size_t(row)])].name) : QString();
}

QStringList EntryModel::pathsAt(const QVariantList &rows) const
{
    QStringList r;
    for (const QVariant &v : rows)
        if (const int row = v.toInt(); row >= 0 && row < count())
            r << m_tree->pathOf(m_rows[size_t(row)]);
    return r;
}

bool EntryModel::hasName(const QString &name) const
{
    return m_tree && std::any_of(m_rows.begin(), m_rows.end(), [&](int i) { return m_tree->nodes[size_t(i)].name == name; });
}
