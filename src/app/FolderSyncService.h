#pragma once

#include "FolderSync.h"
#include "FolderSyncPlan.h"
#include "FolderSyncRun.h"

#include <gs/adb/AdbClient.h>

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <condition_variable>
#include <deque>
#include <filesystem>
#include <mutex>
#include <optional>
#include <stop_token>
#include <thread>

class QJSEngine;
class QQmlEngine;

namespace gs::app {

// The sync page and the capsule button talk to this. It owns the pairs, the queue and the one thread
// that touches a phone: two runs at once would fight over the same adb channel and slow each other
// down, so requests wait their turn and the user sees which one is running.
//
// Not `final`: a singleton that can be default-constructed is created by the engine through
// QQmlPrivate::QQmlElement<T>, which derives from it. `final` there fails to compile with C3246.
class FolderSyncService : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(FolderSync)
    QML_SINGLETON
    Q_PROPERTY(QVariantList pairs READ pairs NOTIFY pairsChanged FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY problemChanged FINAL)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged FINAL)
    Q_PROPERTY(QString runningId READ runningId NOTIFY runningChanged FINAL)
    Q_PROPERTY(QString runningName READ runningName NOTIFY runningChanged FINAL)
    Q_PROPERTY(int queued READ queued NOTIFY runningChanged FINAL)
    Q_PROPERTY(QVariantMap lastReport READ lastReport NOTIFY reportChanged FINAL)
    Q_PROPERTY(QVariantMap tuning READ tuning NOTIFY tuningChanged FINAL)
    // What a run would do, read from both sides without touching a file. Empty until a pair is
    // previewed; the page shows it as the decision list.
    Q_PROPERTY(QVariantMap preview READ preview NOTIFY previewChanged FINAL)
    // The comparison program the user pointed at, or empty when none is set.
    Q_PROPERTY(QString compareTool READ compareTool NOTIFY compareToolChanged FINAL)
    // The phone's clock against this computer's: `checked`, `serial`, `localMs`, `phoneMs`,
    // `offsetMs` (positive means the phone is ahead), `drift` (seconds, rounded), `matters` (whether
    // the drift is wider than the tolerance the comparison uses) and `problem`. Empty until a phone's
    // clock is read, and cleared again when the reading is no longer about the phone on screen.
    Q_PROPERTY(QVariantMap clock READ clock NOTIFY clockChanged FINAL)

