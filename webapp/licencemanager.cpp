//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#include "licencemanager.h"

#include "applicationsettings.h"
#include "filemanager.h"
#include "logger.h"
#include "usermanager.h"

#include <QDate>
#include <QSqlError>
#include <QTime>
#include <QUrlQuery>
#include <QVariant>

LicenceManager::LicenceManager(DatabaseManager &database, WebCommunication &web, FileManager &files, Logger &logger,
                               const UserManager &users, const ApplicationSettings &settings)
    : database(database), web(web), files(files), logger(logger), users(users), settings(settings)
{
    licenceCounterTimer.setSingleShot(true);
    connect(&licenceCounterTimer, &QTimer::timeout, this, [this] { readLicenceCheckCounter(true); });
}

// Az első olvasás az eseményciklus elején indul, a főablak láthatóságától függetlenül.
void LicenceManager::startCounterMonitoring()
{
    scheduleLicenceCounterRead(0);
}

void LicenceManager::stopCounterMonitoring()
{
    licenceCounterTimer.stop();
    setNextLicenceCounterRead({});
}

// Az első kézzel észlelt esedékesség is indítást kér. Tartós nullánál az időzítő próbálkozik újra.
void LicenceManager::refreshLicenceCheckCounter()
{
    if (users.has(UserManager::Group::KiwiAdministrator))
        readLicenceCheckCounter(!counterWasDue);
}

// A megjelenített időpontot ugyanannak az időzítőnek a hátralévő idejéből képezzük,
// amely a lekérdezést indítja. Ez az időközváltásra és az újrapróbálkozásra is érvényes.
void LicenceManager::scheduleLicenceCounterRead(int delayMs)
{
    licenceCounterTimer.start(delayMs);
    logger.write(Logger::Level::Debug, "LicenceManager",
                 QStringLiteral("Next licence counter read scheduled in %1 ms.").arg(delayMs));
    const auto now = QDateTime::currentDateTime();
    const int remaining = licenceCounterTimer.remainingTime();
    setNextLicenceCounterRead(remaining >= 0 ? now.addMSecs(remaining) : QDateTime());
}

void LicenceManager::setNextLicenceCounterRead(const QDateTime &when)
{
    if (nextLicenceCounterRead == when)
        return;
    nextLicenceCounterRead = when;
    emit nextLicenceCounterReadChanged(nextLicenceCounterRead);
}

void LicenceManager::readLicenceCheckCounter(bool allowOnline)
{
    // A lejárt egylövetű időzítő már nem jelöl következő lekérdezést.
    licenceCounterTimer.stop();
    setNextLicenceCounterRead({});
    if (database.open() != DatabaseManager::Status::Connected) {
        retryLicenceCheckCounter(QStringLiteral("Database connection unavailable"));
        return;
    }

    int counter = 0;
    QString error;
    {
        auto query = database.executeSelect(QStringLiteral(
            "SELECT value FROM settings WHERE identifier = 'LICENCE_CHECK_COUNTER'"));
        if (!query.isActive() || (!query.next() && query.lastError().isValid())) {
            error = QStringLiteral("SQL query failed%1").arg(DatabaseManager::errorCodeSuffix(query.lastError()));
        } else if (!query.isValid()) {
            error = QStringLiteral("Setting is missing");
        } else {
            bool valid = false;
            counter = query.value(0).toInt(&valid);
            if (!valid)
                error = QStringLiteral("Setting is not a valid integer");
        }
    }
    database.close();
    if (!error.isEmpty()) {
        retryLicenceCheckCounter(error);
        return;
    }

    // A Belenus kliens negyedóránként csökkenti a számlálót. A WebSync küszöbe
    // az esedékesség közelében az órás lekérdezést negyedórásra rövidíti.
    scheduleLicenceCounterRead(counter >= 5 ? 3600000 : 900000);
    logger.write(Logger::Level::Debug, "LicenceManager", QStringLiteral("Licence counter read: %1.").arg(counter));
    const bool required = counter <= 0;
    counterWasDue = required;
    emit licenceCounterChanged(required ? 0 : qint64(counter) * 15, required, true);

    // Az időzítő és az első kézi észlelés kezdeményezhet kérést.
    // A befejezés utáni visszaolvasás csak a kijelzést és az ütemezést frissíti.
    if (allowOnline && required) {
        logger.write(Logger::Level::Info, "LicenceManager", QStringLiteral("Licence counter is due."));
        startOnline(Trigger::Automatic);
    }
}

