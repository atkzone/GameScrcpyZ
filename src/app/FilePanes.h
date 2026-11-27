#pragma once

#include <QJsonValue>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <array>
#include <cstddef>
#include <vector>

class QJSEngine;
class QQmlEngine;

namespace gs::app {

class FileBookmarks;

// One open folder in the tab strip. The id is what QML keeps between updates, the path is what the
// list shows.
struct FileTab {
    QString id;
    QString path;

    friend bool operator==(const FileTab&, const FileTab&) = default;
};

inline constexpr std::size_t kMostTabs = 12;
inline constexpr std::size_t kPaneCount = 2;
// Neither side of a split may shrink below a quarter, so one pane cannot be dragged out of sight.
inline constexpr double kLeastSplit = 0.25;
inline constexpr double kMostSplit = 0.75;

struct FilePaneTabs {
    std::vector<FileTab> tabs;
    int active = 0;

    friend bool operator==(const FilePaneTabs&, const FilePaneTabs&) = default;
};

// What the files page was showing. Split view is kept from the start even though only one pane is
// drawn today, so that turning it on later needs no migration.
struct FilePanesState {
    std::array<FilePaneTabs, kPaneCount> panes;
    int focus = 0;
    bool split = false;
    QString orientation = QStringLiteral("vertical");
    double ratio = 0.5;

    friend bool operator==(const FilePanesState&, const FilePanesState&) = default;
};

[[nodiscard]] double clampSplitRatio(double ratio);
[[nodiscard]] QString cleanSplitOrientation(const QString& orientation);
// The last folder of a path: empty for the storage root and for anything that is not a usable path.
[[nodiscard]] QString tabTitle(const QString& path, const QString& root);

// Drops what cannot be used: paths outside the phone's storage, repeats within a pane, more than
// kMostTabs entries. A pane left without tabs gets the root, so the strip is never empty.
void cleanFilePanes(FilePanesState& state, const QString& root);

// Appends a tab and makes it active. Returns its index, or -1 when the path is unusable or the pane
// is full. With reuse an already open folder is activated instead of being opened twice, which is
// what "open in a new tab" wants; a plain new tab copies the current folder and may repeat it.
int addFileTab(FilePaneTabs& pane, const QString& path, bool reuse = false);
// Closing the last tab leaves the root behind rather than an empty strip.
bool closeFileTab(FilePaneTabs& pane, int index, const QString& root);
bool activateFileTab(FilePaneTabs& pane, int index);
// Follows the folder the list has moved to, so the tab keeps naming where it is. False when nothing
// had to change.
bool setActiveFolder(FilePaneTabs& pane, const QString& path);
[[nodiscard]] QString activeTabPath(const FilePaneTabs& pane);

[[nodiscard]] FilePanesState parseFilePanes(const QJsonValue& value, const QString& root);
[[nodiscard]] QJsonValue writeFilePanes(const FilePanesState& state, const QString& root);

// The tab strips of the files page, remembered per phone next to the favorites. Only the first pane
// is drawn today; the state of the second one is restored but kept out of sight until split view
// lands.
class FilePanes final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString serial READ serial NOTIFY changed FINAL)
    Q_PROPERTY(QVariantList tabs READ tabs NOTIFY changed FINAL)
    Q_PROPERTY(int count READ count NOTIFY changed FINAL)
    Q_PROPERTY(int activeIndex READ activeIndex NOTIFY changed FINAL)
    Q_PROPERTY(bool canAdd READ canAdd NOTIFY changed FINAL)

public:
    explicit FilePanes(FileBookmarks& memory, QObject* parent = nullptr);
    ~FilePanes() override;
    FilePanes(const FilePanes&) = delete;
    FilePanes& operator=(const FilePanes&) = delete;

    static FilePanes* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine);
    static FilePanes* instance() noexcept { return s_instance; }

    [[nodiscard]] const QString& serial() const noexcept { return m_serial; }
    [[nodiscard]] QVariantList tabs() const;
    [[nodiscard]] int count() const;
    [[nodiscard]] int activeIndex() const noexcept { return m_state.panes[0].active; }
    [[nodiscard]] bool canAdd() const { return m_state.panes[0].tabs.size() < kMostTabs; }

    // The folder the first pane is on for another phone, without touching the current one.
    [[nodiscard]] QString activePath(const QString& serial) const;
    Q_INVOKABLE QString activePath() const;
    Q_INVOKABLE QString tabPath(int index) const;

    Q_INVOKABLE void openDevice(const QString& serial);
    Q_INVOKABLE void addTab(const QString& path);
    Q_INVOKABLE void newTab();
    Q_INVOKABLE void closeTab(int index);
    Q_INVOKABLE void activate(int index);
    // Moves through the strip, wrapping at both ends: 1 is the next tab, -1 the previous one.
    Q_INVOKABLE void next(int step);
    Q_INVOKABLE void syncFolder(const QString& path);

signals:
    void changed();

private:
    void store();

    static inline FilePanes* s_instance = nullptr;

    FileBookmarks& m_memory;
    FilePanesState m_state;
    QString m_serial;
    // The folder the list is on, so a new tab can start where the user is looking.
    QString m_folder;
};

}