public:
    explicit FolderSyncService(QObject* parent = nullptr);
    ~FolderSyncService() override;
    FolderSyncService(const FolderSyncService&) = delete;
    FolderSyncService& operator=(const FolderSyncService&) = delete;

    static FolderSyncService* instance() noexcept { return s_instance; }

    [[nodiscard]] QVariantList pairs() const;
    // How many pairs of this phone are switched on, which is what syncDevice() would run. The
    // palette reads it per refresh, so it counts under the lock instead of building a variant list.
    [[nodiscard]] int enabledPairCount(const QString& serial) const;
    [[nodiscard]] QString problem() const;
    [[nodiscard]] bool running() const;
    [[nodiscard]] QString runningId() const;
    [[nodiscard]] QString runningName() const;
    [[nodiscard]] int queued() const;
    [[nodiscard]] QVariantMap lastReport() const;
    [[nodiscard]] QVariantMap tuning() const;
    [[nodiscard]] QVariantMap preview() const;
    [[nodiscard]] QString compareTool() const;
    [[nodiscard]] QVariantMap clock() const;

    // Reads folder-sync.json again. Called once by the page and after any change from here.
    Q_INVOKABLE void reload();
    // Returns an empty string when the pair was added, or the reason it was not.
    Q_INVOKABLE QString addPair(const QString& local, const QString& remote, const QString& name,
                                const QString& serial);
    // Adds a pair with both sides spelled out. `leftKind` is "phone" for the left phone (leftSerial
    // names it), anything else is this computer's local folder. The right side is always a phone.
    Q_INVOKABLE QString addPairEndpoints(const QString& leftKind, const QString& leftSerial,
                                         const QString& leftPath, const QString& rightSerial,
                                         const QString& rightPath, const QString& name);
    Q_INVOKABLE void removePair(const QString& id);
    Q_INVOKABLE void setPairEnabled(const QString& id, bool enabled);
    Q_INVOKABLE void setPairDirection(const QString& id, const QString& direction);
    // What a run does with a file both sides changed. Stored with the pair; an unknown spelling falls
    // back to keeping both copies, which is the reading that cannot lose a version.
    Q_INVOKABLE void setPairConflictPolicy(const QString& id, const QString& policy);
    // What a run does when one side removed something: move the other copy into the sync folder's
    // trash (the default), remove it there too, or only report it. An unknown spelling falls back to
    // quarantine, the reading that cannot lose a file.
    Q_INVOKABLE void setPairDeletePolicy(const QString& id, const QString& policy);
    // Whether a copy carries the other side's modification time and permissions. Turning it off is
    // what people want on a phone whose clock is wrong, or for a folder a NAS rewrites behind us.
    Q_INVOKABLE void setPairPreserveAttributes(const QString& id, bool on);
    // The rules that keep things behind, one per line in .gitignore syntax. Empty means everything
    // travels. Empty return when the pair now carries them, otherwise why not -- and `pairs` then
    // shows what was actually stored, which is what the field is redrawn from.
    Q_INVOKABLE QString setPairIgnore(const QString& id, const QString& text);

    // Adds one chosen subfolder or file to the ignore list: a folder by `rel/`, which is the folder
    // and everything under it, and a file by `rel`. Empty when the rule was added, otherwise why not.
    Q_INVOKABLE QString addExclude(const QString& id, const QString& rel, bool directory);

    // Adds the rules that keep only the chosen subfolder or file: everything ignored, then the path
    // and its contents put back. Three lines, because a folder that is ignored cannot be walked into
    // to find the exception living below it.
    Q_INVOKABLE QString addInclude(const QString& id, const QString& rel, bool directory);

    // Takes one rule back off. Empty when it was there, otherwise why not.
    Q_INVOKABLE QString removeIgnore(const QString& id, const QString& line);

    // What is inside one folder of the pair's own folder, for the picker that lets somebody point at
    // a subfolder instead of typing a rule. `rel` is below the pair's root and empty at the top;
    // anything that would climb out of the root returns nothing at all. Each entry is a map with
    // name, rel, directory and bytes, folders first and then by name, 500 at most.
    Q_INVOKABLE QVariantList browsePair(const QString& id, const QString& rel);

    // Where a pair points: its name, both folders and the phone. Everything else about the pair --
    // direction, policies, filters, whether it is switched on -- is left exactly as it was, which is
    // what makes re-pointing a pair cheaper than removing it and adding it again. Moving either folder
    // starts the pair over: the baseline recorded against the old folder would otherwise read as a
    // folder-wide deletion on the next run.
    Q_INVOKABLE QString updatePairTarget(const QString& id, const QString& name, const QString& local,
                                         const QString& remote, const QString& serial);
    Q_INVOKABLE QString updatePairTargetEndpoints(const QString& id, const QString& name,
                                                  const QString& leftKind, const QString& leftSerial,
                                                  const QString& leftPath, const QString& rightSerial,
                                                  const QString& rightPath);
    // A copy of the pair under its own id, switched off so nothing runs twice by accident, and with a
    // name that can be told apart in the list. Returns the new id, or empty when there was nothing to
    // copy.
    Q_INVOKABLE QString duplicatePair(const QString& id);

    // Reads the phone's clock against this computer's; the answer arrives in `clock`, and the return
    // value is only why nothing could be read. Queued like a run, because it is one more adb round
    // trip and must not overtake the one that is going.
    Q_INVOKABLE QString checkClock(const QString& serial);
    // Sets one side's clock to the other's. Empty when it was set -- and the reading is taken again
    // afterwards, because "the command said ok" is not a clock that is right. A phone that refuses
    // (no SET_TIME, an old ROM that spells it differently) says so; this computer needs to run as
    // administrator to set its own clock and says that too, rather than pretending.
    Q_INVOKABLE QString correctPhoneClock(const QString& serial);
    Q_INVOKABLE QString correctLocalClock(const QString& serial);

    // Empty when the pair was queued, otherwise why nothing will run. The page shows that line,
    // because "I clicked Sync and nothing happened" is the worst possible answer.
    //
    // This runs a pair without asking. The page does not call it: a run is decided file by file on
    // the plan board (previewPair, then syncChosen with the decisions made there), so "Sync this
    // pair" opens the board rather than copying straight away. It stays for the batch paths and for
    // a script that has already decided.
    Q_INVOKABLE QString syncPair(const QString& id);
    Q_INVOKABLE QString syncSelection(const QStringList& ids);
    // The capsule button: every enabled pair of this phone.
    Q_INVOKABLE QString syncDevice(const QString& serial);
    // Stops the pair that is running; the ones already queued stay queued.
    Q_INVOKABLE void cancel();

    // Loads the newest report of a pair from the log folder so the page can show history after a
    // restart. A pair that never ran keeps an empty report.
    Q_INVOKABLE void showLastReport(const QString& pairId);
    // The reports this pair still has, newest first, with just enough of each to label a row.
    Q_INVOKABLE QVariantList reportHistory(const QString& pairId);
    // Shows one report from that history. False when the name is not one of them, because a name that
    // does not come from reportHistory must not be able to name a file anywhere on the disk.
    Q_INVOKABLE bool openReport(const QString& pairId, const QString& name);
    // Empty when the values were stored, otherwise why not. Out-of-range values are pulled back into
    // range rather than refused; the caller reads `tuning` back to show what was actually stored.
    Q_INVOKABLE QString setTuning(int keepReports, int lockRetries, int quarantineDays, int mtimeSlack,
                                  bool versioning, int keepVersions);

    // Reads both folders and fills `preview` with the actions a run would take. Nothing is copied or
    // removed: the preview is the "what would happen" screen, and the run that follows it carries the
    // decisions made there.
    Q_INVOKABLE QString previewPair(const QString& id);
    // Runs a pair with the preview's decisions applied. `choices` is a list of maps with `rel` and
    // `choice`; a row that is not there follows the plan.
    Q_INVOKABLE QString syncChosen(const QString& id, const QVariantList& choices);
    // Empty when the path was stored, otherwise why not. An empty path turns comparison off.
    Q_INVOKABLE QString setCompareTool(const QString& path);
    // Opens the comparison program on one previewed file: this computer's copy beside the phone's.
    // Queued like a run, because fetching the phone's copy takes a round trip.
    Q_INVOKABLE QString compareFile(const QString& pairId, const QString& rel);

