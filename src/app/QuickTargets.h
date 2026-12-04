#pragma once

// Folders a selection can be sent to without opening them first: "quick move to" and "quick copy
// to". Each one carries its own chord, because the point is one keystroke instead of a walk through
// the tree. The chords live beside the paths rather than in shortcuts.json: they belong to the
// entry, and deleting the entry should take its chord with it.

#include <QByteArray>
#include <QKeyCombination>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <cstddef>
#include <filesystem>
#include <optional>
#include <vector>

class QJSEngine;
class QQmlEngine;

namespace gs::app {

struct QuickTarget {
    QString id;
    // A folder on the phone, without a trailing slash.
    QString path;
    bool move = false;
    // Portable form ("Ctrl+Alt+1"), empty while no chord is set.
    QString keys;

    friend bool operator==(const QuickTarget&, const QuickTarget&) = default;
};

inline constexpr std::size_t kMostQuickTargets = 16;

// Drops what cannot be used: no leading slash, a step that climbs out, the phone root itself.
// Empty means "not a folder the file manager can send to".
[[nodiscard]] QString cleanQuickPath(const QString& path);
// The last step, which is what a list shows; the whole path stays in the tooltip.
[[nodiscard]] QString quickTargetTitle(const QString& path);

[[nodiscard]] std::vector<QuickTarget> parseQuickTargets(const QByteArray& json, QString* problem = nullptr);
[[nodiscard]] QByteArray writeQuickTargets(const std::vector<QuickTarget>& targets);

// Adds unless the same folder is already there for the same action, the list is full, or the path
// is unusable. The answer is why it was refused; empty means it went in.
[[nodiscard]] QString addQuickTarget(std::vector<QuickTarget>& targets, const QString& path, bool move);
bool removeQuickTarget(std::vector<QuickTarget>& targets, const QString& id);

class QuickTargets final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList targets READ targets NOTIFY changed FINAL)
    Q_PROPERTY(int count READ count NOTIFY changed FINAL)

public:
    explicit QuickTargets(std::filesystem::path file, QObject* parent = nullptr);
    ~QuickTargets() override;
    QuickTargets(const QuickTargets&) = delete;
    QuickTargets& operator=(const QuickTargets&) = delete;

    static QuickTargets* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine);
    static QuickTargets* instance() noexcept { return s_instance; }

    [[nodiscard]] QVariantList targets() const;
    [[nodiscard]] int count() const { return static_cast<int>(m_targets.size()); }
    [[nodiscard]] std::optional<QuickTarget> find(const QString& id) const;

    Q_INVOKABLE QString add(const QString& path, bool move);
    Q_INVOKABLE QString remove(const QString& id);
    // An empty chord clears it. The answer is why it was refused; empty means it went in.
    Q_INVOKABLE QString setKeys(const QString& id, const QString& keys);
    // The names already using this chord here or among the file manager's own commands.
    [[nodiscard]] Q_INVOKABLE QStringList conflicts(const QString& id, const QString& keys) const;

    // Which entry answers to the chord, or nothing. Read by the dispatcher once the command table
    // has had its say, so a command's chord always wins over a quick path.
    [[nodiscard]] QString hit(QKeyCombination keys) const;

signals:
    void changed();

private:
    void load();
    void store();

    static inline QuickTargets* s_instance = nullptr;

    std::filesystem::path m_file;
    std::vector<QuickTarget> m_targets;
};

}
