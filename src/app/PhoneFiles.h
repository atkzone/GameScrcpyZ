#pragma once

#include "FileTransfers.h"
#include "PhoneFileBackend.h"

#include <gs/adb/AdbClient.h>

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>
#include <vector>

namespace gs::app {

struct PhoneEntry {
    QString name;
    bool directory = false;
    quint64 size = 0;
    qint64 modified = 0;
};

struct FilesAvailability {
    QString name;
    bool online = false;
};

enum class NameProblem : std::uint8_t { None, Empty, Slash, Dots, TooLong, Taken };

// How a folder is ordered. Folders come first whatever this says: their size is not a size, and
// their date is the date of the last thing put inside them, so they would sort into places nobody
// is looking for.
enum class FileSortKey : std::uint8_t { Name, Modified, Size };
inline constexpr int kFileSortKeys = 3;

// A column number from QML, or 0 for anything that is not one of the three.
[[nodiscard]] FileSortKey fileSortKey(int key);
[[nodiscard]] QString fileSortKeyName(FileSortKey key);
[[nodiscard]] FileSortKey parseFileSortKey(const QString& name);
// The direction a column is first clicked into: names read A to Z, and the other two are only ever
// asked for in the order people want them in -- newest first, largest first.
[[nodiscard]] bool fileSortStartsDescending(FileSortKey key);

struct FileSort {
    FileSortKey key = FileSortKey::Name;
    bool descending = false;

    friend bool operator==(const FileSort&, const FileSort&) = default;
};

[[nodiscard]] QString filesRoot();
[[nodiscard]] std::optional<QString> phoneFolder(const QString& path);
// One step up from a folder that turned out not to exist, stopping at the root.
[[nodiscard]] QString restoreFallback(const QString& folder, const QString& root);
[[nodiscard]] QVariantList folderCrumbs(const QString& folder);
[[nodiscard]] QString fileSizeText(quint64 bytes);
[[nodiscard]] NameProblem checkName(const QString& name, const QStringList& taken, const QString& current = {});

// What the address field is asking for: the folder part already typed and the name still being
// typed. Without a slash the folder is empty and the prefix searches every known folder by name.
struct PathSuggestionQuery {
    QString parent;
    QString prefix;

    friend bool operator==(const PathSuggestionQuery&, const PathSuggestionQuery&) = default;
};

[[nodiscard]] PathSuggestionQuery pathSuggestionQuery(const QString& text);
// Ranks the known folders that could complete `text`: folders directly inside the typed folder
// whose name matches the typed prefix (exact, then prefix, then substring, then a subsequence), and
// when no folder was typed, any known folder whose own name matches. Folders never leave the phone
// storage, so a completion cannot point outside it.
[[nodiscard]] QStringList suggestPhoneFolders(const QString& text, const QStringList& known, int limit = 8);

// One item of a cross-device copy or move: a path on another phone and the phone it sits on.
struct PhoneImportItem {
    QString serial;
    QString path;
};

class PhoneFileModel final : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Role {
        NameRole = Qt::UserRole + 1,
        DirectoryRole,
        SizeRole,
        SizeTextRole,
        ModifiedRole,
        PathRole,
        SelectedRole,
    };
    Q_ENUM(Role)

