#pragma once

#include "AppActions.h"

#include <gs/protocol/Enums.h>
#include <gs/protocol/Messages.h>

#include <QAbstractListModel>
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QUrl>
#include <QVariant>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

class QJSEngine;
class QQmlEngine;

namespace gs::app {

struct AppItem {
    QString package;
    QString label;
    std::uint64_t versionCode = 0;
    bool system = false;
    bool game = false;
    bool enabled = true;
    QString icon;
};

class AppListModel final : public QAbstractListModel
{
    Q_OBJECT

public:
    enum Role {
        PackageRole = Qt::UserRole + 1,
        LabelRole,
        IconRole,
        SystemRole,
        GameRole,
        EnabledRole,
        CheckedRole,
    };
    Q_ENUM(Role)

    enum class Filter : std::uint8_t {
        All,
        Games,
        System,
    };

    explicit AppListModel(QObject* parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

    void reset(std::vector<AppItem> apps);
    void setIcon(const QString& package, const QString& icon);
    void setFilter(Filter filter);
    void setQuery(const QString& query);
    [[nodiscard]] const std::vector<AppItem>& all() const noexcept { return m_apps; }
    [[nodiscard]] const AppItem* find(const QString& package) const;
    [[nodiscard]] QString packageAt(int row) const;
    void setChecked(const QString& package, bool checked);
    void checkShown();
    void clearChecked();
    [[nodiscard]] bool isChecked(const QString& package) const { return m_checked.contains(package); }
    [[nodiscard]] QStringList checkedPackages() const;
    [[nodiscard]] int checkedCount() const noexcept { return static_cast<int>(m_checked.size()); }

private:
    [[nodiscard]] bool accepts(const AppItem& app) const;
    void refilter();
    void checksChanged();

    std::vector<AppItem> m_apps;
    std::vector<std::size_t> m_shown;
    Filter m_filter = Filter::All;
    QString m_query;
    std::set<QString> m_checked;
};

struct AppAvailability {
    QString name;
    bool connected = false;
    // The phone is answering, but the list is not there yet: a session that only lists apps takes a
    // moment to start, and "connect this phone" would be wrong while it is already connecting.
    bool connecting = false;
    bool apps = false;
    bool bulk = false;
    bool independent = false;
};

// What one app is opened with when it gets a display of its own. A zero or negative field follows
// the phone's own settings, so a profile only ever says what it wants to differ about.
struct AppProfile {
    // The display the app draws on; 0 x 0 keeps the default for the chosen size.
    int width = 0;
    int height = 0;
    int density = 0;
    int maxSize = 0;
    int maxFps = 0;
    int bitrateKbps = 0;
    int codec = -1;
    int audio = -1;
    int audioBitrateKbps = 0;
    int screenOff = -1;

