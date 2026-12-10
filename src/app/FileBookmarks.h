#pragma once

#include "FilePanes.h"

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QtQml/qqmlregistration.h>

#include <cstddef>
#include <filesystem>
#include <map>

class QJSEngine;
class QQmlEngine;

namespace gs::app {

// What the files page remembers about one phone. Kept apart from devices.json because it changes
// as the user browses, and rewriting the settings file on every folder would be rude.
struct FilePlace {
    QStringList favorites;
    QString lastFolder;
    bool pinned = false;
    bool rememberLast = true;
    // The open tabs, left default while the user has never opened one.
    FilePanesState panes;

    friend bool operator==(const FilePlace&, const FilePlace&) = default;
};

struct FileMemory {
    std::map<QString, FilePlace> devices;

    friend bool operator==(const FileMemory&, const FileMemory&) = default;
};

inline constexpr std::size_t kMostFavorites = 64;
inline constexpr qsizetype kMostFavoritePath = 4096;

// The folders a phone starts with: the place a drop from this computer lands, the camera album the
// phone's own gallery shows, and where WeChat keeps the files it saves. They are seeded once per
// phone -- on first use, or by the migration that brought them in -- so removing one stays removed.
[[nodiscard]] QStringList defaultFavorites();

// Reading never fails: whatever cannot be used is dropped and described in problem. `migrated` is
// set when the file came from an older version and has been given the entries it did not have.
[[nodiscard]] FileMemory parseFileMemory(const QByteArray& json, QString* problem = nullptr,
                                         bool* migrated = nullptr);
[[nodiscard]] QByteArray writeFileMemory(const FileMemory& memory);

// Adds the folder unless it is already there, the list is full, or the path is not under the phone's
// storage. Returns whether the place changed.
bool addFavorite(FilePlace& place, const QString& path);
bool removeFavorite(FilePlace& place, const QString& path);
[[nodiscard]] QString favoriteTitle(const QString& path);
// The remembered folder when it is usable, otherwise the root.
[[nodiscard]] QString rememberedFolder(const FilePlace& place, const QString& root);

class FileBookmarks final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString serial READ serial NOTIFY changed FINAL)
    Q_PROPERTY(QStringList favorites READ favorites NOTIFY changed FINAL)
    Q_PROPERTY(bool pinned READ pinned WRITE setPinned NOTIFY changed FINAL)
    Q_PROPERTY(bool rememberLast READ rememberLast WRITE setRememberLast NOTIFY changed FINAL)

public:
    explicit FileBookmarks(std::filesystem::path file, QObject* parent = nullptr);
    ~FileBookmarks() override;
    FileBookmarks(const FileBookmarks&) = delete;
    FileBookmarks& operator=(const FileBookmarks&) = delete;

    static FileBookmarks* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine);
    static FileBookmarks* instance() noexcept { return s_instance; }

    [[nodiscard]] const QString& serial() const noexcept { return m_serial; }
    Q_INVOKABLE void openDevice(const QString& serial);

    [[nodiscard]] QStringList favorites() const;
    [[nodiscard]] bool pinned() const;
    void setPinned(bool pinned);
    [[nodiscard]] bool rememberLast() const;
    void setRememberLast(bool remember);

    Q_INVOKABLE bool contains(const QString& path) const;
    Q_INVOKABLE void add(const QString& path);
    Q_INVOKABLE void remove(const QString& path);
    Q_INVOKABLE void toggle(const QString& path);
    Q_INVOKABLE QString title(const QString& path) const;

    // Used by PhoneFiles, which knows the serial without owning a current-device state.
    [[nodiscard]] QString lastFolderFor(const QString& serial) const;
    void rememberFolder(const QString& serial, const QString& folder);

    // Used by FilePanes, which owns the tab strips and their current device.
    [[nodiscard]] FilePanesState panesFor(const QString& serial) const;
    void setPanes(const QString& serial, FilePanesState panes);

signals:
    void changed();

private:
    [[nodiscard]] const FilePlace& place(const QString& serial) const;
    void change(FilePlace place);
    void load();
    void save() const;

    static inline FileBookmarks* s_instance = nullptr;

    const std::filesystem::path m_file;
    FileMemory m_memory;
    QString m_serial;
};

}
