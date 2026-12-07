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
#include <QDir>
#include <QSettings>
#include <QSqlError>
#include <QStandardPaths>
#include <QUrl>
#include <QVariant>

namespace {

const auto cardsIntervalKey = QStringLiteral("TimerPCStatusSync");
const auto salesIntervalKey = QStringLiteral("TimerPCOnlineSync");
const auto mailIntervalKey = QStringLiteral("TimerSendMailCheck");
const auto lastUserKey = QStringLiteral("SignIn/LastUserName");
const auto logLevelKey = QStringLiteral("LogLevel");

QString localSettingsDirectory()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
}

int readPositiveInterval(const QSettings &settings, const QString &key, int fallback)
{
    bool valid = false;
    const int seconds = settings.value(key, fallback).toInt(&valid);
    return valid && seconds > 0 ? seconds : fallback;
}

} // namespace

ApplicationSettings::ApplicationSettings(DatabaseManager &database, Logger &logger, const UserManager &users)
    : database(database), logger(logger), users(users)
{
}

// A felhasználó helyi webapp.ini fájljából még az első indítási naplósor előtt olvasunk.
// Hiányzó vagy hibás értéknél a WebSync DEBUG alapértéke érvényes.
void ApplicationSettings::loadLogLevel(Logger &logger)
{
    const auto directory = localSettingsDirectory();
    if (!directory.isEmpty()) {
        QSettings settings(QDir(directory).filePath(QStringLiteral("webapp.ini")), QSettings::IniFormat);
        bool valid = false;
        const int value = settings.value(logLevelKey, int(Logger::Level::Debug)).toInt(&valid);
        if (settings.status() == QSettings::NoError && valid &&
            value >= int(Logger::Level::None) && value <= int(Logger::Level::Debug)) {
            logger.setLevel(static_cast<Logger::Level>(value));
            return;
        }
    }
    logger.setLevel(Logger::Level::Debug);
    logger.write(Logger::Level::Warning, "ApplicationSettings", QStringLiteral("Invalid or unavailable log level; using DEBUG."));
}

// A Mentés gomb és a szabályos leállítás a Logger aktuális szintjét menti.
bool ApplicationSettings::saveLogLevel() const
{
    const auto directory = localSettingsDirectory();
    if (!directory.isEmpty() && QDir().mkpath(directory)) {
        QSettings settings(QDir(directory).filePath(QStringLiteral("webapp.ini")), QSettings::IniFormat);
        settings.setValue(logLevelKey, int(logger.level()));
        settings.sync();
        if (settings.status() == QSettings::NoError)
            return true;
    }
    logger.write(Logger::Level::Error, "ApplicationSettings", QStringLiteral("Could not save log level to webapp.ini."));
    return false;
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
        logger.write(inserted ? Logger::Level::Info : Logger::Level::Error, "ApplicationSettings",
                     inserted ? QStringLiteral("Created WEBAPP_ShowWindowOnStart with default value 1.")
                              : QStringLiteral("Could not create WEBAPP_ShowWindowOnStart. Showing the window."));
    } else {
        logger.write(Logger::Level::Warning, "ApplicationSettings", lookup == Lookup::Failed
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
    logger.write(saved ? Logger::Level::Info : Logger::Level::Error, "ApplicationSettings", saved ? QStringLiteral("Saved WEBAPP_ShowWindowOnStart.")
                                                 : QStringLiteral("Could not save WEBAPP_ShowWindowOnStart."));
    return saved;
}

// Az időzítések a WebApp saját INI-fájljában a WebSync kulcsait és másodpercben megadott alapértékeit követik.
void ApplicationSettings::loadSyncIntervals()
{
    const auto directory = localSettingsDirectory();
    if (directory.isEmpty()) {
        logger.write(Logger::Level::Warning, "ApplicationSettings", QStringLiteral("Local settings directory unavailable; using default synchronization intervals."));
        return;
    }

    QSettings settings(QDir(directory).filePath(QStringLiteral("webapp.ini")), QSettings::IniFormat);
    const SyncIntervals defaults;
    const SyncIntervals loaded{readPositiveInterval(settings, cardsIntervalKey, defaults.cards),
                               readPositiveInterval(settings, salesIntervalKey, defaults.sales),
                               readPositiveInterval(settings, mailIntervalKey, defaults.mail)};
    if (settings.status() == QSettings::NoError)
        currentSyncIntervals = loaded;
    else
        logger.write(Logger::Level::Warning, "ApplicationSettings", QStringLiteral("Could not read synchronization intervals; using defaults."));
}

const ApplicationSettings::SyncIntervals &ApplicationSettings::syncIntervals() const
{
    return currentSyncIntervals;
}

// Csak jogosult szerkesztésből és pozitív másodpercértékekből fogadunk el változást.
void ApplicationSettings::setSyncIntervals(const SyncIntervals &intervals)
{
    if (users.has(UserManager::Group::Administrator) &&
        intervals.cards > 0 && intervals.sales > 0 && intervals.mail > 0)
        currentSyncIntervals = intervals;
}

// Kilépéskor a korábban elfogadott értékeket írjuk ki akkor is, ha az adminisztrátor időközben kijelentkezett.
bool ApplicationSettings::saveSyncIntervals() const
{
    const auto directory = localSettingsDirectory();
    if (directory.isEmpty() || !QDir().mkpath(directory)) {
        logger.write(Logger::Level::Error, "ApplicationSettings", QStringLiteral("Could not prepare the local directory for webapp.ini."));
        return false;
    }

    QSettings settings(QDir(directory).filePath(QStringLiteral("webapp.ini")), QSettings::IniFormat);
    settings.setValue(cardsIntervalKey, currentSyncIntervals.cards);
    settings.setValue(salesIntervalKey, currentSyncIntervals.sales);
    settings.setValue(mailIntervalKey, currentSyncIntervals.mail);
    settings.sync();
    if (settings.status() == QSettings::NoError)
        return true;
    logger.write(Logger::Level::Error, "ApplicationSettings", QStringLiteral("Could not save synchronization intervals to webapp.ini."));
    return false;
}

// Az elmentett név csak a bejelentkezési mező kezdőértéke.
QString ApplicationSettings::lastSignedInUser() const
{
    const auto directory = localSettingsDirectory();
    if (directory.isEmpty())
        return {};
    QSettings settings(QDir(directory).filePath(QStringLiteral("webapp.ini")), QSettings::IniFormat);
    const auto name = settings.value(lastUserKey).toString();
    if (settings.status() == QSettings::NoError)
        return name;
    logger.write(Logger::Level::Warning, "ApplicationSettings", QStringLiteral("Could not read the last signed-in user from webapp.ini."));
    return {};
}

// Sikeres hitelesítés után csak a munkamenet felhasználónevét menti el.
void ApplicationSettings::rememberSignedInUser() const
{
    if (!users.isLoggedIn())
        return;
    const auto directory = localSettingsDirectory();
    if (directory.isEmpty() || !QDir().mkpath(directory)) {
        logger.write(Logger::Level::Error, "ApplicationSettings", QStringLiteral("Could not prepare the local directory for webapp.ini."));
        return;
    }

    QSettings settings(QDir(directory).filePath(QStringLiteral("webapp.ini")), QSettings::IniFormat);
    settings.setValue(lastUserKey, users.userName());
    settings.sync();
    if (settings.status() != QSettings::NoError)
        logger.write(Logger::Level::Error, "ApplicationSettings", QStringLiteral("Could not save the last signed-in user to webapp.ini."));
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
        logger.write(Logger::Level::Warning, "ApplicationSettings", QStringLiteral("Could not read web connection settings."));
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
