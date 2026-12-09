//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#pragma once

#include "database.h"
#include "webcommunication.h"

#include <QObject>
#include <QDateTime>
#include <QSet>
#include <QTimer>

class FileManager;
class Logger;
class UserManager;
class ApplicationSettings;

// Az éles helyi licencrekordból betöltött adatok. A kódokat az online kérés használja.
struct Licence {
    QString serial;
    QString clientCode;
    QString serverCode;
    QString status;
    QString checkedAt;
    quint64 id = 0;
};

// A helyi licencolvasást és a WebSync szerinti online ellenőrzést vezérli.
// Az SQL-t a DatabaseManager, a HTTPS-kéréseket a WebCommunication hajtja végre.
class LicenceManager : public QObject {
    Q_OBJECT

public:
    enum class Notice { AutomaticSuccess, AutomaticFailure, ManualSuccess, ManualFailure,
                        ReactivationSuccess, ReactivationFailure, Invalid };
    LicenceManager(DatabaseManager &database, WebCommunication &web, FileManager &files, Logger &logger,
                   const UserManager &users, const ApplicationSettings &settings);
    void startCounterMonitoring();
    void stopCounterMonitoring();

public slots:
    void refreshLocalLicence();
    void checkServer();
    void checkOnline();
    void reactivateCurrentLicence();
    void refreshLicenceCheckCounter();

signals:
    void notificationRequested(LicenceManager::Notice notice);
    void databaseStatusChanged(DatabaseManager::Status status, const UiMessage &details);
    void localLicenceRead(const Licence &licence);
    void localLicenceReadFailed(const UiMessage &message);
    void serverAddressChanged(const QString &address);
    void serverCheckNotStarted(const UiMessage &message);
    void serverTokenResult(bool ok);
    // A főablak tiltja a kézi gombokat, a kapcsolatfigyelő halasztja a saját HTTPS-próbáját.
    void networkBusyChanged(bool busy);
    void onlineStarted();
    void reactivationStarted();
    void onlineFinished(const UiMessage &message);
    void licenceCounterChanged(qint64 minutes, bool checkRequired, bool available);
    void nextLicenceCounterReadChanged(const QDateTime &when);

private:
    UiMessage openDatabase();
    enum class LicenceSelection { Latest, Live };
    UiMessage readLicence(Licence &licence, LicenceSelection selection);
    UiMessage loadLocalLicence(Licence &licence, LicenceSelection selection);
    UiMessage loadServer(QUrl &server);

    enum class Trigger { Manual, Automatic, Reactivation };
    enum class Outcome { Valid, Failed };
    struct OnlineResult {
        Outcome outcome;
        UiMessage message;
        QString serverCode = {};
        QString failureKey = {};
    };

    void startOnline(Trigger trigger);
    void requestLicenceToken(const QUrl &server, const Licence &licence, Trigger trigger);
    void sendLicenceRequest(const QUrl &server, const Licence &licence, const QString &token, Trigger trigger);
    OnlineResult processResponse(const WebCommunication::Response &response, Trigger trigger);
    void finishOnline(const UiMessage &message, Trigger trigger, bool success, const QString &failureKey = {});
    void completeOnline(const Licence &licence, const OnlineResult &result, Trigger trigger);
    bool applyOnlineResult(const Licence &licence, const OnlineResult &result, Trigger trigger);
    bool resetCounter(const QString &source, const QString &target);
    void logMissingLicenceResponse();
    void saveLicenceResponse(const QByteArray &body);
    void readLicenceCheckCounter(bool allowOnline);
    void scheduleLicenceCounterRead(int delayMs);
    void setNextLicenceCounterRead(const QDateTime &when);
    void retryLicenceCheckCounter(const QString &reason);

    DatabaseManager &database;
    WebCommunication &web;
    FileManager &files;
    Logger &logger;
    const UserManager &users;
    const ApplicationSettings &settings;
    QTimer licenceCounterTimer;
    QDateTime nextLicenceCounterRead;
    bool onlineBusy = false;
    QSet<QString> reportedAutomaticFailures;
    quint64 observedLicenceId = 0;
    bool observedLicenceInvalid = false;
    bool invalidDuringOperation = false;
    bool counterWasDue = false;
    bool serverProbeBusy = false;
};