signals:
    void pairsChanged();
    void problemChanged();
    void runningChanged();
    void reportChanged();
    void tuningChanged();
    void previewChanged();
    void compareToolChanged();
    void clockChanged();
    // Why a comparison could not be opened; empty never arrives.
    void compareProblem(const QString& problem);

private:
    // One piece of work for the single thread that touches a phone. A preview and a comparison use
    // the same queue as a run so two of them can never talk to adb at once.
    struct Job {
        QString id;
        QString rel;         // a comparison names the file it opens
        QString serial;      // a clock reading names the phone, not a pair
        SyncChoices choices; // a run that came from the preview carries the decisions made there
        bool planOnly = false;
        bool clockOnly = false;
        // Empty reads the clock; `Target` writes the phone's clock from this computer's, `Source`
        // writes this computer's from the phone's.
        enum class ClockWork : std::uint8_t { Read, Target, Source } clock = ClockWork::Read;
    };

    void work(std::stop_token alive);
    void runJob(const Job& job);
    void runPair(const Job& job);
    void previewPairOnWorker(const Job& job);
    void compareOnWorker(const Job& job);
    void clockOnWorker(const Job& job);
    // Queues one clock reading (or one clock write) for the worker; the shared front of the three
    // public entry points, which differ only in what the worker is asked to do.
    [[nodiscard]] QString queueClock(const QString& serial, Job::ClockWork work);
    // Reads the phone's clock and hands the answer to the main thread. Zero seconds means the phone
    // did not answer, and `problem` says what it said instead.
    [[nodiscard]] std::int64_t readPhoneClock(const QString& serial, std::int64_t* referenceMs,
                                              QString* problem);
    void enqueue(const QStringList& ids);
    void push(Job job);
    // A preview left open was built from the pair as it was; once something it reads changes, reading
    // the folders again is cheaper than showing a plan nobody will run. Does nothing when the open
    // preview belongs to another pair.
    void rebuildPreviewIfOpen(const QString& pairId);
    // The body shared by the two filter fields: writes the lists it is given, leaves the other
    // alone, and re-plans an open preview because the rows it lists come from these patterns.
    QString applyFilters(const QString& id, const std::optional<QStringList>& include,
                         const std::optional<QStringList>& exclude);
    void storeConfig();
    [[nodiscard]] std::filesystem::path configFile() const;
    [[nodiscard]] std::filesystem::path stateFile(const QString& pairId) const;
    [[nodiscard]] std::filesystem::path logFolder() const;
    // A stable local folder for a pair whose left side is a phone: holds the run lock, parked
    // versions and the staging files a phone-to-phone copy goes through.
    [[nodiscard]] std::filesystem::path workFolder(const QString& pairId) const;

    const adb::AdbClient m_adb;
    const std::filesystem::path m_data;

    mutable std::mutex m_mutex;
    FolderSyncConfig m_config;
    QString m_problem;
    std::deque<Job> m_queue;
    std::condition_variable_any m_wake;
    QString m_runningId;
    std::stop_source m_stop;
    std::jthread m_worker;

    // Only the main thread touches the report and the preview; the worker hands them over through
    // the event loop.
    QVariantMap m_lastReport;
    QVariantMap m_preview;
    QVariantMap m_clock;

    static inline FolderSyncService* s_instance = nullptr;
};

}
