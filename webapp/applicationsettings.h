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
    struct WebConnectionSettings {
        bool communicationEnabled = true;
        QString serverAddress = QStringLiteral("0.0.0.0");
    };

    ApplicationSettings(DatabaseManager &database, Logger &logger, const UserManager &users);
    bool loadShowWindow();
    bool saveShowWindow(bool show);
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
    WebConnectionSettings currentWebSettings;
};
