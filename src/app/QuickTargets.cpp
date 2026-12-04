#include "QuickTargets.h"

#include "Commands.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJSEngine>
#include <QSaveFile>

#include <algorithm>
#include <utility>

namespace gs::app {

namespace {

constexpr auto kFormat = "gs-quick-targets";
constexpr int kVersion = 1;
constexpr qsizetype kMostPath = 4096;

QString withoutTrailing(QString path)
{
    while (path.endsWith(u'/')) {
        path.chop(1);
    }
    return path;
}

QString nextId(const std::vector<QuickTarget>& targets)
{
    int highest = 0;
    for (const QuickTarget& target : targets) {
        if (!target.id.startsWith(u'q')) {
            continue;
        }
        bool ok = false;
        const int number = target.id.mid(1).toInt(&ok);
        if (ok) {
            highest = std::max(highest, number);
        }
    }
    return QStringLiteral("q%1").arg(highest + 1);
}

}

QString cleanQuickPath(const QString& path)
{
    QString clean = path.trimmed();
    if (clean.isEmpty() || clean.size() > kMostPath) {
        return {};
    }
    clean.replace(u'\\', u'/');
    if (!clean.startsWith(u'/')) {
        clean.prepend(u'/');
    }
    clean = withoutTrailing(clean);
    for (const QString& step : clean.split(u'/', Qt::SkipEmptyParts)) {
        if (step == QLatin1String("..") || step == QLatin1String(".")) {
            return {};
        }
    }
    // The storage root is not a destination: everything is already in it.
    if (clean.isEmpty() || clean == QLatin1String("/")) {
        return {};
    }
    return clean;
}

QString quickTargetTitle(const QString& path)
{
    const QString clean = withoutTrailing(path);
    const qsizetype cut = clean.lastIndexOf(u'/');
    const QString last = cut < 0 ? clean : clean.mid(cut + 1);
    return last.isEmpty() ? clean : last;
}

std::vector<QuickTarget> parseQuickTargets(const QByteArray& json, QString* problem)
{
    const auto fail = [problem](const QString& why) {
        if (problem != nullptr) {
            *problem = why;
        }
        return std::vector<QuickTarget>{};
    };
    if (json.isEmpty()) {
        return {};
    }
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        return fail(QStringLiteral("not a JSON object: %1").arg(error.errorString()));
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("format")).toString() != QLatin1String(kFormat)) {
        return fail(QStringLiteral("not a quick path list"));
    }
    const int version = root.value(QStringLiteral("version")).toInt();
    if (version < 1 || version > kVersion) {
        return fail(QStringLiteral("version %1 is newer than this build").arg(version));
    }
    std::vector<QuickTarget> targets;
    const QJsonArray items = root.value(QStringLiteral("items")).toArray();
    for (const QJsonValue& value : items) {
        const QJsonObject one = value.toObject();
        QuickTarget target;
        target.id = one.value(QStringLiteral("id")).toString();
        target.path = cleanQuickPath(one.value(QStringLiteral("path")).toString());
        target.move = one.value(QStringLiteral("move")).toBool();
        target.keys = one.value(QStringLiteral("keys")).toString();
        if (target.id.isEmpty() || target.path.isEmpty() || targets.size() >= kMostQuickTargets) {
            continue;
        }
        const bool repeated = std::ranges::any_of(targets, [&target](const QuickTarget& other) {
            return other.id == target.id || (other.path == target.path && other.move == target.move);
        });
        if (!repeated) {
            targets.push_back(std::move(target));
        }
    }
    return targets;
}