// Sikertelen beolvasás után egy perc múlva próbálkozunk újra, a régi értéket nem mutatjuk frissként.
void LicenceManager::retryLicenceCheckCounter(const QString &reason)
{
    logger.write(Logger::Level::Warning, "LicenceManager", QStringLiteral("Could not read LICENCE_CHECK_COUNTER: %1").arg(reason));
    scheduleLicenceCounterRead(60000);
    emit licenceCounterChanged(0, false, false);
}

// A modul minden művelet előtt ellenőrzi a kapcsolatot, és jelzi az eredményt a felületnek.
UiMessage LicenceManager::openDatabase()
{
    const auto status = database.open();
    UiMessage error;
    if (status == DatabaseManager::Status::DriverUnavailable)
        error = database.driverMessage();
    else if (status == DatabaseManager::Status::OpenFailed)
        error = database.connectionError();
    emit databaseStatusChanged(status, error);
    return error;
}

UiMessage LicenceManager::readLicence(Licence &licence, LicenceSelection selection)
{
    // A helyi kijelzés a WebSynchez hasonlóan a legnagyobb azonosítójú rekordot olvassa.
    // Az online ellenőrzés továbbra is csak éles licencet választhat.
    const bool liveOnly = selection == LicenceSelection::Live;
    QString sql = QStringLiteral("SELECT serial, Cod, Act, Type, lastValidated, licenceId FROM licences");
    if (liveOnly)
        sql += QStringLiteral(" WHERE licenceId > 1");
    sql += QStringLiteral(" ORDER BY licenceId DESC LIMIT 1");
    auto query = database.executeSelect(sql);
    const auto queryFailure = [this, &query] {
        const auto error = query.lastError();
        logger.write(Logger::Level::Error, "LicenceManager", QStringLiteral("Licence record read failed%1").arg(DatabaseManager::errorCodeSuffix(error)));
        return UiMessage([error] {
            return QObject::tr("Database error while reading the licence key%1.")
                .arg(DatabaseManager::errorCodeSuffix(error));
        });
    };
    if (!query.isActive())
        return queryFailure();
    if (!query.next()) {
        if (query.lastError().isValid())
            return queryFailure();
        logger.write(Logger::Level::Warning, "LicenceManager", QStringLiteral("No matching licence record found"));
        return UiMessage([liveOnly] {
            return liveOnly ? QObject::tr("No live licence record was found (licenceId > 1).")
                            : QObject::tr("No licence record was found.");
        });
    }

    // A WebSync tárolási rendjében a Cod a klienskód, az Act a szerverkód.
    licence = {query.value(0).toString(), query.value(1).toString(),
               query.value(2).toString(), query.value(3).toString(), query.value(4).toString(),
               query.value(5).toULongLong()};
    logger.write(licence.serial.trimmed().isEmpty() ? Logger::Level::Warning : Logger::Level::Info, "LicenceManager",
                   licence.serial.trimmed().isEmpty() ? QStringLiteral("Licence record read; serial is empty")
                                                      : QStringLiteral("Licence record read"));
    return {};
}

// A lekérdezések itt már lezárultak, mielőtt a hívó bontja az adatbázis-kapcsolatot.
UiMessage LicenceManager::loadLocalLicence(Licence &licence, LicenceSelection selection)
{
    const auto error = readLicence(licence, selection);
    if (error.isEmpty()) {
        // A kezdeti állapot alapérték. Egy már megfigyelt licenc érvénytelenné válását jelezzük.
        const bool invalid = licence.status == QStringLiteral("INVALID");
        const bool becameInvalid = licence.id > 1 && licence.id == observedLicenceId && invalid && !observedLicenceInvalid;
        observedLicenceId = licence.id;
        observedLicenceInvalid = invalid;
        emit localLicenceRead(licence);
        if (becameInvalid) {
            logger.write(Logger::Level::Warning, "LicenceManager", QStringLiteral("Licence became invalid."));
            if (onlineBusy)
                invalidDuringOperation = true;
            else
                emit notificationRequested(Notice::Invalid);
        }
    }
    return error;
}

