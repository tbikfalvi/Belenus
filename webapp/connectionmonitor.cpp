//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#include "connectionmonitor.h"

#include "applicationsettings.h"
#include "logger.h"
#include "webcommunication.h"

#include <QVariant>

namespace {
constexpr int checkIntervalMs = 10000;
}

// Az első siker a kiindulópont. A kezdeti hibát a második sikertelen próba erősíti meg.
bool ConnectionMonitor::Availability::update(bool available)
{
    if (!known.has_value()) {
        if (available) {
            known = true;
            return false;
        }
        if (!initialFailure) {
            initialFailure = true;
            return false;
        }
    } else if (*known == available) {
        return false;
    }
    known = available;
    return true;
}

// A műszaki próba és a felület jelzése mellett csak a megerősített változást küldjük a tálcára.
void ConnectionMonitor::reportDatabaseAvailability(DatabaseManager::Status status)
{
    const bool available = status == DatabaseManager::Status::Connected;
    if (!databaseAvailability.update(available))
        return;
    logger.write(available ? Logger::Level::Info : Logger::Level::Warning, "ConnectionMonitor",
                 available ? QStringLiteral("Database connection restored.") : QStringLiteral("Database connection lost."));
    emit databaseAvailabilityChanged(available);
}

ConnectionMonitor::ConnectionMonitor(DatabaseManager &database, WebCommunication &web,
                                     ApplicationSettings &settings, Logger &logger)
    : database(database), web(web), settings(settings), logger(logger)
{
    timer.setInterval(checkIntervalMs);
    connect(&timer, &QTimer::timeout, this, &ConnectionMonitor::check);
}

// Az első próbát az eseményciklus elejére ütemezi, majd az időzítő ismétli.
void ConnectionMonitor::start()
{
    logger.write(Logger::Level::Debug, "ConnectionMonitor",
                 QStringLiteral("Connection monitor started; interval=%1 ms.").arg(timer.interval()));
    timer.start();
    QTimer::singleShot(0, this, &ConnectionMonitor::check);
}

// Az új ciklusokat leállítja. A függő hálózati kérések megszakítását a WebCommunication végzi.
void ConnectionMonitor::stop()
{
    timer.stop();
}

// A licencmodul kézi művelete alatt csak az időzített HTTPS-próba szünetel.
void ConnectionMonitor::setManualBusy(bool busy)
{
    manualBusy = busy;
}

// Kézi adatbázispróba a licencadatok megnyitása nélkül.
void ConnectionMonitor::refreshDatabase()
{
    UiMessage details;
    const auto status = checkDatabase(details);
    database.close();
    emit databaseChecked(status, details);
    reportDatabaseAvailability(status);
}

// A nyitott kapcsolat mellé tényleges SQL-választ is megkövetel.
DatabaseManager::Status ConnectionMonitor::checkDatabase(UiMessage &details)
{
    const auto status = database.open();
    if (status == DatabaseManager::Status::OpenFailed) {
        details = database.connectionError();
        return status;
    }
    if (status != DatabaseManager::Status::Connected)
        return status;

    auto query = database.executeSelect(QStringLiteral("SELECT 1"));
    if (query.isActive() && query.next() && query.value(0).toInt() == 1)
        return DatabaseManager::Status::Connected;
    details = UiMessage([] { return tr("The database connection check failed."); });
    return DatabaseManager::Status::OpenFailed;
}

// A MySQL-próba minden ciklusban lefut. A tokenkérés megvárja az előző HTTPS-művelet végét.
void ConnectionMonitor::check()
{
    if (!timer.isActive())
        return;

    UiMessage databaseDetails;
    const auto status = checkDatabase(databaseDetails);
    UiMessage serverDetails;
    if (status == DatabaseManager::Status::Connected && settings.refreshWebConnectionSettings()) {
        const auto &config = settings.webConnectionSettings();
        QUrl address;
        serverDetails = ApplicationSettings::parseServerAddress(config.serverAddress, address);
        lastServer = serverDetails.isEmpty() ? address : QUrl();
        emit webSettingsRead(config.communicationEnabled, config.serverAddress);
    }
    database.close();
    emit databaseChecked(status, databaseDetails);
    reportDatabaseAvailability(status);
    if (!settings.webConnectionSettings().communicationEnabled) {
        serverAvailability = {};
        emit serverUnavailable(ApplicationSettings::httpDisabledMessage());
        return;
    }
    if (manualBusy || probeBusy)
        return;

    // Ha az adatbázis kiesett, a legutóbb kiolvasott szervercímet még használhatjuk.
    if (lastServer.isEmpty()) {
        emit serverUnavailable(serverDetails);
        return;
    }
    // A visszahívás oldja fel a foglaltságot, így a következő időzített kérés sem torlódik fel.
    probeBusy = true;
    emit probeBusyChanged(true);
    web.requestToken(lastServer, this, [this](const WebCommunication::TokenResult &result) {
        probeBusy = false;
        if (!timer.isActive())
            return;
        if (settings.webConnectionSettings().communicationEnabled) {
            // A szándékos kikapcsolás külön állapot. Csak a tényleges próbákból jelzünk kiesést.
            if (serverAvailability.update(result.ok)) {
                logger.write(result.ok ? Logger::Level::Info : Logger::Level::Warning, "ConnectionMonitor",
                             result.ok ? QStringLiteral("Web server connection restored.")
                                       : QStringLiteral("Web server connection lost."));
                emit serverAvailabilityChanged(result.ok);
            }
            emit serverChecked(result.ok);
        }
        emit probeBusyChanged(false);
    });
}
