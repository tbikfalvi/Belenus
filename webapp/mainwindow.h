//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#pragma once

#include "database.h"

#include <QByteArray>
#include <QDateTime>
#include <QDialog>
#include <QCoreApplication>
#include <QTimer>

#include <memory>
#include <optional>

class QEvent;
class QCloseEvent;
class QHideEvent;
class QLabel;
class ApplicationSettings;
class ConnectionMonitor;
class LanguageManager;
class LicenceManager;
class Logger;
class UserManager;
struct Licence;
namespace Ui { class WebAppWindow; }

// A Designer-felület vezérlőit a LicenceManager műveleteihez és jelzéseihez köti.
// A főablak kezeli a nyelvváltás utáni megjelenítést, a geometriát és az ablak életciklusát.
class MainWindow : public QDialog {
    Q_OBJECT

public:
    MainWindow(LicenceManager &licences, Logger &logger, LanguageManager &languages,
               ApplicationSettings &settings, ConnectionMonitor &monitor, UserManager &users, bool showAtStartup);
    ~MainWindow() override;
    void setTrayAvailable(bool available);
    void bringToFront();
    void quitApplication();
    bool saveWebServerAddress();
    void restoreWindowGeometry(const QByteArray &saved, Logger &logger);
    QByteArray windowGeometryForSave() const;

signals:
    void languageChanged();
    void settingsSaved();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void reject() override;

private:
    enum class ServerStatus { Unchecked, Connecting, Connected, Failed, NotStarted };

    void retranslateWindow();
    void fitRestoredGeometryToScreens();
    void syncLanguageSelection();
    void authenticate();
    void refreshUserNames();
    void applyPermissions();
    void readWebSettings(bool enabled, const QString &address);
    void editWebServerAddress(const QString &address);
    void renderSession();
    void updateWindowTitle();
    static void showConnection(QLabel *light, QLabel *status, const char *icon, const QString &message);
    void showDatabaseResult(DatabaseManager::Status status, const UiMessage &details);
    void renderDatabaseStatus();
    void showServerResult(bool ok);
    void renderServerStatus();
    void setNetworkBusy(bool busy);
    void showOnlineMessage(const UiMessage &message);
    void resetLocalLicence();
    void renderLicenceCheckSchedule();
    void renderNextLicenceCounterRead();
    void showLocalLicence(const Licence &licence);
    static QString localLicenceStatus(const QString &status);

    std::unique_ptr<Ui::WebAppWindow> ui;
    LanguageManager &languages;
    UserManager &users;
    QTimer inactivityTimer;
    ApplicationSettings &settings;
    QString logError;
    QDialog *sessionLog = nullptr;
    std::optional<DatabaseManager::Status> databaseStatus;
    UiMessage databaseDetails;
    ServerStatus serverStatus = ServerStatus::Unchecked;
    UiMessage serverDetails;
    UiMessage localMessage;
    UiMessage onlineMessage;
    quint64 localLicenceId = 0;
    std::optional<qint64> licenceCheckMinutes;
    QDateTime nextLicenceCounterRead;
    bool licenceCheckRequired = false;
    bool manualNetworkBusy = false;
    bool backgroundNetworkBusy = false;
    bool serverAddressChanged = false;
    QByteArray lastWindowGeometry;
    bool trayAvailable = false;
    bool confirmingQuit = false;
    bool quitting = false;
};