    explicit PhoneFileModel(QObject* parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    // A listing of the same folder keeps whatever filter is on -- refreshing should not quietly widen
    // what is on screen -- while another folder starts unfiltered, since that is a new question.
    void reset(const QString& folder, std::vector<PhoneEntry> entries);
    // Narrows the list to the names that contain `text`, ignoring case; empty shows the folder again.
    void setFilter(const QString& text);
    [[nodiscard]] const QString& filter() const noexcept { return m_filter; }
    // Orders what the filter leaves. What is selected stays selected -- that is stored per entry --
    // but the range anchor is dropped: the row it pointed at now names another file, and a shift
    // click would select a run nobody asked for.
    void setSort(FileSortKey key, bool descending);
    [[nodiscard]] const FileSort& sort() const noexcept { return m_sort; }
    void select(int row, Qt::KeyboardModifiers modifiers);
    void selectAll();
    void clearSelection();
    void selectNames(const QStringList& names);
    [[nodiscard]] const QString& folder() const noexcept { return m_folder; }
    [[nodiscard]] const std::vector<PhoneEntry>& entries() const noexcept { return m_entries; }
    [[nodiscard]] const PhoneEntry* entry(int row) const;
    // Every entry in the folder, whatever the filter hides; the page counts the difference.
    [[nodiscard]] int totalCount() const noexcept { return static_cast<int>(m_entries.size()); }
    [[nodiscard]] QStringList names() const;
    [[nodiscard]] QStringList selectedNames() const;
    [[nodiscard]] std::vector<PhoneEntry> selected() const;
    [[nodiscard]] quint64 selectedBytes() const;
    [[nodiscard]] bool selectionHasFolders() const;

signals:
    void selectionChanged();
    void filterChanged();

private:
    // Fills m_shown and m_rowOf from m_entries, m_filter and m_sort. The caller owns the model reset.
    void rebuildRows();
    [[nodiscard]] std::optional<std::size_t> positionOf(int row) const;
    void changeSelection(std::vector<char> next);

    QString m_folder;
    // The folder in name order, folders first: the order rows fall back to when another key ties.
    // Sorting reorders m_shown and leaves this alone, so two equally sized files keep the order the
    // names give them and a column switches back without a second listing.
    std::vector<PhoneEntry> m_entries;
    std::vector<char> m_selected;
    // The rows the view shows, as positions in m_entries, and the way back for a dataChanged.
    std::vector<std::size_t> m_shown;
    std::vector<int> m_rowOf;
    QString m_filter;
    FileSort m_sort;
    // A row of the view, not of m_entries: selecting by range walks what is on screen.
    int m_anchor = -1;
};

class TransferListModel final : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Role {
        JobIdRole = Qt::UserRole + 1,
        DirectionRole,
        NameRole,
        DoneRole,
        TotalRole,
        StateRole,
        MessageRole,
        ProgressRole,
        ActiveRole,
    };
    Q_ENUM(Role)

