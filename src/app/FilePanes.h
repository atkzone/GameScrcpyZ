#pragma once

// The pane properties hand out PhoneFiles pointers, and moc gives every property type a metatype:
// a pointer to a class that is only declared forward makes the metaobject fail to build with
// "Pointer Meta Types must either point to fully-defined types". The include is the price of the
// typed property; QML needs the real type here anyway to reach the pane's own properties.
#include "PhoneFiles.h"

#include <QJsonValue>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <array>
#include <cstddef>
#include <functional>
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
    // The phone this tab browses; empty means the phone the workspace belongs to. Tabs from
    // different phones sit in one strip, so a pane can hold several phones at once.
    QString serial;

    friend bool operator==(const FileTab&, const FileTab&) = default;
};

// One item held in the staging area: a path and the phone it lives on, so items collected from
// different folders and even different phones can be moved or copied together later.
struct StagedFile {
    QString serial;
    QString path;
    QString name;

    friend bool operator==(const StagedFile&, const StagedFile&) = default;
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
    // One order for both panes and remembered per phone: it is a reading habit, not a property of
    // the folder, so a second pane opened later should read the same way.
    FileSort sort;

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
int addFileTab(FilePaneTabs& pane, const QString& path, bool reuse = false, const QString& serial = {});
// Closing the last tab leaves the root behind rather than an empty strip.
bool closeFileTab(FilePaneTabs& pane, int index, const QString& root);
bool activateFileTab(FilePaneTabs& pane, int index);
// Follows the folder the list has moved to, so the tab keeps naming where it is. False when nothing
// had to change.
bool setActiveFolder(FilePaneTabs& pane, const QString& path);
[[nodiscard]] QString activeTabPath(const FilePaneTabs& pane);

[[nodiscard]] FilePanesState parseFilePanes(const QJsonValue& value, const QString& root);
[[nodiscard]] QJsonValue writeFilePanes(const FilePanesState& state, const QString& root);

// The tab strips of the files page, remembered per phone next to the favorites. Both panes are
// kept in the file; the second one is only drawn when split view is on, so turning it off and on
// again comes back to the same folders.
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
    Q_PROPERTY(QVariantList tabsSecond READ tabsSecond NOTIFY changed FINAL)
    Q_PROPERTY(int countSecond READ countSecond NOTIFY changed FINAL)
    Q_PROPERTY(int activeIndexSecond READ activeIndexSecond NOTIFY changed FINAL)
    Q_PROPERTY(bool canAddSecond READ canAddSecond NOTIFY changed FINAL)
    Q_PROPERTY(bool split READ split NOTIFY changed FINAL)
    // Which pane owns the keyboard: the page dims the other one's keys off while a split is open.
    Q_PROPERTY(int focus READ focus NOTIFY changed FINAL)
    Q_PROPERTY(QString orientation READ orientation NOTIFY changed FINAL)
    Q_PROPERTY(double ratio READ ratio NOTIFY changed FINAL)
    // The order the list reads in, as the column number the page hands back: 0 name, 1 modified,
    // 2 size. Both panes follow it, and it is remembered with the tabs.
    Q_PROPERTY(int sortKey READ sortKey NOTIFY changed FINAL)
    Q_PROPERTY(bool sortDescending READ sortDescending NOTIFY changed FINAL)
    // The two adb back ends, one per pane. Handed over by the device manager after it makes them.
    Q_PROPERTY(gs::app::PhoneFiles* firstPane READ firstPane NOTIFY changed FINAL)
    Q_PROPERTY(gs::app::PhoneFiles* secondPane READ secondPane NOTIFY changed FINAL)
    // The pane a drag started on, or -1. The list asks this so a folder row can be a drop target
    // only while something is actually being carried.
    Q_PROPERTY(int dragPane READ dragPane NOTIFY dragPaneChanged FINAL)
    // The modifier keys held when the drag was picked up. A drop event carries none of them, so the
    // press that started it records them here: one place for both panes, because the pane a drag
    // lands on is not always the pane it started from.
    Q_PROPERTY(int dragModifiers READ dragModifiers NOTIFY dragModifiersChanged FINAL)
    // What the staging area holds, in the order it was collected: items from any folder or phone.
    Q_PROPERTY(QVariantList staging READ staging NOTIFY stagingChanged FINAL)
    Q_PROPERTY(int stagingCount READ stagingCount NOTIFY stagingChanged FINAL)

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
    [[nodiscard]] QVariantList tabsSecond() const;
    [[nodiscard]] int countSecond() const;
    [[nodiscard]] int activeIndexSecond() const noexcept { return m_state.panes[1].active; }
    [[nodiscard]] bool canAddSecond() const { return m_state.panes[1].tabs.size() < kMostTabs; }
    [[nodiscard]] bool split() const noexcept { return m_state.split; }
    [[nodiscard]] QString orientation() const { return m_state.orientation; }
    [[nodiscard]] double ratio() const noexcept { return m_state.ratio; }
    [[nodiscard]] int sortKey() const noexcept { return static_cast<int>(m_state.sort.key); }
    [[nodiscard]] bool sortDescending() const noexcept { return m_state.sort.descending; }
    [[nodiscard]] int focus() const noexcept { return m_state.focus; }
    [[nodiscard]] int dragPane() const noexcept { return m_dragPane; }
    [[nodiscard]] int dragModifiers() const noexcept { return m_dragModifiers; }
    [[nodiscard]] QVariantList staging() const;
    [[nodiscard]] int stagingCount() const noexcept { return static_cast<int>(m_staging.size()); }
    [[nodiscard]] PhoneFiles* firstPane() const noexcept { return m_first; }
    [[nodiscard]] PhoneFiles* secondPane() const noexcept { return m_second; }
    void setPanes(PhoneFiles* first, PhoneFiles* second);

