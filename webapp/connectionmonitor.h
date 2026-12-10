//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#pragma once

#include "database.h"

#include <QTimer>
#include <QUrl>
#include <optional>

class WebCommunication;
class ApplicationSettings;
class Logger;

// A helyi adatbázist és a távoli HTTPS-szervert rendszeresen, üzleti művelet nélkül ellenőrzi.
// A DatabaseManager és a WebCommunication eredményét a főablaknak és a tálcaikonnak jelzi.
class ConnectionMonitor : public QObject {
    Q_OBJECT

public:
    ConnectionMonitor(DatabaseManager &database, WebCommunication &web, ApplicationSettings &settings, Logger &logger);
    void start();
    void stop();
    void setManualBusy(bool busy);
    void refreshDatabase();

signals:
    void databaseAvailabilityChanged(bool available);
    void serverAvailabilityChanged(bool available);
    void databaseChecked(DatabaseManager::Status status, const UiMessage &details);
    void serverChecked(bool ok);
    void serverUnavailable(const UiMessage &details);
    void probeBusyChanged(bool busy);
    void webSettingsRead(bool enabled, const QString &address);

private:
    struct Availability {
        std::optional<bool> known;
        bool initialFailure = false;
        bool update(bool available);
    };
    void reportDatabaseAvailability(DatabaseManager::Status status);
    void check();
    DatabaseManager::Status checkDatabase(UiMessage &details);

    DatabaseManager &database;
    WebCommunication &web;
    ApplicationSettings &settings;
    Logger &logger;
    Availability databaseAvailability;
    Availability serverAvailability;
    QTimer timer;
    QUrl lastServer;
    bool manualBusy = false;
    bool probeBusy = false;
};
