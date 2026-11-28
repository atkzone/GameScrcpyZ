#pragma once

#include "FolderSync.h"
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

public:
    explicit FolderSyncService(QObject* parent = nullptr);
    ~FolderSyncService() override;
    FolderSyncService(const FolderSyncService&) = delete;
    FolderSyncService& operator=(const FolderSyncService&) = delete;

    static FolderSyncService* instance() noexcept { return s_instance; }

    [[nodiscard]] QVariantList pairs() const;
    [[nodiscard]] QString problem() const;
    [[nodiscard]] bool running() const;
    [[nodiscard]] QString runningId() const;
    [[nodiscard]] QString runningName() const;
    [[nodiscard]] int queued() const;
    [[nodiscard]] QVariantMap lastReport() const;
    [[nodiscard]] QVariantMap tuning() const;

    // Reads folder-sync.json again. Called once by the page and after any change from here.
    Q_INVOKABLE void reload();
    // Returns an empty string when the pair was added, or the reason it was not.
    Q_INVOKABLE QString addPair(const QString& local, const QString& remote, const QString& name,
                                const QString& serial);
    Q_INVOKABLE void removePair(const QString& id);
    Q_INVOKABLE void setPairEnabled(const QString& id, bool enabled);
    Q_INVOKABLE void setPairDirection(const QString& id, const QString& direction);

    // Empty when the pair was queued, otherwise why nothing will run. The page shows that line,
    // because "I clicked Sync and nothing happened" is the worst possible answer.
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
    Q_INVOKABLE QString setTuning(int keepReports, int lockRetries, int quarantineDays);

signals:
    void pairsChanged();
    void problemChanged();
    void runningChanged();
    void reportChanged();
    void tuningChanged();

private:
    void work(std::stop_token alive);
    void runPair(const QString& id);
    void enqueue(const QStringList& ids);
    void storeConfig();
    [[nodiscard]] std::filesystem::path configFile() const;
    [[nodiscard]] std::filesystem::path stateFile(const QString& pairId) const;
    [[nodiscard]] std::filesystem::path logFolder() const;

    const adb::AdbClient m_adb;
    const std::filesystem::path m_data;

    mutable std::mutex m_mutex;
    FolderSyncConfig m_config;
    QString m_problem;
    std::deque<QString> m_queue;
    std::condition_variable_any m_wake;
    QString m_runningId;
    std::stop_source m_stop;
    std::jthread m_worker;

    // Only the main thread touches the report; the worker hands it over through the event loop.
    QVariantMap m_lastReport;

    static inline FolderSyncService* s_instance = nullptr;
};

}
