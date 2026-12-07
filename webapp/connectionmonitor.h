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
    void databaseChecked(DatabaseManager::Status status, const UiMessage &details);
    void serverChecked(bool ok);
    void serverUnavailable(const UiMessage &details);
    void probeBusyChanged(bool busy);
    void webSettingsRead(bool enabled, const QString &address);

private:
    void check();
    DatabaseManager::Status checkDatabase(UiMessage &details);

    DatabaseManager &database;
    WebCommunication &web;
    ApplicationSettings &settings;
    Logger &logger;
    std::optional<bool> lastServerProbeOk;
    QTimer timer;
    QUrl lastServer;
    bool manualBusy = false;
    bool probeBusy = false;
};