// A konfigurált alapcímet beolvassa, és a beállítási mezőt is az eredményhez igazítja.
UiMessage LicenceManager::loadServer(QUrl &server)
{
    const auto error = ApplicationSettings::readServerAddress(database, server);
    emit serverAddressChanged(error.isEmpty() ? server.toDisplayString() : QString());
    return error;
}

// Induláskor, visszakapcsolódáskor és kézi frissítéskor csak a helyi rekordot olvassa.
void LicenceManager::refreshLocalLicence()
{
    Licence licence;
    auto error = openDatabase();
    if (error.isEmpty())
        error = loadLocalLicence(licence, LicenceSelection::Latest);
    database.close();
    if (!error.isEmpty())
        emit localLicenceReadFailed(error);
}

// A Státusz fül külön szerverpróbája a konfigurált címről próbál tokent kérni.
void LicenceManager::checkServer()
{
    if (!users.has(UserManager::Group::Operator) || onlineBusy || serverProbeBusy)
        return;
    if (!settings.webConnectionSettings().communicationEnabled) {
        emit serverCheckNotStarted(ApplicationSettings::httpDisabledMessage());
        return;
    }

    QUrl server;
    auto error = openDatabase();
    if (error.isEmpty())
        error = loadServer(server);
    database.close();
    if (!error.isEmpty()) {
        emit serverCheckNotStarted(error);
        return;
    }

    serverProbeBusy = true;
    emit networkBusyChanged(true);
    web.requestToken(server, this, [this](const WebCommunication::TokenResult &result) {
        if (settings.webConnectionSettings().communicationEnabled)
            emit serverTokenResult(result.ok);
        serverProbeBusy = false;
        emit networkBusyChanged(false);
    });
}

// A kézi jogosultság ellenőrzése után ugyanaz az üzleti folyamat fut, mint időzített indításkor.
void LicenceManager::checkOnline()
{
    if (users.has(UserManager::Group::KiwiAdministrator))
        startOnline(Trigger::Manual);
}

// Az érvénytelen állapotú éles rekord is újraaktiválható a WebSync jogosultsági szabályával.
void LicenceManager::reactivateCurrentLicence()
{
    if (users.has(UserManager::Group::KiwiAdministrator))
        startOnline(Trigger::Reactivation);
}

void LicenceManager::startOnline(Trigger trigger)
{
    if (onlineBusy || serverProbeBusy) {
        logger.write(Logger::Level::Debug, "LicenceManager", QStringLiteral("Online licence check deferred: network operation already running."));
        return;
    }
    const bool automatic = trigger == Trigger::Automatic;
    const bool reactivation = trigger == Trigger::Reactivation;
    if (trigger == Trigger::Manual && !settings.webConnectionSettings().communicationEnabled) {
        finishOnline(ApplicationSettings::httpDisabledMessage(), trigger, false, QStringLiteral("HTTP_DISABLED"));
        return;
    }

    onlineBusy = true;
    invalidDuringOperation = false;
    if (reactivation)
        emit reactivationStarted();
    else
        emit onlineStarted();
    const auto clientCode = reactivation ? QTime::currentTime().toString(QStringLiteral("hhmmss")) : QString();
    Licence licence;
    QUrl server;
    auto error = openDatabase();
    if (error.isEmpty()) {
        error = loadLocalLicence(licence, LicenceSelection::Live);
        if (!error.isEmpty())
            emit localLicenceReadFailed(error);
    }
    const bool eligible = !automatic || licence.status == QStringLiteral("VALIDATED")
                                    || licence.status == QStringLiteral("UNVALIDATED");
    const bool communicationEnabled = settings.webConnectionSettings().communicationEnabled;
    if (error.isEmpty() && eligible && communicationEnabled)
        error = loadServer(server);
    database.close();
    if (!error.isEmpty()) {
        logger.write(Logger::Level::Warning, "LicenceManager", QStringLiteral("Online licence check could not be prepared."));
        finishOnline(error, trigger, false, QStringLiteral("PREPARATION"));
        return;
    }
    if (!eligible) {
        logger.write(Logger::Level::Debug, "LicenceManager", QStringLiteral("Automatic licence check skipped: local licence state is ineligible."));
        finishOnline(UiMessage([] { return tr("The current licence status does not allow automatic validation."); }),
                     trigger, false, QStringLiteral("INELIGIBLE"));
        return;
    }
    if (!communicationEnabled) {
        // A WebSync automatikus ágában a tiltás ugyanazt a helyi hibakezelést váltja ki.
        logger.write(Logger::Level::Warning, "LicenceManager", QStringLiteral("Licence request blocked: HTTP communication is disabled."));
        if (!reactivation)
            logMissingLicenceResponse();
        completeOnline(licence, {Outcome::Failed, ApplicationSettings::httpDisabledMessage(), {}, QStringLiteral("HTTP_DISABLED")}, trigger);
        return;
    }
    if (reactivation)
        licence.clientCode = clientCode;
    logger.write(Logger::Level::Info, "LicenceManager",
                 reactivation ? QStringLiteral("Licence reactivation started.")
                              : (automatic ? QStringLiteral("Automatic online licence check started.")
                                           : QStringLiteral("Manual online licence check started.")));
    emit networkBusyChanged(true);
    requestLicenceToken(server, licence, trigger);
}