QByteArray writeQuickTargets(const std::vector<QuickTarget>& targets)
{
    QJsonArray items;
    for (const QuickTarget& target : targets) {
        QJsonObject one;
        one.insert(QStringLiteral("id"), target.id);
        one.insert(QStringLiteral("path"), target.path);
        one.insert(QStringLiteral("move"), target.move);
        // Written even when empty, so that "the chord was removed" is not read back as "never set"
        // and does not pick up a default again.
        one.insert(QStringLiteral("keys"), target.keys);
        items.append(one);
    }
    QJsonObject root;
    root.insert(QStringLiteral("format"), QLatin1String(kFormat));
    root.insert(QStringLiteral("version"), kVersion);
    root.insert(QStringLiteral("items"), items);
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

QString addQuickTarget(std::vector<QuickTarget>& targets, const QString& path, bool move)
{
    const QString clean = cleanQuickPath(path);
    if (clean.isEmpty()) {
        return QCoreApplication::translate("QuickTargets", "that is not a folder on the phone");
    }
    if (targets.size() >= kMostQuickTargets) {
        return QCoreApplication::translate("QuickTargets", "the list is full");
    }
    const bool repeated = std::ranges::any_of(targets, [&clean, move](const QuickTarget& other) {
        return other.path == clean && other.move == move;
    });
    if (repeated) {
        return QCoreApplication::translate("QuickTargets", "it is already in the list");
    }
    QuickTarget target;
    target.id = nextId(targets);
    target.path = clean;
    target.move = move;
    targets.push_back(std::move(target));
    return {};
}

bool removeQuickTarget(std::vector<QuickTarget>& targets, const QString& id)
{
    const auto found = std::ranges::find_if(targets, [&id](const QuickTarget& target) { return target.id == id; });
    if (found == targets.end()) {
        return false;
    }
    targets.erase(found);
    return true;
}

QuickTargets::QuickTargets(std::filesystem::path file, QObject* parent) : QObject(parent), m_file(std::move(file))
{
    Q_ASSERT(s_instance == nullptr);
    s_instance = this;
    load();
}

QuickTargets::~QuickTargets()
{
    s_instance = nullptr;
}

QuickTargets* QuickTargets::create(QQmlEngine*, QJSEngine*)
{
    Q_ASSERT(s_instance != nullptr);
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

void QuickTargets::load()
{
    QFile file(QString::fromStdWString(m_file.wstring()));
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    m_targets = parseQuickTargets(file.readAll());
}

void QuickTargets::store()
{
    QSaveFile file(QString::fromStdWString(m_file.wstring()));
    if (!file.open(QIODevice::WriteOnly)) {
        return;
    }
    file.write(writeQuickTargets(m_targets));
    file.commit();
}

QVariantList QuickTargets::targets() const
{
    QVariantList list;
    list.reserve(static_cast<qsizetype>(m_targets.size()));
    for (const QuickTarget& target : m_targets) {
        QVariantMap one;
        one.insert(QStringLiteral("id"), target.id);
        one.insert(QStringLiteral("path"), target.path);
        one.insert(QStringLiteral("title"), quickTargetTitle(target.path));
        one.insert(QStringLiteral("move"), target.move);
        one.insert(QStringLiteral("keys"), target.keys);
        one.insert(QStringLiteral("caps"), Commands::keyCaps(Commands::parseKeys(target.keys)));
        one.insert(QStringLiteral("bound"), !target.keys.isEmpty());
        list.append(one);
    }
    return list;
}

std::optional<QuickTarget> QuickTargets::find(const QString& id) const
{
    const auto found = std::ranges::find_if(m_targets, [&id](const QuickTarget& target) { return target.id == id; });
    if (found == m_targets.end()) {
        return std::nullopt;
    }
    return *found;
}

QString QuickTargets::add(const QString& path, bool move)
{
    const QString problem = addQuickTarget(m_targets, path, move);
    if (!problem.isEmpty()) {
        return problem;
    }
    store();
    emit changed();
    return {};
}

QString QuickTargets::remove(const QString& id)
{
    if (!removeQuickTarget(m_targets, id)) {
        return QCoreApplication::translate("QuickTargets", "that quick path is not in the list");
    }
    store();
    emit changed();
    return {};
}

QString QuickTargets::setKeys(const QString& id, const QString& keys)
{
    const auto found = std::ranges::find_if(m_targets, [&id](const QuickTarget& target) { return target.id == id; });
    if (found == m_targets.end()) {
        return QCoreApplication::translate("QuickTargets", "that quick path is not in the list");
    }
    const QString text = keys.trimmed();
    if (!text.isEmpty()) {
        const Commands* commands = Commands::instance();
        if (commands != nullptr) {
            const QString problem = commands->shortcutProblem(text);
            if (!problem.isEmpty()) {
                return problem;
            }
        }
    }
    if (found->keys == text) {
        return {};
    }
    found->keys = text;
    store();
    emit changed();
    return {};
}

QStringList QuickTargets::conflicts(const QString& id, const QString& keys) const
{
    QStringList names;
    const QString text = keys.trimmed();
    if (text.isEmpty()) {
        return names;
    }
    for (const QuickTarget& target : m_targets) {
        if (target.id != id && !target.keys.isEmpty() && target.keys == text) {
            names.append(quickTargetTitle(target.path));
        }
    }
    if (const Commands* commands = Commands::instance()) {
        names.append(commands->chordOwners(text, QStringLiteral("files")));
    }
    return names;
}

QString QuickTargets::hit(QKeyCombination keys) const
{
    if (keys.key() == 0) {
        return {};
    }
    for (const QuickTarget& target : m_targets) {
        if (target.keys.isEmpty()) {
            continue;
        }
        const QKeyCombination stored = Commands::parseKeys(target.keys);
        if (stored.key() == keys.key() && stored.keyboardModifiers() == keys.keyboardModifiers()) {
            return target.id;
        }
    }
    return {};
}

}
