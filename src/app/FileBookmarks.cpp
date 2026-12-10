#include "FileBookmarks.h"

#include "PhoneFiles.h"

#include <QCoreApplication>
#include <QFile>
#include <QJSEngine>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>

#include <algorithm>
#include <optional>
#include <utility>

namespace gs::app {

namespace {

constexpr auto kFormat = "gamescrcpy.files";
// 2 gives every phone the three starting favorites; the bump is what makes that happen once rather
// than on every start, so a folder the user removed does not come back.
constexpr int kVersion = 2;
constexpr qsizetype kMostFilesBytes = 1024 * 1024;
constexpr qsizetype kMostDeviceId = 256;

const FilePlace kNoPlace{};

QString cleanPath(const QString& path)
{
    const std::optional<QString> folder = phoneFolder(path);
    return folder.value_or(QString());
}

void giveDefaults(FilePlace& place)
{
    // Pinned as well: the starting folders are only worth having if the strip that shows them is
    // up, which is what "Show favorites at the top" turns on.
    place.pinned = true;
    for (const QString& path : defaultFavorites()) {
        addFavorite(place, path);
    }
}

}

QStringList defaultFavorites()
{
    return {QStringLiteral("/sdcard/Download/gamescrcpy"), QStringLiteral("/sdcard/DCIM/Camera"),
            QStringLiteral("/sdcard/Download/WeiXin")};
}

FileMemory parseFileMemory(const QByteArray& json, QString* problem, bool* migrated)
{
    if (migrated != nullptr) {
        *migrated = false;
    }
    const auto fail = [problem](const QString& why) {
        if (problem != nullptr) {
            *problem = why;
        }
        return FileMemory{};
    };
    if (json.isEmpty()) {
        return FileMemory{};
    }
    if (json.size() > kMostFilesBytes) {
        return fail(QStringLiteral("file too large"));
    }
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        return fail(QStringLiteral("not a JSON object: %1").arg(error.errorString()));
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("format")).toString() != QLatin1String(kFormat)) {
        return fail(QStringLiteral("not a files file"));
    }
    if (root.value(QStringLiteral("version")).toInt() > kVersion) {
        return fail(QStringLiteral("written by a newer GameScrcpy"));
    }
    const bool seeding = root.value(QStringLiteral("version")).toInt() < kVersion;
    if (seeding && migrated != nullptr) {
        *migrated = true;
    }
    FileMemory memory;
    const QJsonObject devices = root.value(QStringLiteral("devices")).toObject();
    for (auto it = devices.begin(); it != devices.end(); ++it) {
        if (it.key().isEmpty() || it.key().size() > kMostDeviceId || !it.value().isObject()) {
            continue;
        }
        const QJsonObject stored = it.value().toObject();
        FilePlace place;
        place.pinned = stored.value(QStringLiteral("pinned")).toBool(false);
        place.rememberLast = stored.value(QStringLiteral("rememberLast")).toBool(true);
        const QString last = cleanPath(stored.value(QStringLiteral("lastFolder")).toString());
        place.lastFolder = last;
        place.panes = parseFilePanes(stored.value(QStringLiteral("panes")), filesRoot());
        for (const QJsonValue& value : stored.value(QStringLiteral("favorites")).toArray()) {
            const QString path = cleanPath(value.toString());
            if (!path.isEmpty()) {
                addFavorite(place, path);
            }
        }
        if (seeding) {
            giveDefaults(place);
        }
        if (!(place == kNoPlace)) {
            memory.devices.emplace(it.key(), std::move(place));
        }
    }
    return memory;
}

QByteArray writeFileMemory(const FileMemory& memory)
{
    QJsonObject devices;
    for (const auto& [id, place] : memory.devices) {
        QJsonArray favorites;
        for (const QString& path : place.favorites) {
            favorites.append(path);
        }
        QJsonObject stored{{QStringLiteral("favorites"), favorites}};
        if (!place.lastFolder.isEmpty()) {
            stored.insert(QStringLiteral("lastFolder"), place.lastFolder);
        }
        if (place.pinned) {
            stored.insert(QStringLiteral("pinned"), true);
        }
        if (!place.rememberLast) {
            stored.insert(QStringLiteral("rememberLast"), false);
        }
        if (!(place.panes == FilePanesState{})) {
            stored.insert(QStringLiteral("panes"), writeFilePanes(place.panes, filesRoot()));
        }
        devices.insert(id, stored);
    }
    const QJsonObject root{{QStringLiteral("format"), QLatin1String(kFormat)},
                           {QStringLiteral("version"), kVersion},
                           {QStringLiteral("devices"), devices}};
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

bool addFavorite(FilePlace& place, const QString& path)
{
    const QString clean = cleanPath(path);
    if (clean.isEmpty() || clean.size() > kMostFavoritePath || place.favorites.size() >= kMostFavorites ||
        place.favorites.contains(clean)) {
        return false;
    }
    place.favorites.append(clean);
    return true;
}

bool removeFavorite(FilePlace& place, const QString& path)
{
    const QString clean = cleanPath(path);
    return !clean.isEmpty() && place.favorites.removeOne(clean);
}

QString favoriteTitle(const QString& path)
{
    // The two starting folders whose own names say nothing to most people: the camera album the
    // phone's gallery shows, and where WeChat puts what it saves.
    if (path == QStringLiteral("/sdcard/DCIM/Camera")) {
        return QCoreApplication::translate("FileBookmarks", "Album");
    }
    if (path == QStringLiteral("/sdcard/Download/WeiXin")) {
        return QCoreApplication::translate("FileBookmarks", "WeChat files");
    }
    return tabTitle(path, filesRoot());
}

QString rememberedFolder(const FilePlace& place, const QString& root)
{
    if (!place.rememberLast) {
        return root;
    }
    const std::optional<QString> folder = phoneFolder(place.lastFolder);
    return folder.value_or(root);
}

FileBookmarks::FileBookmarks(std::filesystem::path file, QObject* parent)
    : QObject(parent), m_file(std::move(file))
{
    Q_ASSERT(s_instance == nullptr);
    s_instance = this;
    load();
}

FileBookmarks::~FileBookmarks()
{
    if (s_instance == this) {
        s_instance = nullptr;
    }
}

FileBookmarks* FileBookmarks::create(QQmlEngine*, QJSEngine*)
{
    Q_ASSERT(s_instance != nullptr);
    QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

void FileBookmarks::load()
{
    QFile file(QString::fromStdWString(m_file.wstring()));
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }
    QString problem;
    bool migrated = false;
    m_memory = parseFileMemory(file.readAll(), &problem, &migrated);
    if (!problem.isEmpty()) {
        qWarning("files %s: %s; starting with no favorites", qUtf8Printable(QString::fromStdWString(
                                                                   m_file.wstring())),
                 qUtf8Printable(problem));
    }
    if (migrated) {
        // The entries the older file did not have are now in memory; writing once keeps the version
        // number from going backwards on the next start and seeding them again.
        save();
    }
}

void FileBookmarks::save() const
{
    QSaveFile file(QString::fromStdWString(m_file.wstring()));
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning("files %s: cannot be written", qUtf8Printable(QString::fromStdWString(m_file.wstring())));
        return;
    }
    file.write(writeFileMemory(m_memory));
    if (!file.commit()) {
        qWarning("files %s: cannot be replaced", qUtf8Printable(QString::fromStdWString(m_file.wstring())));
    }
}