    // The folder the first pane is on for another phone, without touching the current one.
    [[nodiscard]] QString activePath(const QString& serial) const;
    [[nodiscard]] QString activePath(const QString& serial, int pane) const;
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

    // The same six for the pane the caller names, so the page can serve either side.
    Q_INVOKABLE void addTabIn(int pane, const QString& path);
    Q_INVOKABLE void newTabIn(int pane);
    Q_INVOKABLE void closeTabIn(int pane, int index);
    Q_INVOKABLE void activateIn(int pane, int index);
    Q_INVOKABLE void nextIn(int pane, int step);
    Q_INVOKABLE void syncFolderIn(int pane, const QString& path);
    Q_INVOKABLE QString activePathIn(int pane) const;
    Q_INVOKABLE QString tabPathIn(int pane, int index) const;
    // The phone a tab belongs to, empty when the tab is the workspace's own phone, and the phone a
    // pane's active tab browses.
    Q_INVOKABLE QString tabSerialIn(int pane, int index) const;
    Q_INVOKABLE QString activeDeviceIn(int pane) const;
    // Adds a tab for `serial` to `pane` unless the pane already has one, and returns its index.
    // The folder comes from what that phone was last showing; the tab only becomes active when the
    // page opens it.
    Q_INVOKABLE int openDeviceTab(int pane, const QString& serial);
    // Tells FilePanes which phone `pane` is about to show, makes its tab active (opening one at the
    // phone's last folder when there is none) and returns the folder the page should open.
    Q_INVOKABLE QString activatePaneDevice(int pane, const QString& serial);
    // The folder a phone was last showing, for descriptions and for opening another device's tab.
    Q_INVOKABLE QString rememberedFolderFor(const QString& serial) const;
    // Moves or copies this pane's selection to `targetSerial`, into the folder that phone was last
    // showing, through whatever backend the device manager installed.
    Q_INVOKABLE bool transferSelectionToDevice(int pane, const QString& targetSerial, bool cut);
    using DeviceImporter = std::function<bool(const QString& targetSerial, const QString& folder,
                                              const std::vector<PhoneImportItem>& items, bool cut,
                                              std::function<void(const QStringList&)> done)>;
    void setDeviceImporter(DeviceImporter importer);
    void setDeviceName(std::function<QString(const QString&)> lookup);