// 2. Friss tokent kér. Tokenhiba esetén nem küld licenckérést.
// Mindkét parancs ugyanazt a tokenkérést és a hozzá tartozó hibakezelést használja.
void LicenceManager::requestLicenceToken(const QUrl &server, const Licence &licence, Trigger trigger)
{
    web.requestToken(server, this, [this, server, licence, trigger](const WebCommunication::TokenResult &token) {
        // A már elindított tokenkérés után tiltott kommunikációval nem küldünk licenckérést.
        if (!settings.webConnectionSettings().communicationEnabled) {
            const auto message = ApplicationSettings::httpDisabledMessage();
            if (trigger != Trigger::Reactivation)
                logMissingLicenceResponse();
            emit serverCheckNotStarted(message);
            completeOnline(licence, {Outcome::Failed, message, {}, QStringLiteral("HTTP_DISABLED")}, trigger);
            return;
        }
        emit serverTokenResult(token.ok);
        if (!token.ok) {
            if (trigger != Trigger::Reactivation)
                logMissingLicenceResponse();
            completeOnline(licence, {Outcome::Failed, UiMessage([error = token.error] {
                return tr("Token request: %1").arg(error.text());
            }), {}, QStringLiteral("TOKEN")}, trigger);
            return;
        }
        sendLicenceRequest(server, licence, token.value, trigger);
    });
}

// A reaktiválás új klienskódot küld. A meglévő szerverkód csak az ellenőrzés paramétere.
void LicenceManager::sendLicenceRequest(const QUrl &server, const Licence &licence, const QString &token, Trigger trigger)
{
    const bool reactivation = trigger == Trigger::Reactivation;
    auto url = WebCommunication::endpoint(server, QStringLiteral("licence.php"));
    QUrlQuery query;
    const auto add = [&query](const QString &key, const QString &value) {
        query.addQueryItem(key, value.isEmpty() ? QStringLiteral("")
                                                : QString::fromLatin1(QUrl::toPercentEncoding(value)));
    };
    add(QStringLiteral("token"), token);
    add(QStringLiteral("Cmd"), reactivation ? QStringLiteral("LICENCE_REACTIVATE") : QStringLiteral("LICENCE_CHECK"));
    add(QStringLiteral("StudioId"), licence.serial);
    add(QStringLiteral("ClientCode"), licence.clientCode);
    if (!reactivation)
        add(QStringLiteral("ServerCode"), licence.serverCode);
    url.setQuery(query);
    // A HTTPS-válasz beérkezése indítja a feldolgozást, utána a folyamat ugyanebben a visszahívásban lezárul.
    web.get(url, this, [this, licence, trigger](const WebCommunication::Response &response) {
        completeOnline(licence, processResponse(response, trigger), trigger);
    });
}

// Új válasz hiányában a korábbi diagnosztikai fájl megmarad, és a napló jelzi, hogy régi.
void LicenceManager::logMissingLicenceResponse()
{
    logger.write(Logger::Level::Warning, "LicenceManager", QStringLiteral("No LICENCE_CHECK response received; any existing %1 is from a previous attempt")
                             .arg(files.applicationFilePath(QStringLiteral("licence-response.txt"))));
}

