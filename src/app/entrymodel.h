// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Perspicio OS
#pragma once

#include "core/types.h"

#include <QAbstractListModel>
#include <QHash>
#include <QQmlEngine>

#include <memory>

// Conteúdo do arquivo em forma de árvore (montada na thread de trabalho)
struct EntryTree {
    struct Node {
        QString name;
        int parent = -1;
        qint64 size = 0;        // pasta: soma do conteúdo; -1 = desconhecido
        bool isDir = false;
        bool isLink = false;
        std::vector<int> children;
    };
    explicit EntryTree(const pzip::Listing &l);
    int findDir(const QString &path) const { return dirs.value(path, -1); }
    QString pathOf(int node) const;

    std::vector<Node> nodes;    // 0 = raiz; o pai sempre vem antes dos filhos
    QHash<QString, int> dirs;
    int files = 0;
};

// Itens da pasta aberta dentro do arquivo
class EntryModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Criado pela Session")
    Q_PROPERTY(QString dir READ dir NOTIFY dirChanged)
    Q_PROPERTY(int count READ count NOTIFY dirChanged)

public:
    enum Role { NameRole = Qt::UserRole + 1, SizeRole, TypeRole, IconRole, DirRole };

    explicit EntryModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}
    void setTree(std::shared_ptr<EntryTree> tree, const QString &dir);

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : int(m_rows.size()); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString dir() const { return m_dir; }
    int count() const { return int(m_rows.size()); }

    Q_INVOKABLE bool enter(int row);
    Q_INVOKABLE void goTo(const QString &dir);
    Q_INVOKABLE QString nameAt(int row) const;
    QStringList pathsAt(const QVariantList &rows) const;
    bool hasName(const QString &name) const;

signals:
    void dirChanged();

private:
    struct Type { QString text, icon; };
    const Type &typeOf(const QString &name) const;

    std::shared_ptr<EntryTree> m_tree;
    QString m_dir;
    std::vector<int> m_rows;
    mutable QHash<QString, Type> m_types;
};