    explicit TransferListModel(QObject* parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    void reset(std::vector<TransferJob> jobs);
    void upsert(const TransferJob& job);
    void removeFinished();
    [[nodiscard]] int active() const;
    [[nodiscard]] const std::vector<TransferJob>& jobs() const noexcept { return m_jobs; }

private:
    std::vector<TransferJob> m_jobs;
};

// One pane's worth of adb file browsing. The device manager owns two of them, so the files page can
// show the phone twice; the type itself is therefore not a QML singleton and cannot be created from
// QML, it only arrives as a property.
class PhoneFiles final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by the device manager")
    Q_PROPERTY(QString serial READ serial NOTIFY openedChanged FINAL)
    Q_PROPERTY(QString phoneName READ phoneName NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool online READ online NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString folder READ folder NOTIFY folderChanged FINAL)
    Q_PROPERTY(QVariantList crumbs READ crumbs NOTIFY folderChanged FINAL)
    Q_PROPERTY(bool canGoUp READ canGoUp NOTIFY folderChanged FINAL)
    // Whether a back step is available: the folder visited before this one, or else the parent.
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY folderChanged FINAL)
    Q_PROPERTY(QAbstractItemModel* entries READ entries CONSTANT FINAL)
    Q_PROPERTY(QAbstractItemModel* transfers READ transfers CONSTANT FINAL)
    Q_PROPERTY(bool loading READ loading NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY stateChanged FINAL)
    // A specific explanation for the current folder, shown instead of the generic problem. Empty
    // unless the phone refused a folder that scoped storage protects.
    Q_PROPERTY(QString alert READ alert NOTIFY stateChanged FINAL)
    Q_PROPERTY(int itemCount READ itemCount NOTIFY stateChanged FINAL)
    // What the folder holds, before the filter; itemCount is what the list is showing.
    Q_PROPERTY(int totalCount READ totalCount NOTIFY stateChanged FINAL)
    // The text the list is narrowed to, kept on this pane so the field survives a refresh.
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged FINAL)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY selectionChanged FINAL)
    Q_PROPERTY(double selectedBytes READ selectedBytes NOTIFY selectionChanged FINAL)
    Q_PROPERTY(bool selectionHasFolders READ selectionHasFolders NOTIFY selectionChanged FINAL)
    Q_PROPERTY(QString selectedName READ selectedName NOTIFY selectionChanged FINAL)
    // What the file menu's Cut/Copy left behind, for this program run only: one list of absolute
    // paths on one phone, and whether pasting them moves or copies.
    Q_PROPERTY(int clipboardCount READ clipboardCount NOTIFY clipboardChanged FINAL)
    Q_PROPERTY(bool clipboardIsCut READ clipboardIsCut NOTIFY clipboardChanged FINAL)
    Q_PROPERTY(QString clipboardText READ clipboardText NOTIFY clipboardChanged FINAL)
    // The names a paste or a drop found already in the folder it was going into. Non-empty while the
    // question "replace, keep both or cancel" is open; conflictAsked is what opens it and the answer
    // goes back through answerConflict.
    Q_PROPERTY(int conflictCount READ conflictCount NOTIFY conflictAsked FINAL)
    Q_PROPERTY(QString conflictNames READ conflictNames NOTIFY conflictAsked FINAL)
    Q_PROPERTY(bool conflictIsCut READ conflictIsCut NOTIFY conflictAsked FINAL)
    // The whole path of the one selected folder, empty for anything else.
    Q_PROPERTY(QString selectedFolder READ selectedFolder NOTIFY selectionChanged FINAL)
    Q_PROPERTY(int activeTransfers READ activeTransfers NOTIFY transfersChanged FINAL)
    Q_PROPERTY(int transferCount READ transferCount NOTIFY transfersChanged FINAL)
    Q_PROPERTY(int dragPhase READ dragPhase NOTIFY dragChanged FINAL)
    Q_PROPERTY(double dragDone READ dragDone NOTIFY dragChanged FINAL)
    Q_PROPERTY(double dragTotal READ dragTotal NOTIFY dragChanged FINAL)
    Q_PROPERTY(int dragCount READ dragCount NOTIFY dragChanged FINAL)
    Q_PROPERTY(QStringList dragUrls READ dragUrls NOTIFY dragChanged FINAL)
    // The folders the copies were made from, in the order dragUrls is in: a drag asks whether the
    // selection still is the one the copies belong to before handing them to another window.
    Q_PROPERTY(QStringList dragPaths READ dragPaths NOTIFY dragChanged FINAL)
    Q_PROPERTY(QUrl downloadsFolder READ downloadsFolder CONSTANT FINAL)