    [[nodiscard]] bool empty() const noexcept
    {
        return width <= 0 && height <= 0 && density <= 0 && maxSize <= 0 && maxFps <= 0 && bitrateKbps <= 0 &&
               codec < 0 && audio < 0 && audioBitrateKbps <= 0 && screenOff < 0;
    }
};

class AppCatalog final : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString serial READ serial NOTIFY openedChanged FINAL)
    Q_PROPERTY(QString phoneName READ phoneName NOTIFY stateChanged FINAL)
    Q_PROPERTY(QAbstractItemModel* apps READ apps CONSTANT FINAL)
    Q_PROPERTY(bool loading READ loading NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool ready READ ready NOTIFY stateChanged FINAL)
    // The list on screen came from the cache this computer kept for this phone, and the phone has
    // not answered since: worth showing at once, and worth saying that it is being refreshed.
    Q_PROPERTY(bool stale READ stale NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool independentDisplays READ independentDisplays NOTIFY stateChanged FINAL)
    Q_PROPERTY(QString problem READ problem NOTIFY stateChanged FINAL)
    Q_PROPERTY(bool canRetry READ canRetry NOTIFY stateChanged FINAL)
    Q_PROPERTY(int total READ total NOTIFY countsChanged FINAL)
    Q_PROPERTY(int games READ games NOTIFY countsChanged FINAL)
    Q_PROPERTY(int systemApps READ systemApps NOTIFY countsChanged FINAL)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged FINAL)
    Q_PROPERTY(int filter READ filter WRITE setFilter NOTIFY filterChanged FINAL)
    Q_PROPERTY(QString current READ current WRITE setCurrent NOTIFY currentChanged FINAL)
    Q_PROPERTY(QVariantMap currentApp READ currentApp NOTIFY currentChanged FINAL)
    Q_PROPERTY(bool selecting READ selecting WRITE setSelecting NOTIFY selectionChanged FINAL)
    Q_PROPERTY(int checkedCount READ checkedCount NOTIFY selectionChanged FINAL)
    Q_PROPERTY(QVariantMap eligible READ eligible NOTIFY selectionChanged FINAL)
    Q_PROPERTY(bool busy READ busy NOTIFY workChanged FINAL)
    Q_PROPERTY(QString activity READ activity NOTIFY workChanged FINAL)
    Q_PROPERTY(QVariantList pinned READ pinned NOTIFY pinnedChanged FINAL)
    Q_PROPERTY(bool currentPinned READ currentPinned NOTIFY pinnedChanged FINAL)
    Q_PROPERTY(int profileCount READ profileCount NOTIFY profileChanged FINAL)