    Q_INVOKABLE void setSplit(bool on);
    // Carries what one pane has selected into the folder the other pane shows. False exactly when
    // carryProblem says why not; both panes being on the same phone is what keeps the files from
    // going down to this computer and back up.
    Q_INVOKABLE bool carryBetween(int fromPane, bool cut);
    // A drag is in flight from `pane`, and it may be dropped on `pane2`. Both panes read the same
    // phone, so a drop that stays in this window is copied by the phone instead of the copies made
    // for dragging out being uploaded again -- which, dropped back where the files came from, used
    // to rewrite them and move their timestamps.
    Q_INVOKABLE void beginCarry(int pane);
    // Records the modifier keys under which the drag was picked up. Called by the pane the drag
    // starts from, read by the pane it lands on.
    Q_INVOKABLE void setDragModifiers(int bits);
    // Whether a drag that lands on `targetPane` copies rather than moves. Ctrl asks for a copy and
    // Shift for a move, and the keys are read off the keyboard while the drop is being decided --
    // pressing one halfway through a drag has to count, and the press that started it may be long
    // past. Without either key, a drop in the pane it started from tidies up (a move) and a drop in
    // the other pane carries a second copy there.
    [[nodiscard]] Q_INVOKABLE bool dragCopies(int targetPane) const;
    // The clipboard lives in one pane's back end, but copying in one pane and pasting in the other
    // is what two panes are for. These read whichever pane holds something, so the menu in the
    // other pane is not greyed out; `pasteIn` then pastes from there into the folder it names.
    [[nodiscard]] Q_INVOKABLE int pasteCount(int pane) const;
    [[nodiscard]] Q_INVOKABLE QString pasteText(int pane) const;
    [[nodiscard]] Q_INVOKABLE bool canPaste(int pane) const;
    Q_INVOKABLE bool pasteIn(int pane, const QString& folder);
    // A drag of rows, which never goes near this computer: the paths travel with it, so a drop on a
    // folder row or on the other pane can act at once instead of waiting for copies to be made for
    // dragging out. beginCarry() above is the same drag once those copies exist.
    Q_INVOKABLE void beginCarryPaths(int pane, const QStringList& paths);
    Q_INVOKABLE void endCarry();
    [[nodiscard]] Q_INVOKABLE bool canDropCarry(int pane) const;
    Q_INVOKABLE bool dropCarry(int pane);
    // The same drop, with the destination named: an empty folder means "the folder `pane` is
    // showing", and a path is the folder row the drop landed on. A row can be inside the pane the
    // drag started from, which is how a file is moved into a subfolder by dragging it there. With
    // `copy` set, dropping a row back into its own folder is allowed and lands as a renamed copy.
    [[nodiscard]] Q_INVOKABLE bool canDropCarryIn(int pane, const QString& folder, bool copy = false) const;
    Q_INVOKABLE bool dropCarryIn(int pane, bool cut, const QString& folder);
    // Why what this pane has selected cannot go to the other pane; empty when it can. The file menu
    // asks this before it offers the two entries and prints the answer as the reason, and
    // carryBetween asks the same thing, so an entry that is offered and the action behind it cannot
    // disagree about whether the move is possible.
    [[nodiscard]] Q_INVOKABLE QString carryProblem(int fromPane) const;
    [[nodiscard]] Q_INVOKABLE bool canCarry(int fromPane) const;
    // Sends what the pane under the keyboard has selected to a quick path, without moving the list
    // there. The target knows whether it is a copy or a move, so one entry serves both.
    Q_INVOKABLE bool quickSend(const QString& targetId);
    Q_INVOKABLE void setOrientation(const QString& orientation);
    Q_INVOKABLE void setRatio(double ratio);
    // What a click on a column header does: the same column again turns the order around, another
    // column starts in the direction people read it in (names A to Z, dates and sizes largest
    // first). Both panes are told, and the choice is written with the tabs.
    Q_INVOKABLE void sortBy(int key);
    // Follows the splitter while it is being dragged. The file is written when the drag ends, so
    // dragging across the window is not a hundred small saves.
    Q_INVOKABLE void previewRatio(double ratio);
    // Which pane owns the keyboard. Remembered in memory only: it follows the last click, and a
    // click should not rewrite the file.
    Q_INVOKABLE void setFocus(int pane);

    // The staging area: a place to collect items from any folder (or phone) and then move or copy
    // them into one pane in a single action. add returns how many were new.
    Q_INVOKABLE int stageSelected(int pane);
    Q_INVOKABLE bool stageCarry();
    Q_INVOKABLE void unstage(int index);
    Q_INVOKABLE void clearStaging();
    Q_INVOKABLE bool stagingToPane(int pane, bool cut);

signals:
    void changed();
    void dragPaneChanged();
    void dragModifiersChanged();
    void stagingChanged();
    void notice(const QString& text, const QString& tone);

private:
    [[nodiscard]] bool usablePane(int pane) const;
    // The pane whose clipboard has something to paste, preferring the one asked about; nullptr when
    // neither does.
    [[nodiscard]] PhoneFiles* pasteSource(int pane) const;
    // The modifiers held right now, or the ones the press recorded when there is no GUI to ask.
    [[nodiscard]] int modifiersNow() const;
    // What is being carried: the paths the drag started from when the page said so, otherwise the
    // ones the prepared copies stand for.
    [[nodiscard]] QStringList carryPaths(const PhoneFiles* source) const;
    [[nodiscard]] static QString stagedKey(const StagedFile& item);
    [[nodiscard]] QString effectiveSerial(const FileTab& tab) const;
    [[nodiscard]] QVariantList tabsOf(const FilePaneTabs& pane) const;
    int addStaged(const QString& serial, const QStringList& paths);
    void removeStagedKeys(const QStringList& keys);
    // The pane's own list, or nothing when that pane is not on screen.
    [[nodiscard]] PhoneFiles* paneFiles(int pane) const;
    // Hands the remembered order to both lists. Called when the panes are attached, when another
    // phone is opened, and when the order changes -- the model keeps it from then on.
    void applySort();
    void store();
    FilePaneTabs& paneAt(int pane);

    static inline FilePanes* s_instance = nullptr;

    FileBookmarks& m_memory;
    FilePanesState m_state;
    QString m_serial;
    // The folder the list is on, so a new tab can start where the user is looking.
    QString m_folder;
    PhoneFiles* m_first = nullptr;
    PhoneFiles* m_second = nullptr;
    // The phone each pane is showing. Tabs carry their own phone; this is the one the pane's list
    // was opened for, so a folder change only rewrites the tab that belongs to it.
    std::array<QString, kPaneCount> m_paneSerial;
    DeviceImporter m_importer;
    std::function<QString(const QString&)> m_deviceName;
    // The pane a drag started on, or -1 when nothing is being dragged.
    int m_dragPane = -1;
    int m_dragModifiers = 0;
    // The phone paths a row drag carries, empty when the drag went through the copies instead.
    QStringList m_dragPaths;
    std::vector<StagedFile> m_staging;
};

}