// A nyers választ külön diagnosztikai fájlba menti. A napló a mentés helyét és méretét rögzíti.
void LicenceManager::saveLicenceResponse(const QByteArray &body)
{
    const auto path = files.applicationFilePath(QStringLiteral("licence-response.txt"));
    QString error;
    if (!files.save(path, body, error)) {
        logger.write(Logger::Level::Error, "LicenceManager", QStringLiteral("Could not save LICENCE_CHECK response to %1; responseBytes=%2; error=%3")
                                  .arg(path).arg(body.size()).arg(error));
        return;
    }
    logger.write(Logger::Level::Info, "LicenceManager", QStringLiteral("Saved LICENCE_CHECK response to %1; responseBytes=%2")
                             .arg(path).arg(body.size()));
}

// A reaktiválás új szerverkódja a válaszból közvetlenül a mentéshez kerül.
// A nyers válasz diagnosztikai fájlja továbbra is csak az ellenőrzéshez tartozik.
LicenceManager::OnlineResult LicenceManager::processResponse(const WebCommunication::Response &response, Trigger trigger)
{
    const bool reactivation = trigger == Trigger::Reactivation;
    const auto &body = response.body;
    if (!reactivation) {
        if (response.status.has_value() || !body.isEmpty())
            saveLicenceResponse(body);
        else
            logMissingLicenceResponse();
    }

    const auto contentType = response.contentType;
    // Csak ismert médiatípusokat naplózunk, nyers fejlécet vagy törzset nem.
    const auto mediaType = contentType.split(';').first().trimmed().toLower();
    const auto safeType = mediaType == "text/html" || mediaType == "text/plain" ||
                          mediaType == "application/json" || mediaType == "application/octet-stream" ||
                          mediaType == "application/xhtml+xml"
        ? QString::fromLatin1(mediaType)
        : (contentType.isEmpty() ? QStringLiteral("unavailable") : QStringLiteral("other"));
    QString responseCode;
    const auto logResult = [&](const char *code, const QString &details = {}) {
        responseCode = QString::fromLatin1(code);
        const auto command = reactivation ? QStringLiteral("LICENCE_REACTIVATE") : QStringLiteral("LICENCE_CHECK");
        logger.write(Logger::Level::Debug, "LicenceManager", QStringLiteral("%1 /kiwi_ticket/licence.php; HTTP=%2; "
                                             "Content-Type=%3; responseBytes=%4; result=%5%6")
                                  .arg(command, response.statusText(), safeType)
                                  .arg(body.size())
                                  .arg(responseCode, details));
    };
    const auto failed = [&](const UiMessage &message) {
        return OnlineResult{Outcome::Failed, message, {}, responseCode};
    };
    const auto describeBody = [&] {
        const auto prefix = body.left(256).trimmed().toLower();
        if (body.trimmed().isEmpty())
            return QStringLiteral("; response=empty");
        if (mediaType == "text/html" || mediaType == "application/xhtml+xml" ||
            prefix.startsWith("<!doctype html") || prefix.startsWith("<html"))
            return QStringLiteral("; response=HTML");
        if (mediaType.startsWith("text/") ||
            (!prefix.contains('\0') && !QString::fromUtf8(prefix).contains(QChar::ReplacementCharacter)))
            return QStringLiteral("; response=text");
        return QStringLiteral("; response=other");
    };
    const int status = response.status.value_or(0);
    if (response.tlsFailed()) {
        logResult("TLS_ERROR");
        return failed(UiMessage([] { return QObject::tr("Network error: TLS verification failed."); }));
    }
    if (status != 0 && status != 200) {
        logResult("UNEXPECTED_HTTP_STATUS", describeBody());
        return failed(UiMessage([status] { return QObject::tr("Unexpected HTTP response (%1).").arg(status); }));
    }
    if (response.networkError == QNetworkReply::TimeoutError) {
        logResult("TIMEOUT");
        if (reactivation)
            return failed(UiMessage([] { return tr("The licence reactivation timed out."); }));
        return failed(UiMessage([] { return tr("The online licence check timed out."); }));
    }
    if (response.networkError != QNetworkReply::NoError) {
        logResult("NETWORK_ERROR", QStringLiteral("; networkError=%1").arg(static_cast<int>(response.networkError)));
        return failed(UiMessage([code = static_cast<int>(response.networkError)] {
            return QObject::tr("Network error during licence check (Qt error code: %1).").arg(code);
        }));
    }

    // A kapcsolat- és HTTP-hibák kezelése után csak az első sor ismert licencjelzéseit értelmezzük.
    const auto lineEnd = body.indexOf('\n');
    const auto line = body.first(lineEnd < 0 ? body.size() : lineEnd).trimmed();
    if (reactivation) {
        const bool activated = line.contains("LICENCE_ACTIVATION_OK");
        const bool registered = line.contains("LICENCE_REGISTRATION_OK");
        if (activated || registered || line.contains("LICENCE_OK")) {
            const auto separator = line.indexOf('-');
            const auto code = (activated || registered) && separator >= 0
                ? QString::fromUtf8(line.mid(separator + 1).trimmed()) : QString();
            if (code.isEmpty()) {
                logResult("MISSING_ACTIVATION_SERVER_CODE");
                return failed(UiMessage([] { return tr("The reactivation response did not contain a new server code."); }));
            }
            logResult(activated ? "LICENCE_ACTIVATION_OK" : "LICENCE_REGISTRATION_OK");
            return {Outcome::Valid, UiMessage([] { return tr("The licence key was reactivated."); }), code};
        }
    } else if (line.contains("LICENCE_OK")) {
        logResult("LICENCE_OK");
        return {Outcome::Valid, UiMessage([] { return QObject::tr("LICENCE_OK – The licence is valid."); })};
    }

    if (line.contains("SERVER_CODE_INVALID")) {
        logResult(line.contains("LICENCE_SERVER_CODE_INVALID")
                              ? "LICENCE_SERVER_CODE_INVALID" : "SERVER_CODE_INVALID");
        return failed(UiMessage([] {
            return QObject::tr("The server verification code for the local licence is invalid (SERVER_CODE_INVALID).");
        }));
    }

    constexpr const char *errors[] = {
        "LICENCE_INVALID", "LICENCE_ALREADY_REGISTERED", "LICENCE_INACTIVE",
        "LICENCE_CLIENT_CODE_INVALID", "Missing token"
    };
    for (const auto *error : errors) {
        if (line.contains(error)) {
            logResult(error);
            return failed(UiMessage([error] {
                return QObject::tr("Licence server error: %1.").arg(QString::fromLatin1(error));
            }));
        }
    }
    logResult("UNEXPECTED_RESPONSE", describeBody());
    return failed(UiMessage([] { return QObject::tr("Unexpected response from the licence server."); }));
}