public:
    static constexpr int kIconSize = 64;
    static constexpr std::size_t kIconsInFlight = 3;
    static constexpr int kBusyRetries = 2;
    static constexpr int kProfilesVersion = 1;

    struct Source {
        std::function<AppAvailability(const QString& serial)> availability;
        std::function<bool(const QString& serial, std::uint32_t requestId)> list;
        // Pulls the app's icon PNG out of its apk on this computer instead of asking the phone to
        // draw it, so one bad icon can neither crash the server nor fail the list.
        std::function<QByteArray(const QString& serial, const QString& package)> resolveIcon;
        std::function<void(const QString& serial, const QString& package, const QString& label, bool independent,
                           bool tablet, const AppProfile& profile)>
            launch;
        // A name for the phone that outlives one attachment: a wireless serial carries a port that
        // changes between connections, so the app list cache is kept per phone instead.
        std::function<QString(const QString& serial)> deviceKey;
        std::function<QStringList(const QString& serial)> pinned;        std::function<void(const QString& serial, const QString& package)> pin;
        std::function<void(const QString& serial, const QString& package)> unpin;
        // Writes the favourites back in the order the user dragged them into.
        std::function<void(const QString& serial, const QStringList& packages)> orderPinned;
    };

    struct Actions {
        std::function<quint64(const QString& serial, PackageAction action, const QString& package)> act;
        std::function<quint64(const QString& serial, const QString& apkPath)> install;
        // The list needs a session, and the phone is not always mirrored. Opening the page asks for
        // one and closing it gives it back, so a phone that is only being browsed costs one process
        // while the page is in front of the user and nothing after it.
        std::function<void(const QString& serial)> openSession;
        std::function<void(const QString& serial)> closeSession;
    };

    AppCatalog(std::filesystem::path iconDirectory, Source source, QObject* parent = nullptr);
    ~AppCatalog() override;

    static AppCatalog* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine);

    [[nodiscard]] const QString& serial() const noexcept { return m_serial; }
    [[nodiscard]] QString phoneName() const { return m_availability.name; }
    [[nodiscard]] QAbstractItemModel* apps() { return &m_model; }
    [[nodiscard]] const AppListModel& model() const noexcept { return m_model; }
    [[nodiscard]] bool loading() const;
    [[nodiscard]] bool ready() const;
    [[nodiscard]] bool stale() const noexcept { return m_stale; }
    [[nodiscard]] bool independentDisplays() const { return ready() && m_availability.independent; }
    [[nodiscard]] QString problem() const;
    [[nodiscard]] bool canRetry() const { return m_listFailed; }
    [[nodiscard]] int total() const;
    [[nodiscard]] int games() const;
    [[nodiscard]] int systemApps() const;
    [[nodiscard]] const QString& query() const noexcept { return m_query; }
    void setQuery(const QString& query);
    [[nodiscard]] int filter() const noexcept { return m_filter; }
    void setFilter(int filter);
    [[nodiscard]] std::size_t iconsInFlight() const noexcept { return m_iconResolving.size(); }
    void setActions(Actions actions);
    [[nodiscard]] const QString& current() const noexcept { return m_current; }
    void setCurrent(const QString& package);
    [[nodiscard]] QVariantMap currentApp() const;
    [[nodiscard]] bool selecting() const noexcept { return m_selecting; }
    void setSelecting(bool selecting);
    [[nodiscard]] int checkedCount() const noexcept { return m_model.checkedCount(); }
    // The packages the selection mode has ticked, in the order they will be cast.
    [[nodiscard]] Q_INVOKABLE QStringList checkedPackages() const { return m_model.checkedPackages(); }
    [[nodiscard]] QVariantMap eligible() const;
    [[nodiscard]] bool busy() const noexcept { return !m_running.empty(); }
    [[nodiscard]] QString activity() const;
    // The pinned apps for the current device, as {package, label, icon} entries in pin order.
    [[nodiscard]] QVariantList pinned() const;
    [[nodiscard]] bool currentPinned() const;
    // The apps that have launch settings of their own.
    [[nodiscard]] int profileCount() const noexcept { return static_cast<int>(m_profiles.size()); }
    [[nodiscard]] Q_INVOKABLE QVariantMap profile(const QString& package) const;
    [[nodiscard]] AppProfile launchProfile(const QString& package) const;

    Q_INVOKABLE void open(const QString& serial);
    Q_INVOKABLE void close();
    Q_INVOKABLE void reload();
    Q_INVOKABLE void launch(const QString& package, bool independent, bool tablet = false);
    // Switches the app on for this phone and starts it once that worked: the entries are reachable
    // for an app that is switched off, and starting it without enabling it can only fail.
    Q_INVOKABLE void enableAndLaunch(const QString& package, bool independent, bool tablet = false);
    Q_INVOKABLE void copyPackage(const QString& package) const;
    Q_INVOKABLE void toggleChecked(const QString& package);
    Q_INVOKABLE void togglePinned(const QString& package);
    // Moves a favourite to another place in the row; the row is dragged, so the caller only names
    // where it started and where it was let go.
    Q_INVOKABLE void movePinned(int from, int to);
    Q_INVOKABLE void setProfile(const QString& package, const QVariantMap& values);
    Q_INVOKABLE void clearProfile(const QString& package);
    Q_INVOKABLE bool hasProfile(const QString& package) const;
    // Where the launch settings live. Defaults to "app-profiles.json" beside the icon folder; tests
    // point it at their own temporary folder so one test's settings never reach the next.
    void setProfileFile(std::filesystem::path file);
    // The display sizes the tablet layout is offered with, in the order the interface shows them.
    Q_INVOKABLE QVariantList displayPresets() const;
    Q_INVOKABLE void checkAll();
    Q_INVOKABLE void clearChecked();
    Q_INVOKABLE QVariantMap plan(const QString& action, bool batch) const;
    Q_INVOKABLE int run(const QString& action, const QStringList& packages);
    Q_INVOKABLE int install(const QList<QUrl>& files);
    // The rows the app list is showing, so their icons are fetched before the hundreds of off-screen
    // ones. A huge list otherwise queues every icon ahead of the ones on screen.
    Q_INVOKABLE void setViewportIndexes(const QList<int>& rows);

    void listed(const QString& serial, std::uint32_t requestId, const std::vector<protocol::AppEntry>& apps);
    void iconArrived(const QString& serial, std::uint32_t requestId, const QString& package, const QByteArray& png);
    void requestFailed(const QString& serial, std::uint32_t requestId, protocol::ErrorCode code,
                       const QString& message);
    // The phone refused to start an app. The apps page shows it: a launch that does nothing is
    // worse than one that says why, especially when the fix is one menu entry away.
    void launchRefused(const QString& serial, protocol::ErrorCode code, const QString& message);
    void availabilityChanged(const QString& serial);
    void actionFinished(quint64 id, const QString& serial, const QString& package, bool ok, const QString& reason);
    void installUpdated(const QVariantMap& job);

    [[nodiscard]] static std::optional<std::filesystem::path> iconFile(const std::filesystem::path& directory,
                                                                       const QString& package,
                                                                       std::uint64_t versionCode);