public:
    static constexpr qint64 kDragLimit = 200LL * 1024 * 1024;
    static constexpr int kDragIdle = 0;
    static constexpr int kDragPreparing = 1;
    static constexpr int kDragReady = 2;

    struct Source {
        std::function<FilesAvailability(const QString& serial)> availability;
        // The folder this phone was last in, empty when it should start at the root.
        std::function<QString(const QString& serial)> lastFolder;
        // Told after every successful listing, so the page can come back to it next time.
        std::function<void(const QString& serial, const QString& folder)> rememberFolder;
        // What this phone said about a protected folder before, so a refusal can be explained before
        // the listing even comes back. Both are optional; without them the page still works.
        std::function<FolderAccess(const QString& serial, const QString& folder)> knownAccess;
        std::function<void(const QString& serial, const QString& folder, FolderAccess)> rememberAccess;
    };

    PhoneFiles(adb::AdbClient adb, FileTransfers& transfers, Source source, std::filesystem::path dragFolder,
               QObject* parent = nullptr);
    ~PhoneFiles() override;
    PhoneFiles(const PhoneFiles&) = delete;
    PhoneFiles& operator=(const PhoneFiles&) = delete;

    [[nodiscard]] static QString filesTag() { return QStringLiteral("files"); }
    [[nodiscard]] static QString dragTag() { return QStringLiteral("drag"); }

    [[nodiscard]] const QString& serial() const noexcept { return m_serial; }
    [[nodiscard]] QString phoneName() const { return m_availability.name; }
    [[nodiscard]] bool online() const noexcept { return !m_serial.isEmpty() && m_availability.online; }
    [[nodiscard]] const QString& folder() const noexcept { return m_folder; }
    [[nodiscard]] QVariantList crumbs() const { return folderCrumbs(m_folder); }
    [[nodiscard]] bool canGoUp() const;
    [[nodiscard]] bool canGoBack() const;
    // The folders the address field may offer, built from the folders listed on this phone. Asking
    // also starts a listing of the folder being typed when it has not been seen yet, and
    // suggestionsChanged says when that listing has added its children.
    Q_INVOKABLE QStringList addressSuggestions(const QString& text);
    [[nodiscard]] QAbstractItemModel* entries() { return &m_model; }
    [[nodiscard]] QAbstractItemModel* transfers() { return &m_transferModel; }
    [[nodiscard]] const PhoneFileModel& model() const noexcept { return m_model; }
    [[nodiscard]] const TransferListModel& transferModel() const noexcept { return m_transferModel; }
    [[nodiscard]] bool loading() const noexcept { return m_loading; }
    [[nodiscard]] bool busy() const noexcept { return m_busy > 0; }
    [[nodiscard]] QString problem() const;
    [[nodiscard]] const QString& alert() const noexcept { return m_alert; }
    [[nodiscard]] int itemCount() const { return m_model.rowCount(); }
    [[nodiscard]] int totalCount() const { return m_model.totalCount(); }
    [[nodiscard]] const QString& filter() const noexcept { return m_model.filter(); }
    void setFilter(const QString& text);
    // Handed over by FilePanes, which owns the order and remembers it per phone; the list itself
    // only has to know how to read.
    void setSort(FileSortKey key, bool descending) { m_model.setSort(key, descending); }
    [[nodiscard]] const FileSort& sort() const noexcept { return m_model.sort(); }
    [[nodiscard]] int selectedCount() const { return static_cast<int>(m_model.selected().size()); }
    [[nodiscard]] double selectedBytes() const { return static_cast<double>(m_model.selectedBytes()); }
    [[nodiscard]] bool selectionHasFolders() const { return m_model.selectionHasFolders(); }
    Q_INVOKABLE QString selectedName() const;
    // The file menu offers "add to favorites" and "sync this folder" only when this is not empty.
    [[nodiscard]] QString selectedFolder() const;
    [[nodiscard]] int clipboardCount() const noexcept { return static_cast<int>(m_clipboard.size()); }
    [[nodiscard]] bool clipboardIsCut() const noexcept { return m_clipboardCut; }
    [[nodiscard]] QString clipboardText() const;
    [[nodiscard]] int activeTransfers() const { return m_transferModel.active(); }
    [[nodiscard]] int transferCount() const { return m_transferModel.rowCount(); }
    [[nodiscard]] int dragPhase() const noexcept { return m_dragPhase; }
    [[nodiscard]] double dragDone() const;
    [[nodiscard]] double dragTotal() const noexcept { return m_dragTotal; }
    [[nodiscard]] int dragCount() const noexcept { return static_cast<int>(m_dragOrder.size()); }
    [[nodiscard]] QStringList dragUrls() const { return m_dragUrls; }
    // The same selection as paths on the phone. A drop that lands inside this window has no use for
    // the local copies above: the phone can copy them itself.
    [[nodiscard]] QStringList dragPaths() const { return m_dragPaths; }
    [[nodiscard]] QUrl downloadsFolder() const;

    Q_INVOKABLE void open(const QString& serial);
    Q_INVOKABLE void close();
    Q_INVOKABLE bool openFolder(const QString& path);
    Q_INVOKABLE void enter(int row);
    Q_INVOKABLE void up();
    // Back to the last folder visited; at the start of the history, one level up instead. Returns
    // false when neither is possible.
    Q_INVOKABLE bool back();
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void select(int row, int modifiers);
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE bool isSelected(int row) const;
    Q_INVOKABLE QString nameProblem(const QString& name, const QString& current = {}) const;
    Q_INVOKABLE bool makeFolder(const QString& name);
    Q_INVOKABLE bool rename(const QString& from, const QString& to);
    Q_INVOKABLE bool removeSelected();
    Q_INVOKABLE void copySelection(bool cut);
    Q_INVOKABLE bool paste();
    // The same paste, into a row the person right-clicked instead of into the open folder. The row
    // menu offers it only for a folder, so the target is a folder by the time it arrives.
    Q_INVOKABLE bool pasteInto(const QString& folder);
    // Copies or moves items that live on another phone into the folder this pane shows: each item is
    // pulled to a temporary folder here and then pushed up as a new file on this phone. `done` gets
    // the keys ("serial\npath") of the items that landed; a move deletes the source only after its
    // copy is safe on this phone. Items from this phone are refused: they belong to carryInto.
    bool importFromPhones(const std::vector<PhoneImportItem>& items, bool cut,
                          std::function<void(const QStringList&)> done = {}, const QString& folder = {});
    // What `source` holds on its clipboard, put down in `folder` on this pane's phone. The clipboard
    // lives on the pane the copy was made in, but the question about a name that is already there
    // has to be asked by the pane the files land in, so the paste runs here and reads the other
    // pane's list of paths.
    bool pasteFrom(PhoneFiles& source, const QString& folder);
    [[nodiscard]] const QStringList& clipboardPaths() const noexcept { return m_clipboard; }
    [[nodiscard]] const QString& clipboardSerial() const noexcept { return m_clipboardSerial; }
    // 0 cancels, 1 replaces what is already there, 2 keeps both by naming the copy beside it. The
    // one place the answer to conflictAsked is read, so the dialog and the work cannot disagree.
    Q_INVOKABLE void answerConflict(int choice);
    [[nodiscard]] int conflictCount() const noexcept { return static_cast<int>(m_conflict.names.size()); }
    [[nodiscard]] QString conflictNames() const;
    [[nodiscard]] bool conflictIsCut() const noexcept { return m_conflict.cut; }
    // The selected rows as paths on this phone. The split view carries them from one pane to the
    // other, where going through the clipboard would lose whatever the user copied earlier.
    [[nodiscard]] Q_INVOKABLE QStringList selectedPaths() const;
    // What the row at `row` is. A drop that lands on a folder row is a drop into that folder, so the
    // page reads the destination from the row rather than from the folder the pane shows.
    [[nodiscard]] Q_INVOKABLE QString rowPath(int row) const;
    [[nodiscard]] Q_INVOKABLE bool rowIsFolder(int row) const;
    // Copies or moves those paths into the folder this pane shows. Same phone on both sides, so
    // nothing passes through this computer; refuses a folder that would land inside itself and a
    // target that is the source's own folder. The overload with a callback is what the split view
    // uses to read the source folder again once a move has landed there.
    Q_INVOKABLE bool receive(const QStringList& paths, bool cut);
    bool receive(const QStringList& paths, bool cut, std::function<void(bool)> done);
    // The quick paths: what is selected goes to a folder the user named in advance, without the
    // list moving there first. Same rules as receive, so a folder cannot be sent into itself and a
    // file cannot be sent to the folder it already sits in.
    Q_INVOKABLE bool sendSelectedTo(const QString& folder, bool cut);
    // Explicit paths into an explicit folder. The split view calls it when a drop lands on one
    // folder row rather than on the pane as a whole, so the destination is the row and not the
    // folder the pane happens to be showing. Every caller still funnels through carry(), which is
    // where "already in this folder" and "a folder into itself" are refused.
    Q_INVOKABLE bool carryInto(const QStringList& paths, const QString& folder, bool cut);
    bool carryInto(const QStringList& paths, const QString& folder, bool cut,
                   std::function<void(bool)> done);
    // Copies those paths next to themselves in the folder this pane shows, naming each copy so the
    // original survives: a drop inside one pane with Ctrl held is a copy, and the paste rules give
    // everything the same name, which here means the phone would overwrite the file being copied.
    // Only a folder the listing already holds can be named; anything else is copied as it is.
    bool duplicateInto(const QStringList& paths, std::function<void(bool)> done);
    Q_INVOKABLE void forgetClipboard();
    Q_INVOKABLE int upload(const QList<QUrl>& urls);
    // Ctrl+V on the phone files page: pushes whatever was copied on Windows (files, folders or a
    // screenshot) into the folder the page is showing. Returns how many items were queued.
    Q_INVOKABLE int pasteFromSystemClipboard();
    Q_INVOKABLE int downloadSelected(const QUrl& folder);
    Q_INVOKABLE QString prepareDrag();
    // Whether the copies made for dragging out are of the files selected right now, in the same
    // order. A drag asks this before it starts: the copies outlive a change of selection, and handing
    // Explorer what was picked last time is worse than not starting.
    Q_INVOKABLE bool dragMatchesSelection() const;
    Q_INVOKABLE void cancelDrag();
    Q_INVOKABLE void finishDrag();
    // A drag that ended inside this window: the copies made for dragging out are of no use, so the
    // folder holding them goes away now instead of at the next start of the app. Called by the
    // split view, which is the only place that knows a drop stayed in this window.
    Q_INVOKABLE void discardDragCopies();
    Q_INVOKABLE void cancelTransfer(double id);
    Q_INVOKABLE void clearTransfers();
    Q_INVOKABLE QString sizeText(double bytes) const;

    void refreshAvailability();