// Az alapértéket mindig a helyi adatbázisból olvassuk. Hibás értékkel nem írjuk felül a számlálót.
bool LicenceManager::resetCounter(const QString &source, const QString &target)
{
    bool valid = false;
    int value = 0;
    {
        // A két azonosító kizárólag az alábbi, belső hívások állandóiból érkezik.
        auto query = database.executeSelect(QStringLiteral("SELECT value FROM settings WHERE identifier = '%1'").arg(source));
        if (query.isActive() && query.next())
            value = query.value(0).toInt(&valid);
    }
    if (!valid) {
        logger.write(Logger::Level::Error, "LicenceManager", QStringLiteral("Cannot read integer setting %1.").arg(source));
        return false;
    }
    const bool saved = database.executeNonQuery(QStringLiteral(
        "UPDATE settings SET value = %1 WHERE identifier = '%2'").arg(value).arg(target));
    if (saved)
        logger.write(Logger::Level::Info, "LicenceManager", QStringLiteral("Reset %1 to %2.").arg(target).arg(value));
    return saved;
}

// Siker esetén előbb a licencrekordot írjuk, majd külön megkíséreljük a számlálók visszaállítását.
// A WebSync hibaágában az ellenőrzési számláló visszaállítása megelőzi az UNVALIDATED írást.
bool LicenceManager::applyOnlineResult(const Licence &licence, const OnlineResult &result, Trigger trigger)
{
    if (licence.id <= 1 || !openDatabase().isEmpty())
        return false;

    const bool reactivation = trigger == Trigger::Reactivation;
    const auto resetCheckCounter = [this] {
        return resetCounter(QStringLiteral("LICENCE_CHECK"), QStringLiteral("LICENCE_CHECK_COUNTER"));
    };
    bool licenceSaved = false;
    bool countersSaved = false;
    if (result.outcome == Outcome::Valid) {
        // A szervertől kapott kód és a kérésben küldött klienskód hexadecimális adatmezőként kerül az SQL-be.
        QString codes;
        if (reactivation) {
            codes = QStringLiteral("Act = CONVERT(X'%1' USING utf8mb4), Cod = CONVERT(X'%2' USING utf8mb4), ")
                .arg(QString::fromLatin1(result.serverCode.toUtf8().toHex()),
                     QString::fromLatin1(licence.clientCode.toUtf8().toHex()));
        }
        licenceSaved = database.executeNonQuery(QStringLiteral(
            "UPDATE licences SET %1lastValidated = '%2', type = 'VALIDATED', active = 1, archive = 'MOD' WHERE licenceId = %3")
            .arg(codes, QDate::currentDate().toString(Qt::ISODate)).arg(licence.id));
        countersSaved = resetCheckCounter() && resetCounter(QStringLiteral("LICENCE_WORKTIME"),
                                                            QStringLiteral("LICENCE_WORKTIME_COUNTER"));
    } else if (reactivation) {
        licenceSaved = database.executeNonQuery(QStringLiteral(
            "UPDATE licences SET type = 'INVALID' WHERE licenceId = %1").arg(licence.id));
        countersSaved = true; // Reaktiválási hiba esetén a WebSync nem ír számlálót.
    } else {
        countersSaved = resetCheckCounter();
        if (countersSaved)
            licenceSaved = database.executeNonQuery(QStringLiteral(
                "UPDATE licences SET type = 'UNVALIDATED' WHERE licenceId = %1").arg(licence.id));
    }
    database.close();
    if (licenceSaved)
        logger.write(Logger::Level::Info, "LicenceManager", result.outcome == Outcome::Valid
                     ? QStringLiteral("Local licence status set to VALIDATED.")
                     : (reactivation ? QStringLiteral("Local licence status set to INVALID.")
                                     : QStringLiteral("Local licence status set to UNVALIDATED.")));
    return licenceSaved && countersSaved;
}

