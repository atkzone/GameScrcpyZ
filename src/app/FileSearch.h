#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <vector>

namespace gs::app {

// Turns the punctuation a Chinese keyboard produces into the marks the query syntax is written
// with: full-width letters and punctuation fold to ASCII, curly and corner quotes become `"`.
[[nodiscard]] QString normalizeFileSearch(const QString& text);

// A search written for a list of names: words separated by spaces must all appear, `|` or `or`
// joins alternatives, `not` negates what follows, and double quotes keep a phrase together.
class FileSearchQuery
{
public:
    explicit FileSearchQuery(const QString& text);

    [[nodiscard]] bool isEmpty() const noexcept { return m_root < 0; }
    [[nodiscard]] bool matches(const QString& name) const;

private:
    struct Node {
        enum class Kind { Term, And, Or, Not };
        Kind kind = Kind::Term;
        QString term;
        int left = -1;
        int right = -1;
    };

    [[nodiscard]] bool evaluate(int node, const QString& foldedName) const;

    std::vector<Node> m_nodes;
    int m_root = -1;
};

[[nodiscard]] bool fileSearchMatches(const QString& query, const QString& name);

// The same matcher for the folder pickers, which hold their rows in QML.
class FileSearch : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    explicit FileSearch(QObject* parent = nullptr);

    Q_INVOKABLE bool matches(const QString& query, const QString& name) const;
    Q_INVOKABLE QString normalize(const QString& query) const;
    Q_INVOKABLE QStringList filter(const QString& query, const QStringList& names) const;
};

}
