#include "FileSearch.h"

#include <functional>

namespace gs::app {

namespace {

enum class TokenKind { Term, Or, Not, Left, Right };

struct Token {
    TokenKind kind = TokenKind::Term;
    QString text;
};

}

QString normalizeFileSearch(const QString& text)
{
    const QString folded = text.normalized(QString::NormalizationForm_KC);
    QString out;
    out.reserve(folded.size());
    for (const QChar c : folded) {
        switch (c.unicode()) {
        case 0x2018:
        case 0x2019:
        case 0x201A:
        case 0x201B:
            out.append(u'\'');
            break;
        case 0x201C:
        case 0x201D:
        case 0x201E:
        case 0x201F:
        case 0x300C:
        case 0x300D:
        case 0x300E:
        case 0x300F:
        case 0x301D:
        case 0x301E:
            out.append(u'"');
            break;
        case 0x3002:
            out.append(u'.');
            break;
        case 0x3001:
            out.append(u',');
            break;
        case 0x3010:
            out.append(u'[');
            break;
        case 0x3011:
            out.append(u']');
            break;
        case 0x300A:
            out.append(u'<');
            break;
        case 0x300B:
            out.append(u'>');
            break;
        case 0x3014:
            out.append(u'(');
            break;
        case 0x3015:
            out.append(u')');
            break;
        default:
            out.append(c);
            break;
        }
    }
    return out;
}

FileSearchQuery::FileSearchQuery(const QString& text)
{
    const QString normalized = normalizeFileSearch(text);
    std::vector<Token> tokens;
    const qsizetype length = normalized.size();
    qsizetype at = 0;
    while (at < length) {
        const QChar c = normalized.at(at);
        if (c.isSpace()) {
            ++at;
            continue;
        }
        if (c == u'(') {
            tokens.push_back(Token{TokenKind::Left, {}});
            ++at;
            continue;
        }
        if (c == u')') {
            tokens.push_back(Token{TokenKind::Right, {}});
            ++at;
            continue;
        }
        if (c == u'|') {
            tokens.push_back(Token{TokenKind::Or, {}});
            ++at;
            continue;
        }
        if (c == u'"') {
            ++at;
            QString phrase;
            while (at < length && normalized.at(at) != u'"') {
                phrase.append(normalized.at(at));
                ++at;
            }
            if (at < length) {
                ++at;
            }
            if (!phrase.isEmpty()) {
                tokens.push_back(Token{TokenKind::Term, phrase.toCaseFolded()});
            }
            continue;
        }
        QString word;
        while (at < length) {
            const QChar d = normalized.at(at);
            if (d.isSpace() || d == u'(' || d == u')' || d == u'|' || d == u'"') {
                break;
            }
            word.append(d);
            ++at;
        }
        if (word.isEmpty()) {
            ++at;
            continue;
        }
        const QString folded = word.toCaseFolded();
        if (folded == QStringLiteral("or")) {
            tokens.push_back(Token{TokenKind::Or, {}});
        } else if (folded == QStringLiteral("not")) {
            tokens.push_back(Token{TokenKind::Not, {}});
        } else {
            tokens.push_back(Token{TokenKind::Term, folded});
        }
    }

    auto add = [this](Node node) {
        m_nodes.push_back(std::move(node));
        return static_cast<int>(m_nodes.size()) - 1;
    };

    std::size_t pos = 0;
    std::function<int()> parseOr;
    std::function<int()> parseAnd;
    std::function<int()> parseUnary;
    parseUnary = [&]() -> int {
        if (pos >= tokens.size()) {
            return -1;
        }
        if (tokens[pos].kind == TokenKind::Not) {
            ++pos;
            const int operand = parseUnary();
            if (operand < 0) {
                return -1;
            }
            return add(Node{Node::Kind::Not, {}, operand, -1});
        }
        if (tokens[pos].kind == TokenKind::Left) {
            ++pos;
            const int inside = parseOr();
            if (pos < tokens.size() && tokens[pos].kind == TokenKind::Right) {
                ++pos;
            }
            return inside;
        }
        if (tokens[pos].kind == TokenKind::Term) {
            const QString term = tokens[pos].text;
            ++pos;
            return add(Node{Node::Kind::Term, term, -1, -1});
        }
        return -1;
    };
    parseAnd = [&]() -> int {
        int left = parseUnary();
        while (pos < tokens.size()) {
            const TokenKind kind = tokens[pos].kind;
            if (kind != TokenKind::Term && kind != TokenKind::Not && kind != TokenKind::Left) {
                break;
            }
            const int right = parseUnary();
            if (left < 0) {
                left = right;
            } else if (right >= 0) {
                left = add(Node{Node::Kind::And, {}, left, right});
            }
        }
        return left;
    };
    parseOr = [&]() -> int {
        int left = parseAnd();
        while (pos < tokens.size() && tokens[pos].kind == TokenKind::Or) {
            ++pos;
            const int right = parseAnd();
            if (left < 0) {
                left = right;
            } else if (right >= 0) {
                left = add(Node{Node::Kind::Or, {}, left, right});
            }
        }
        return left;
    };

    pos = 0;
    while (pos < tokens.size()) {
        if (tokens[pos].kind == TokenKind::Or || tokens[pos].kind == TokenKind::Right) {
            ++pos;
            continue;
        }
        const int part = parseOr();
        if (part < 0) {
            ++pos;
            continue;
        }
        if (m_root < 0) {
            m_root = part;
        } else {
            m_root = add(Node{Node::Kind::And, {}, m_root, part});
        }
    }
}

bool FileSearchQuery::evaluate(int node, const QString& foldedName) const
{
    const Node& current = m_nodes[static_cast<std::size_t>(node)];
    switch (current.kind) {
    case Node::Kind::Term:
        return foldedName.contains(current.term);
    case Node::Kind::And:
        return evaluate(current.left, foldedName) && evaluate(current.right, foldedName);
    case Node::Kind::Or:
        return evaluate(current.left, foldedName) || evaluate(current.right, foldedName);
    case Node::Kind::Not:
        return !evaluate(current.left, foldedName);
    }
    return false;
}

bool FileSearchQuery::matches(const QString& name) const
{
    if (m_root < 0) {
        return true;
    }
    return evaluate(m_root, name.toCaseFolded());
}

bool fileSearchMatches(const QString& query, const QString& name)
{
    return FileSearchQuery(query).matches(name);
}

FileSearch::FileSearch(QObject* parent) : QObject(parent) {}

bool FileSearch::matches(const QString& query, const QString& name) const
{
    return fileSearchMatches(query, name);
}

QString FileSearch::normalize(const QString& query) const
{
    return normalizeFileSearch(query);
}

QStringList FileSearch::filter(const QString& query, const QStringList& names) const
{
    const FileSearchQuery compiled(query);
    if (compiled.isEmpty()) {
        return names;
    }
    QStringList kept;
    kept.reserve(names.size());
    for (const QString& name : names) {
        if (compiled.matches(name)) {
            kept.append(name);
        }
    }
    return kept;
}

}
