#pragma once

#include "JsonFile.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariant>
#include <QWindow>
#include <QtQml/qqmlregistration.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

class QJSEngine;
class QQmlEngine;

namespace gs::app {

[[nodiscard]] std::filesystem::path dataDirectory();

// Where a window's remembered place is stored. Mirror windows and an app's own window are both
// "another window of a phone", so they share one map; the hub and the assistant keep fields of
// their own, so an old settings file keeps meaning the same thing.
enum class PlacementSlot : std::uint8_t { Hub, Assistant, Remembered };

struct PlacementTarget {
    PlacementSlot slot = PlacementSlot::Hub;
    std::string key;
};

[[nodiscard]] PlacementTarget placementTargetOf(QStringView which);
// The place of one app's own window: the same app on the same phone comes back where it was left,
// and two phones, or the phone-sized and the tablet-sized display of one app, keep their own.
[[nodiscard]] QString appPlacementKey(const QString& serial, const QString& package, bool tablet);

class AppSettings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY appearanceChanged FINAL)
    Q_PROPERTY(QString accent READ accent WRITE setAccent NOTIFY appearanceChanged FINAL)
    Q_PROPERTY(QString palette READ palette WRITE setPalette NOTIFY appearanceChanged FINAL)
    Q_PROPERTY(bool reducedMotion READ reducedMotion NOTIFY appearanceChanged FINAL)
    Q_PROPERTY(bool reducedTransparency READ reducedTransparency NOTIFY appearanceChanged FINAL)
    Q_PROPERTY(bool systemReducedMotion READ systemReducedMotion NOTIFY appearanceChanged FINAL)
    Q_PROPERTY(bool systemReducedTransparency READ systemReducedTransparency NOTIFY appearanceChanged FINAL)
    Q_PROPERTY(QVariantMap values READ values NOTIFY valuesChanged FINAL)
    Q_PROPERTY(QVariantMap overrides READ overrides NOTIFY devicesChanged FINAL)
    Q_PROPERTY(bool wirelessCollapsed READ wirelessCollapsed WRITE setWirelessCollapsed NOTIFY wirelessChanged FINAL)
    Q_PROPERTY(QVariantList recentConnections READ recentConnections NOTIFY wirelessChanged FINAL)
    Q_PROPERTY(bool otherVideoExpanded READ otherVideoExpanded WRITE setOtherVideoExpanded NOTIFY otherVideoChanged FINAL)
    Q_PROPERTY(bool mirrorToolbarHintShown READ mirrorToolbarHintShown NOTIFY hintsChanged FINAL)
    Q_PROPERTY(bool setupGuideShown READ setupGuideShown NOTIFY hintsChanged FINAL)
    Q_PROPERTY(bool toursQuiet READ toursQuiet WRITE setToursQuiet NOTIFY toursQuietChanged FINAL)
    Q_PROPERTY(int sponsorMilestone READ sponsorMilestone NOTIFY hintsChanged FINAL)