signals:
    void openedChanged();
    void folderChanged();
    void stateChanged();
    void selectionChanged();
    void filterChanged();
    void clipboardChanged();
    // The background listing started by addressSuggestions() added folders it can now offer.
    void suggestionsChanged();
    // Something asked for is about to land on a name that is already in the folder. The names are
    // readable while it is open; answerConflict closes it.
    void conflictAsked();
    void transfersChanged();
    void dragChanged();
    void notice(const QString& text, const QString& tone);

private:
    void post(std::function<void()> task);
    void work(const std::stop_token& stop);
    void list(bool force);
    void listed(quint64 generation, adb::AdbResult<std::vector<adb::RemoteEntry>> result);
    // Navigation with or without a history entry: back() must not push the folder it leaves onto
    // the very history it is walking.
    bool showFolder(const QString& folder, bool remember);
    [[nodiscard]] QStringList knownFoldersFor(const QString& text);
    void rememberKnownFolders();
    void suggestionsListed(const QString& serial, const QString& folder, bool ok,
                           const QStringList& children);
    void importUpdated(const TransferJob& job);
    void importSourceRemoved(const QString& key, bool ok);
    void finishImportIfDone();
    void operate(std::function<adb::AdbResult<void>(const AdbFileBackend&, const std::string&)> operation,
                 const QString& success, std::function<QString(const QString&)> failure,
                 std::function<void(bool)> done = {});
    void operated(const QString& serial, bool ok, const QString& text, bool refused,
                  const std::function<void(bool)>& done);
    // Why a folder could not be read, in the user's words, or empty when there is nothing worth
    // saying beyond the generic problem line.
    [[nodiscard]] QString accessHint(FolderAccess access) const;
    void rememberAccess(FolderAccess access);
    void recallAccess(const QString& folder);
    void transferUpdated(const QVariantMap& job);
    void dragUpdated(const TransferJob& job);
    void resetDrag();
    void cleanDragFolders() const;
    // The one place that copies or moves paths into a folder on this phone: the clipboard, a paste
    // from the menu and a carry between panes all end up here.
    bool carry(const QStringList& paths, const QString& folder, bool cut,
               std::function<void(bool)> done = {});
    // What to do about a name that is already in the target folder. Ask is what the page does: the
    // question goes up as conflictAsked and the answer comes back through answerConflict.
    enum class Conflict : std::uint8_t { Ask, Replace, KeepBoth };
    bool carry(const QStringList& paths, const QString& folder, bool cut, std::function<void(bool)> done,
               Conflict conflict);
    // Reads the target folder before anything is written: one listing, then the copy is either
    // started at once or held until the question is answered. On the worker thread.
    void checkCarry(QStringList paths, const QString& folder, bool cut, std::function<void(bool)> done,
                    Conflict conflict);
    // The listing is back: names that are free are copied as they are, the others are replaced or
    // given a name of their own. Runs on this side.
    void carryChecked(QStringList paths, const QString& folder, bool cut, std::function<void(bool)> done,
                      Conflict conflict, bool listed, const QStringList& taken);
    // The copy itself: one shell round trip, with the names a replace has to clear first.
    void startCarry(const QStringList& paths, const QStringList& targets, bool cut,
                    const QStringList& replace, std::function<void(bool)> done);
    // A carry held while the person decides. Its paths are the ones that clashed, so the dialog can
    // say which names are in the way.
    struct PendingCarry {
        QStringList paths;
        QStringList names;
        QString folder;
        bool cut = false;
        std::function<void(bool)> done;
    };
    PendingCarry m_conflict;

    const AdbFileBackend m_backend;
    FileTransfers& m_transfers;
    Source m_source;
    std::filesystem::path m_dragRoot;
    std::filesystem::path m_dragRun;
    PhoneFileModel m_model;
    TransferListModel m_transferModel;
    QString m_serial;
    FilesAvailability m_availability;
    QString m_folder;
    quint64 m_generation = 0;
    bool m_loading = false;
    bool m_relist = false;
    // Set while the first listing of a remembered folder is in flight, so a folder that has since been
    // deleted on the phone climbs to the nearest one that still exists instead of showing an error.
    bool m_restoring = false;
    int m_restoreHops = 0;
    QString m_listProblem;
    QString m_alert;
    // Absolute paths on m_clipboardSerial. The clipboard is deliberately not persisted: pasting
    // files that were cut in an earlier run would move files the user has forgotten about.
    QStringList m_clipboard;
    QString m_clipboardSerial;
    bool m_clipboardCut = false;
    // Folders visited on this phone, newest last, for the back button.
    QStringList m_history;
    // Folders the address field knows about: everything listed plus the folder ancestors. Cleared
    // when another phone is opened.
    QStringList m_knownFolders;
    QSet<QString> m_suggestTried;
    // Items being brought over from another phone, keyed by the transfer job carrying them.
    struct ImportItem {
        QString sourceSerial;
        QString sourcePath;
        QString name;
        QString key;
        int stage = 0;
        QString local;
    };
    std::map<qint64, ImportItem> m_imports;
    int m_importTotal = 0;
    int m_importFailed = 0;
    int m_importPendingDeletes = 0;
    bool m_importCut = false;
    QStringList m_importDoneKeys;
    QString m_importError;
    std::function<void(const QStringList&)> m_importDone;
    QString m_importSerial;
    QString m_importFolder;
    std::filesystem::path m_importRoot;
    int m_busy = 0;
    int m_dragPhase = kDragIdle;
    quint64 m_dragNumber = 0;
    std::vector<qint64> m_dragOrder;
    std::map<qint64, double> m_dragDone;
    std::map<qint64, QString> m_dragFiles;
    double m_dragTotal = 0;
    QStringList m_dragUrls;
    QStringList m_dragPaths;
    // The folder this drag downloaded into, so it can be removed the moment it is not needed.
    std::filesystem::path m_dragFolder;
    std::mutex m_mutex;
    std::condition_variable_any m_wake;
    std::deque<std::function<void()>> m_tasks;
    std::jthread m_worker;
};

}
