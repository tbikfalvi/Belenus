//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#include "database.h"

#include "logger.h"

#include <QObject>
#include <QRegularExpression>
#include <QSqlError>
#include <QStringList>

namespace {

constexpr auto connectionName = "webapp-mysql-probe";

// A felületen megjelenő hibaüzenetből eltávolítja a kapcsolati adatokat.
QString safeConnectionError(QString text, const QString &password)
{
    static const QRegularExpression details(
        QStringLiteral(R"([A-Za-z][A-Za-z0-9+.-]*://\S+|\b(?:dsn|driver|server|host|database|uid|user(?:name)?|pwd|password)\s*=.*)"),
        QRegularExpression::CaseInsensitiveOption);
    text.replace(details, QStringLiteral("[redacted]"));
    if (!password.isEmpty())
        text.replace(password, QStringLiteral("[redacted]"));
    return text;
}

} // namespace

// A Qt-kapcsolat regisztrálásakor betölti a meghajtót és megadja a helyi elérési feltételeket.
DatabaseManager::DatabaseManager(Logger &logger)
    : logger(logger),
      connection(QSqlDatabase::addDatabase(QStringLiteral("QMYSQL"), connectionName))
{
    if (!connection.isValid())
        return;
    const auto localAccount = QStringLiteral("belenus");
    connection.setHostName(QStringLiteral("127.0.0.1"));
    connection.setPort(3306);
    connection.setDatabaseName(localAccount);
    connection.setUserName(localAccount);
    connection.setPassword(localAccount);
    connection.setConnectOptions(QStringLiteral("MYSQL_OPT_CONNECT_TIMEOUT=5;MYSQL_OPT_READ_TIMEOUT=5;"
                                                "MYSQL_OPT_SSL_VERIFY_SERVER_CERT=0"));
}

// A kapcsolat eltávolítása előtt a saját QSqlDatabase-hivatkozást is elengedi.
DatabaseManager::~DatabaseManager()
{
    close();
    connection = QSqlDatabase();
    QSqlDatabase::removeDatabase(connectionName);
}

bool DatabaseManager::driverAvailable() const
{
    return connection.isValid();
}

// Az elérhető meghajtók listája segíti a QMYSQL betöltési hibájának diagnosztikáját.
UiMessage DatabaseManager::driverMessage() const
{
    if (driverAvailable())
        return UiMessage([] { return QObject::tr("QMYSQL loaded."); });
    const auto drivers = QSqlDatabase::drivers().join(QStringLiteral(", "));
    const auto error = connection.lastError().text();
    return UiMessage([error, drivers] {
        return QObject::tr("QMYSQL could not be loaded (%1). Available drivers: %2.").arg(error, drivers);
    });
}

// Megnyitja a helyi kapcsolatot, vagy visszaadja a technikai hiba típusát.
DatabaseManager::Status DatabaseManager::open()
{
    if (!driverAvailable()) {
        logger.write(Logger::Level::Error, "DatabaseManager", QStringLiteral("Database connection unavailable; QMYSQL did not load"));
        return Status::DriverUnavailable;
    }
    if (connection.isOpen())
        return Status::Connected;
    if (!connection.open()) {
        logger.write(Logger::Level::Error, "DatabaseManager", QStringLiteral("Database connection failed%1").arg(errorCodeSuffix(connection.lastError())));
        return Status::OpenFailed;
    }
    logger.write(Logger::Level::Debug, "DatabaseManager", QStringLiteral("Database connection opened"));
    return Status::Connected;
}

void DatabaseManager::close()
{
    if (connection.isOpen()) {
        connection.close();
        logger.write(Logger::Level::Debug, "DatabaseManager", QStringLiteral("Database connection closed."));
    }
}

// A felület részletes diagnosztikája. A naplóba csak numerikus hibakód kerül.
UiMessage DatabaseManager::connectionError() const
{
    const auto error = connection.lastError();
    const auto password = connection.password();
    const auto code = safeConnectionError(error.nativeErrorCode(), password);
    const auto driver = safeConnectionError(error.driverText(), password);
    const auto database = safeConnectionError(error.databaseText(), password);
    return UiMessage([code, driver, database] {
        return QObject::tr("QMYSQL loaded, but the connection failed.\n"
                           "nativeErrorCode(): %1\n"
                           "driverText(): %2\n"
                           "databaseText(): %3").arg(code, driver, database);
    });
}

// A teljes SELECT utasítást hajtja végre. Az eredmény a next() hívással járható be.
// A kapcsolat a visszaadott lekérdezés teljes élettartama alatt nyitva marad.
QSqlQuery DatabaseManager::executeSelect(const QString &sql)
{
    return execute(sql);
}

// Egy teljes adatmódosító SQL utasítást hajt végre. Siker esetén true-t ad.
bool DatabaseManager::executeNonQuery(const QString &sql)
{
    return execute(sql).isActive();
}

// Az SQL szövegét és a nyers adatbázis-hibát nem írja a naplóba.
QSqlQuery DatabaseManager::execute(const QString &sql)
{
    if (open() != Status::Connected)
        return QSqlQuery();
    QSqlQuery query(connection);
    logger.write(Logger::Level::Debug, "DatabaseManager", QStringLiteral("Executing SQL statement."));
    if (!query.exec(sql))
        logger.write(Logger::Level::Error, "DatabaseManager", QStringLiteral("Database query failed%1").arg(errorCodeSuffix(query.lastError())));
    return query;
}

// Csak számjegyekből álló natív hibakódot ad tovább. Hiányzó kódnál üres szöveget ad.
QString DatabaseManager::errorCodeSuffix(const QSqlError &error)
{
    const auto code = error.nativeErrorCode();
    static const QRegularExpression numeric(QStringLiteral("^[0-9]+$"));
    return numeric.match(code).hasMatch() ? QObject::tr(" (MySQL error %1)").arg(code) : QString();
}