// 5. Ugyanazt a helyi utófeldolgozást használja a kézi és az automatikus ellenőrzés.
void LicenceManager::completeOnline(const Licence &licence, const OnlineResult &result, Trigger trigger)
{
    const bool saved = applyOnlineResult(licence, result, trigger);
    auto message = result.message;
    if (!saved) {
        logger.write(Logger::Level::Error, "LicenceManager", QStringLiteral("Local updates after the licence request were incomplete."));
        message = UiMessage([original = result.message] {
            return tr("%1 The local licence data could not be fully updated.").arg(original.text());
        });
    }
    refreshLocalLicence();
    logger.write(Logger::Level::Debug, "LicenceManager", QStringLiteral("Reading licence counter after licence request."));
    readLicenceCheckCounter(false);
    finishOnline(message, trigger, saved && result.outcome == Outcome::Valid,
                 saved ? result.failureKey : QStringLiteral("LOCAL_UPDATE"));
}

// A művelet eredménye mindig naplózódik. Az ismétlésvédelem csak a tálcaüzenetre vonatkozik.
void LicenceManager::finishOnline(const UiMessage &message, Trigger trigger, bool success, const QString &failureKey)
{
    const bool automatic = trigger == Trigger::Automatic;
    const bool reactivation = trigger == Trigger::Reactivation;
    const bool becameInvalid = invalidDuringOperation;
    invalidDuringOperation = false;
    const auto operation = reactivation ? QStringLiteral("Licence reactivation")
        : automatic ? QStringLiteral("Automatic licence check") : QStringLiteral("Manual licence check");
    logger.write(success ? Logger::Level::Info : Logger::Level::Warning, "LicenceManager",
                 operation + (success ? QStringLiteral(" succeeded.") : QStringLiteral(" failed: ") + failureKey));
    onlineBusy = false;
    emit onlineFinished(reactivation
        ? UiMessage([message] { return tr("Licence reactivation: %1").arg(message.text()); }) : message);
    emit networkBusyChanged(false);

    if (success)
        reportedAutomaticFailures.clear();
    if (becameInvalid)
        emit notificationRequested(Notice::Invalid);
    if (!automatic) {
        emit notificationRequested(reactivation
            ? (success ? Notice::ReactivationSuccess : Notice::ReactivationFailure)
            : (success ? Notice::ManualSuccess : Notice::ManualFailure));
    } else if (success) {
        emit notificationRequested(Notice::AutomaticSuccess);
    } else if (!reportedAutomaticFailures.contains(failureKey)) {
        reportedAutomaticFailures.insert(failureKey);
        if (!becameInvalid)
            emit notificationRequested(Notice::AutomaticFailure);
    }
}
