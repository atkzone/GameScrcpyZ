#include "ClipboardHistory.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>
#include <utility>

namespace gs::app {

namespace {

constexpr auto kFormat = "gamescrcpy.clipboard";
constexpr int kVersion = 1;
constexpr qsizetype kMostFileBytes = 256 * 1024;
constexpr qsizetype kMostEntryBytes = 262'000;

std::uint8_t clampedRetention(int count)
{
    if (count < kLeastClipboardKept) {
        return kLeastClipboardKept;
    }
    if (count > kMostClipboardKept) {
        return kMostClipboardKept;
    }
    return static_cast<std::uint8_t>(count);
}

// A copy is only useful when it has words in it, and a copy of a copy of a copy is noise.
bool worthKeeping(const QString& text)
{
    return !text.isEmpty() && text.size() <= kMostEntryBytes;
}

}

ClipboardHistory::ClipboardHistory(std::filesystem::path file, QObject* parent)
    : QObject(parent), m_file(std::move(file))
{
    load();
}

void ClipboardHistory::load()
{
    m_loaded = true;
    QFile input(QString::fromStdWString(m_file.wstring()));
    if (!input.open(QIODevice::ReadOnly)) {
        return;
    }
    const QByteArray bytes = input.read(kMostFileBytes);
    input.close();
    const QJsonDocument document = QJsonDocument::fromJson(bytes);
    if (!document.isObject()) {
        return;
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("format")).toString() != QString::fromLatin1(kFormat)) {
        return;
    }
    m_retention = clampedRetention(root.value(QStringLiteral("retention")).toInt(kDefaultClipboardKept));
    m_nextId = static_cast<std::uint32_t>(std::max<qint64>(1, root.value(QStringLiteral("nextId")).toInteger(1)));
    m_entries.clear();
    for (const QJsonValue& value : root.value(QStringLiteral("entries")).toArray()) {
        const QJsonObject entry = value.toObject();
        const std::uint32_t id = static_cast<std::uint32_t>(entry.value(QStringLiteral("id")).toInteger());
        const QString text = entry.value(QStringLiteral("text")).toString();
        if (id == 0 || !worthKeeping(text) || m_entries.size() >= kMostClipboardKept) {
            continue;
        }
        m_entries.push_back(ClipboardEntry{.id = id, .text = text});
    }
    cut();
    m_revision = 1;
}

void ClipboardHistory::save() const
{
    if (!m_loaded) {
        return;
    }
    QSaveFile output(QString::fromStdWString(m_file.wstring()));
    if (!output.open(QIODevice::WriteOnly)) {
        return;
    }
    output.write(writeClipboardHistory(m_entries, m_retention, m_nextId));
    output.commit();
}

QByteArray writeClipboardHistory(const std::vector<ClipboardEntry>& entries, std::uint8_t retention,
                                 std::uint32_t nextId)
{
    QJsonArray list;
    for (const ClipboardEntry& entry : entries) {
        QJsonObject object;
        object.insert(QStringLiteral("id"), static_cast<qint64>(entry.id));
        object.insert(QStringLiteral("text"), entry.text);
        list.append(object);
    }
    QJsonObject root;
    root.insert(QStringLiteral("format"), QString::fromLatin1(kFormat));
    root.insert(QStringLiteral("version"), kVersion);
    root.insert(QStringLiteral("retention"), static_cast<int>(retention));
    root.insert(QStringLiteral("nextId"), static_cast<qint64>(nextId));
    root.insert(QStringLiteral("entries"), list);
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

void ClipboardHistory::cut()
{
    if (m_entries.size() > m_retention) {
        m_entries.resize(m_retention);
    }
}

bool ClipboardHistory::remember(const QString& text)
{
    if (!worthKeeping(text)) {
        return false;
    }
    const auto same = std::ranges::find_if(m_entries, [&text](const ClipboardEntry& entry) { return entry.text == text; });
    // The newest copy stays where it is: keeping it again would only make the list churn.
    if (same != m_entries.end() && same == m_entries.begin()) {
        return false;
    }
    if (same != m_entries.end()) {
        m_entries.erase(same);
    }
    m_entries.insert(m_entries.begin(), ClipboardEntry{.id = m_nextId++, .text = text});
    cut();
    ++m_revision;
    save();
    emit changed();
    return true;
}

bool ClipboardHistory::setRetention(int count)
{
    const std::uint8_t wanted = clampedRetention(count);
    if (wanted == m_retention) {
        return false;
    }
    m_retention = wanted;
    cut();
    ++m_revision;
    save();
    emit changed();
    return true;
}

std::optional<QString> ClipboardHistory::textOf(std::uint32_t id) const
{
    for (const ClipboardEntry& entry : m_entries) {
        if (entry.id == id) {
            return entry.text;
        }
    }
    return std::nullopt;
}

std::optional<QString> ClipboardHistory::newest() const
{
    return m_entries.empty() ? std::nullopt : std::optional<QString>(m_entries.front().text);
}

bool ClipboardHistory::edit(std::uint32_t id, const QString& text)
{
    if (!worthKeeping(text)) {
        return false;
    }
    const auto found = std::ranges::find_if(m_entries, [id](const ClipboardEntry& entry) { return entry.id == id; });
    if (found == m_entries.end() || found->text == text) {
        return false;
    }
    found->text = text;
    ++m_revision;
    save();
    emit changed();
    return true;
}

bool ClipboardHistory::forget(std::uint32_t id)
{
    const auto found = std::ranges::find_if(m_entries, [id](const ClipboardEntry& entry) { return entry.id == id; });
    if (found == m_entries.end()) {
        return false;
    }
    m_entries.erase(found);
    ++m_revision;
    save();
    emit changed();
    return true;
}

bool ClipboardHistory::clear()
{
    if (m_entries.empty()) {
        return false;
    }
    m_entries.clear();
    ++m_revision;
    save();
    emit changed();
    return true;
}

}