public:
    explicit AppSettings(const std::filesystem::path& directory, QObject* parent = nullptr);
    ~AppSettings() override;

    static AppSettings* create(QQmlEngine* qmlEngine, QJSEngine* jsEngine);
    [[nodiscard]] static AppSettings* instance() noexcept { return s_instance; }

    [[nodiscard]] QString theme() const;
    void setTheme(const QString& theme);
    [[nodiscard]] QString accent() const;
    void setAccent(const QString& accent);
    [[nodiscard]] QString palette() const;
    void setPalette(const QString& palette);
    [[nodiscard]] bool reducedMotion() const;
    [[nodiscard]] bool reducedTransparency() const;
    [[nodiscard]] bool systemReducedMotion() const { return m_systemReducedMotion; }
    [[nodiscard]] bool systemReducedTransparency() const { return m_systemReducedTransparency; }
    void refreshSystem();

    [[nodiscard]] QVariantMap values() const;
    Q_INVOKABLE bool setValue(const QString& path, const QVariant& value);
    [[nodiscard]] QVariantMap overrides() const;
    Q_INVOKABLE bool setDeviceValue(const QString& id, const QString& path, const QVariant& value);
    Q_INVOKABLE void resetDeviceValue(const QString& id, const QString& path);

    Q_INVOKABLE bool placeWindow(QWindow* window, const QString& which = QStringLiteral("hub"));
    // Whether that window has a remembered place at all, so a caller can tell "restored" from
    // "centred because nothing was saved yet" and only arrange a fresh window.
    [[nodiscard]] bool rememberedWindow(const QString& which) const;
    // Writes down where that window is right now. Called when a window closes, because the debounce
    // that follows every move may not have fired yet and the window is about to be destroyed.
    void rememberNow(const QString& which);

    [[nodiscard]] settings::DeviceSettings device(const std::string& id) const;
    [[nodiscard]] const std::map<std::string, settings::DeviceSettings, std::less<>>& devices() const;
    bool setDevice(const std::string& id, const settings::DeviceSettings& device);
    [[nodiscard]] settings::Settings effective(const std::string& id) const;

    [[nodiscard]] bool wirelessCollapsed() const;
    void setWirelessCollapsed(bool collapsed);
    [[nodiscard]] QVariantList recentConnections() const;
    Q_INVOKABLE void forgetConnection(const QString& address);
    void rememberConnection(const QString& address);
    void nameConnection(const QString& address, const QString& name);
    [[nodiscard]] bool otherVideoExpanded() const;
    void setOtherVideoExpanded(bool expanded);

    [[nodiscard]] const std::map<std::string, std::string, std::less<>>& shortcuts() const;
    void setShortcuts(const std::map<std::string, std::string, std::less<>>& shortcuts);
    [[nodiscard]] const std::vector<std::string>& recentCommands() const;
    void setRecentCommands(const std::vector<std::string>& ids);
    [[nodiscard]] const settings::ExtensionStates& extensions() const;
    void setExtensions(const settings::ExtensionStates& extensions);
    [[nodiscard]] bool mcpEnabled() const;
    [[nodiscard]] const std::vector<std::string>& mcpClients() const;
    void setMcpClients(const std::vector<std::string>& clients);

    [[nodiscard]] bool mirrorToolbarHintShown() const;
    Q_INVOKABLE void markMirrorToolbarHintShown();
    [[nodiscard]] bool setupGuideShown() const;
    Q_INVOKABLE void markSetupGuideShown();
    [[nodiscard]] QStringList toursSeen() const;
    Q_INVOKABLE bool tourSeen(const QString& key) const;
    Q_INVOKABLE void markTourSeen(const QString& key);
    Q_INVOKABLE void resetTour(const QString& key);
    Q_INVOKABLE void resetTours();
    [[nodiscard]] bool toursQuiet() const noexcept { return m_toursQuiet; }
    void setToursQuiet(bool quiet);
    [[nodiscard]] QString acknowledgedCrash() const;
    void acknowledgeCrash(const QString& name);
    [[nodiscard]] int launches() const;
    void countLaunch();
    [[nodiscard]] int sponsorMilestone() const;
    Q_INVOKABLE void markSponsorAsked(int milestone);
    [[nodiscard]] QString lastVersion() const;
    void setLastVersion(const QString& version);
    [[nodiscard]] bool settingsFileExisted() const noexcept { return m_settingsExisted; }
    void flush();

    [[nodiscard]] QString language() const;
    [[nodiscard]] QString interfaceLanguage() const;
    [[nodiscard]] const QStringList& languagePacks() const noexcept { return m_languagePacks; }
    void setLanguagePacks(const QStringList& languages);

signals:
    void appearanceChanged();
    void languageChanged();
    void valuesChanged();
    void devicesChanged();
    void wirelessChanged();
    void otherVideoChanged();
    void hintsChanged();
    void toursChanged();
    void toursQuietChanged();
    void saveBusy();
    void mcpClientsChanged();

private:
    void changeAppearance(const settings::Appearance& appearance);
    void change(const settings::Settings& next);
    void capture(const QString& which);
    void writePlacement(const QString& which, QWindow& window);
    void reportBusy();
    [[nodiscard]] bool offersLanguage(const std::string& language) const;

    struct Placed {
        QPointer<QWindow> window;
        QTimer* settle = nullptr;
    };

    static inline AppSettings* s_instance = nullptr;

    bool m_settingsExisted = false;
    JsonFile<settings::Settings> m_file;
    JsonFile<settings::Devices> m_devices;
    std::map<QString, Placed> m_placed;
    bool m_systemReducedMotion = false;
    bool m_systemReducedTransparency = false;
    bool m_toursQuiet = false;
    std::optional<std::chrono::steady_clock::time_point> m_busyShown;
    QStringList m_languagePacks;
};

}