signals:
    void openedChanged();
    void stateChanged();
    void countsChanged();
    void queryChanged();
    void filterChanged();
    void currentChanged();
    void selectionChanged();
    void workChanged();
    void reported(const QString& text, const QString& tone);
    void pinnedChanged();
    void profileChanged();

private:
    struct Running {
        PackageAction action = PackageAction::ForceStop;
        QString package;
        QString label;
    };

    struct Batch {
        PackageAction action = PackageAction::ForceStop;
        int total = 0;
        int succeeded = 0;
        int failed = 0;
        QString label;
        QString failedLabel;
        QString reason;
    };

    // A start that is waiting for the app to be switched on first, remembered by package so the
    // batch machinery stays untouched.
    struct PendingLaunch {
        bool independent = false;
        bool tablet = false;
    };

    void refresh();
    void relist();
    void pumpIcons();
    // The favourites' icons go to the front of the queue: they are on screen the moment the page
    // opens, and each one costs a whole apk pulled over the link.
    void queueFavourites();
    // The list this computer saw last time, kept per phone so the page has something to show before
    // the phone answers. Replaced by whatever the phone says.
    void loadCache();
    void saveCache() const;
    [[nodiscard]] std::filesystem::path cacheFile() const;
    void remember(const Running& running);
    [[nodiscard]] static std::pair<QString, QString> summary(const Batch& batch);
    [[nodiscard]] std::uint32_t nextRequest() noexcept;
    [[nodiscard]] std::optional<QString> cachedIcon(const AppItem& app) const;
    [[nodiscard]] std::optional<QString> store(const AppItem& app, const QByteArray& png) const;
    void loadProfiles();
    void saveProfiles() const;
    [[nodiscard]] std::filesystem::path profileFile() const;

    static inline AppCatalog* s_instance = nullptr;

    std::filesystem::path m_iconDirectory;
    std::filesystem::path m_profileFile;
    Source m_source;
    AppListModel m_model;
    QString m_serial;
    AppAvailability m_availability;
    QString m_query;
    int m_filter = 0;
    std::uint32_t m_lastRequest = 0;
    std::uint32_t m_listRequest = 0;
    bool m_wantList = false;
    bool m_listFailed = false;
    bool m_stale = false;
    std::deque<QString> m_iconQueue;
    // Packages the viewport asked for first; drained before m_iconQueue.
    QStringList m_viewport;
    QThreadPool m_iconPool;
    // Packages an icon is being resolved for right now.
    std::set<QString> m_iconResolving;
    // Packages whose icon could not be resolved: they keep the first-letter fallback and are never
    // pulled again until the list is reloaded.
    std::set<QString> m_iconFailed;
    std::map<std::uint32_t, QString> m_iconRequests;
    std::map<QString, int> m_retries;
    Actions m_actions;
    QString m_current;
    bool m_selecting = false;
    std::map<quint64, Running> m_running;
    std::optional<Batch> m_batch;
    std::map<quint64, QString> m_installs;
    QVariantMap m_installing;
    std::map<QString, std::map<QString, AppItem>> m_turnedOff;
    // Starts that wait for their app to be switched on; only fired when the enable worked.
    std::map<QString, PendingLaunch> m_pendingLaunches;
    // Launch settings per package; they belong to this computer, not to the phone.
    std::map<QString, AppProfile> m_profiles;
};

}
