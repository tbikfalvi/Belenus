//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#pragma once

#include "uimessage.h"

class DatabaseManager;
class Logger;
class UserManager;
class QUrl;

// A WebApp indulási beállítását a meglévő settings táblában kezeli.
// A szervercímet is ebből a táblából adja át a licencmodulnak és a kapcsolatfigyelőnek.
class ApplicationSettings {
public:
    struct SyncIntervals {
        int cards = 2;
        int sales = 60;
        int mail = 11;
    };

    struct WebConnectionSettings {
        bool communicationEnabled = true;
        QString serverAddress = QStringLiteral("0.0.0.0");
    };

    ApplicationSettings(DatabaseManager &database, Logger &logger, const UserManager &users);
    bool loadShowWindow();
    bool saveShowWindow(bool show);
    static void loadLogLevel(Logger &logger);
    bool saveLogLevel() const;
    void loadSyncIntervals();
    const SyncIntervals &syncIntervals() const;
    void setSyncIntervals(const SyncIntervals &intervals);
    bool saveSyncIntervals() const;
    QString lastSignedInUser() const;
    void rememberSignedInUser() const;
    bool refreshWebConnectionSettings(bool startup = false);
    const WebConnectionSettings &webConnectionSettings() const;
    bool saveHttpCommunicationEnabled(bool enabled);
    bool saveWebServerAddress(const QString &address);
    static UiMessage httpDisabledMessage();
    static UiMessage parseServerAddress(const QString &address, QUrl &server);

    // A licencellenőrzés és a kapcsolatfigyelés ugyanazt a szerverbeállítást olvassa.
    static UiMessage readServerAddress(DatabaseManager &database, QUrl &server);

private:
    enum class Lookup { Found, Missing, Failed };
    Lookup readShowWindow(QString &value);

    DatabaseManager &database;
    Logger &logger;
    const UserManager &users;
    SyncIntervals currentSyncIntervals;
    WebConnectionSettings currentWebSettings;
};
