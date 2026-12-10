#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace gs::app {

struct ClipboardEntry {
    std::uint32_t id = 0;
    QString text;

    friend bool operator==(const ClipboardEntry&, const ClipboardEntry&) = default;
};

inline constexpr std::uint8_t kLeastClipboardKept = 5;
inline constexpr std::uint8_t kMostClipboardKept = 50;
inline constexpr std::uint8_t kDefaultClipboardKept = 20;
// One entry as it travels to the phone: the phone's display has no use for a wall of text, and the
// message that carries the whole list has a size of its own. The computer keeps the longer text.
inline constexpr qsizetype kClipboardEntryShownBytes = 4096;

// What was copied lately, newest first, so a paste can reach back past the last thing. The computer
// keeps it because it is the only side that sees both clipboards; the phone shows what it is sent.
class ClipboardHistory : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int retention READ retention WRITE setRetention NOTIFY changed FINAL)

public:
    explicit ClipboardHistory(std::filesystem::path file, QObject* parent = nullptr);

    // Newest first, the same words are moved to the front rather than kept twice, and the list is cut
    // to `retention`. Returns whether anything changed.
    bool remember(const QString& text);

    [[nodiscard]] int retention() const noexcept { return static_cast<int>(m_retention); }
    bool setRetention(int count);

    [[nodiscard]] const std::vector<ClipboardEntry>& entries() const noexcept { return m_entries; }
    [[nodiscard]] std::optional<QString> textOf(std::uint32_t id) const;
    [[nodiscard]] std::optional<QString> newest() const;

    bool edit(std::uint32_t id, const QString& text);
    bool forget(std::uint32_t id);
    bool clear();

    // Bumped on every change, so the phone can be sent the list once per change instead of per copy.
    [[nodiscard]] std::uint32_t revision() const noexcept { return m_revision; }

    void load();
    void save() const;

signals:
    void changed();

private:
    void cut();

    const std::filesystem::path m_file;
    std::vector<ClipboardEntry> m_entries;
    std::uint8_t m_retention = kDefaultClipboardKept;
    std::uint32_t m_nextId = 1;
    std::uint32_t m_revision = 1;
    bool m_loaded = false;
};

[[nodiscard]] QByteArray writeClipboardHistory(const std::vector<ClipboardEntry>& entries, std::uint8_t retention,
                                               std::uint32_t nextId);

}