const FilePlace& FileBookmarks::place(const QString& serial) const
{
    const auto found = m_memory.devices.find(serial);
    return found == m_memory.devices.end() ? kNoPlace : found->second;
}

void FileBookmarks::openDevice(const QString& serial)
{
    if (serial == m_serial) {
        return;
    }
    m_serial = serial;
    if (!serial.isEmpty() && !m_memory.devices.contains(serial)) {
        // A phone seen for the first time opens the file page with its three usual folders already
        // there, rather than an empty strip the user has to fill in by hand.
        FilePlace place;
        giveDefaults(place);
        m_memory.devices.emplace(serial, std::move(place));
        save();
    }
    emit changed();
}

QStringList FileBookmarks::favorites() const
{
    return place(m_serial).favorites;
}

bool FileBookmarks::pinned() const
{
    return place(m_serial).pinned;
}

bool FileBookmarks::rememberLast() const
{
    return place(m_serial).rememberLast;
}

void FileBookmarks::change(FilePlace place)
{
    if (m_serial.isEmpty()) {
        return;
    }
    m_memory.devices.insert_or_assign(m_serial, std::move(place));
    save();
    emit changed();
}

void FileBookmarks::setPinned(bool pinned)
{
    FilePlace next = place(m_serial);
    if (next.pinned == pinned) {
        return;
    }
    next.pinned = pinned;
    change(std::move(next));
}

void FileBookmarks::setRememberLast(bool remember)
{
    FilePlace next = place(m_serial);
    if (next.rememberLast == remember) {
        return;
    }
    next.rememberLast = remember;
    if (!remember) {
        next.lastFolder.clear();
    }
    change(std::move(next));
}

bool FileBookmarks::contains(const QString& path) const
{
    const QString clean = cleanPath(path);
    return !clean.isEmpty() && place(m_serial).favorites.contains(clean);
}

void FileBookmarks::add(const QString& path)
{
    FilePlace next = place(m_serial);
    if (addFavorite(next, path)) {
        change(std::move(next));
    }
}

void FileBookmarks::remove(const QString& path)
{
    FilePlace next = place(m_serial);
    if (removeFavorite(next, path)) {
        change(std::move(next));
    }
}

void FileBookmarks::toggle(const QString& path)
{
    if (contains(path)) {
        remove(path);
    } else {
        add(path);
    }
}

QString FileBookmarks::title(const QString& path) const
{
    return favoriteTitle(path);
}

QString FileBookmarks::lastFolderFor(const QString& serial) const
{
    const FilePlace& stored = place(serial);
    if (!stored.rememberLast) {
        return {};
    }
    return cleanPath(stored.lastFolder);
}

void FileBookmarks::rememberFolder(const QString& serial, const QString& folder)
{
    const QString clean = cleanPath(folder);
    FilePlace next = place(serial);
    if (clean.isEmpty() || !next.rememberLast || next.lastFolder == clean) {
        return;
    }
    next.lastFolder = clean;
    m_memory.devices.insert_or_assign(serial, std::move(next));
    save();
    if (serial == m_serial) {
        emit changed();
    }
}

FilePanesState FileBookmarks::panesFor(const QString& serial) const
{
    return place(serial).panes;
}

void FileBookmarks::setPanes(const QString& serial, FilePanesState panes)
{
    if (serial.isEmpty()) {
        return;
    }
    FilePlace next = place(serial);
    if (next.panes == panes) {
        return;
    }
    next.panes = std::move(panes);
    if (next == FilePlace{}) {
        // Writing an empty entry back would only add a "{}" per phone that closed all its tabs.
        if (m_memory.devices.erase(serial) > 0) {
            save();
            if (serial == m_serial) {
                emit changed();
            }
        }
        return;
    }
    m_memory.devices.insert_or_assign(serial, std::move(next));
    save();
    if (serial == m_serial) {
        emit changed();
    }
}

}
