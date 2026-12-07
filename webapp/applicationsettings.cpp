//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#include "applicationsettings.h"

#include "database.h"
#include "logger.h"
#include "usermanager.h"

#include <QObject>
#include <QSqlError>
#include <QUrl>
#include <QVariant>

ApplicationSettings::ApplicationSettings(DatabaseManager &database, Logger &logger, const UserManager &users)
    : database(database), logger(logger), users(users)
{
}

// Csak talált rekordnál ad vissza értéket. Az üres találat és az SQL-hiba külön eredmény.
ApplicationSettings::Lookup ApplicationSettings::readShowWindow(QString &value)
{
    auto query = database.executeSelect(QStringLiteral(
        "SELECT value FROM settings WHERE identifier = 'WEBAPP_ShowWindowOnStart'"));
    if (!query.isActive())
        return Lookup::Failed;
    if (!query.next())
        return query.lastError().isValid() ? Lookup::Failed : Lookup::Missing;
    value = query.value(0).toString();
    return Lookup::Found;
}

// Csak a sikeres, üres SELECT után hozható létre az alapértelmezett rekord.
bool ApplicationSettings::loadShowWindow()
{
    QString value;
    const auto lookup = readShowWindow(value);
    bool show = true;
    if (lookup == Lookup::Found && (value == QStringLiteral("0") || value == QStringLiteral("1"))) {
        show = value == QStringLiteral("1");
    } else if (lookup == Lookup::Missing) {
        const bool inserted = database.executeNonQuery(QStringLiteral(
            "INSERT INTO settings (identifier, value) VALUES ('WEBAPP_ShowWindowOnStart', '1')"));
        logger.write(inserted ? "INFO" : "ERROR",
                     inserted ? QStringLiteral("Created WEBAPP_ShowWindowOnStart with default value 1.")
                              : QStringLiteral("Could not create WEBAPP_ShowWindowOnStart. Showing the window."));
    } else {
        logger.write("WARN", lookup == Lookup::Failed
                                 ? QStringLiteral("Could not read WEBAPP_ShowWindowOnStart. Showing the window.")
                                 : QStringLiteral("Invalid WEBAPP_ShowWindowOnStart. Showing the window."));
    }
    database.close();
    return show;
}

// Csak a meglévő rekordot módosítja. A visszaolvasás a változatlan értéket is elfogadja.
bool ApplicationSettings::saveShowWindow(bool show)
{
    if (!users.has(UserManager::Group::Administrator))
        return false;

    const auto desired = show ? QStringLiteral("1") : QStringLiteral("0");
    const bool updated = database.executeNonQuery(QStringLiteral(
        "UPDATE settings SET value = '%1' WHERE identifier = 'WEBAPP_ShowWindowOnStart'").arg(desired));
    QString value;
    const bool saved = updated && readShowWindow(value) == Lookup::Found && value == desired;
    database.close();
    logger.write(saved ? "INFO" : "ERROR", saved ? QStringLiteral("Saved WEBAPP_ShowWindowOnStart.")
                                                 : QStringLiteral("Could not save WEBAPP_ShowWindowOnStart."));
    return saved;
}

// Az induláskori kijelzéshez a WebSync alapértékeit és a settings tábla nyers értékeit használja.
bool ApplicationSettings::refreshWebConnectionSettings(bool startup)
{
    auto result = currentWebSettings;
    if (!startup)
        result.serverAddress.clear();
    bool read = false;
    {
        auto query = database.executeSelect(QStringLiteral(
            "SELECT identifier, value FROM settings WHERE identifier IN ('SYNC_Enabled', 'SERVER_Address')"));
        if (query.isActive()) {
            while (query.next()) {
                if (query.value(0).toString() == QStringLiteral("SYNC_Enabled"))
                    result.communicationEnabled = query.value(1).toBool();
                else if (query.value(0).toString() == QStringLiteral("SERVER_Address"))
                    result.serverAddress = query.value(1).toString();
            }
            read = !query.lastError().isValid();
        }
    }
    database.close();
    if (!read) {
        logger.write("WARN", QStringLiteral("Could not read web connection settings."));
        return false;
    }
    currentWebSettings = result;
    return true;
}

const ApplicationSettings::WebConnectionSettings &ApplicationSettings::webConnectionSettings() const
{
    return currentWebSettings;
}

// A WebSync kapcsolója kattintáskor, munkamenettől függetlenül, közvetlenül írja a meglévő rekordot.
bool ApplicationSettings::saveHttpCommunicationEnabled(bool enabled)
{
    const bool saved = database.executeNonQuery(QStringLiteral(
        "UPDATE settings SET value = '%1' WHERE identifier = 'SYNC_Enabled'").arg(enabled ? 1 : 0));
    database.close();
    if (saved)
        currentWebSettings.communicationEnabled = enabled;
    return saved;
}

// Ezt az írást a címszerkesztés, a Mentés gomb és a szabályos leállítás is használja.
bool ApplicationSettings::saveWebServerAddress(const QString &address)
{
    auto normalized = address;
    normalized.replace(QStringLiteral("\\\\"), QStringLiteral("/"));
    // A hexadecimális adatmező nem engedi, hogy a kézzel beírt cím SQL-szintaxissá váljon.
    const auto encoded = QString::fromLatin1(normalized.toUtf8().toHex());
    const bool saved = database.executeNonQuery(QStringLiteral(
        "UPDATE settings SET value = CONVERT(X'%1' USING utf8mb4) WHERE identifier = 'SERVER_Address'").arg(encoded));
    database.close();
    return saved;
}

UiMessage ApplicationSettings::httpDisabledMessage()
{
    return UiMessage([] { return QObject::tr("HTTP communication is disabled."); });
}

// A meglévő WebSync-beállításból a licenckéréssel azonos szabályok szerint képez HTTPS-alapcímet.
UiMessage ApplicationSettings::readServerAddress(DatabaseManager &database, QUrl &server)
{
    auto query = database.executeSelect(
        QStringLiteral("SELECT value FROM settings WHERE identifier = 'SERVER_Address'"));
    if (!query.isActive() || (!query.next() && query.lastError().isValid()))
        return UiMessage([error = query.lastError()] {
            return QObject::tr("Database error while reading the server address%1.")
                .arg(DatabaseManager::errorCodeSuffix(error));
        });

    // A régi HTTP-alapcímet HTTPS-re emeli. Hibás vagy hitelesítési adatot tartalmazó címet elutasít.
    return parseServerAddress(query.isValid() ? query.value(0).toString() : QString(), server);
}

UiMessage ApplicationSettings::parseServerAddress(const QString &address, QUrl &server)
{
    server = QUrl(address.trimmed(), QUrl::StrictMode);
    if (server.scheme() == QStringLiteral("http"))
        server.setScheme(QStringLiteral("https"));
    if (!server.isValid() || server.scheme() != QStringLiteral("https") || server.host().isEmpty() ||
        !server.userInfo().isEmpty() || server.hasQuery() || server.hasFragment())
        return UiMessage([] { return QObject::tr("Missing or invalid HTTPS server address (SERVER_Address)."); });
    return {};
}
