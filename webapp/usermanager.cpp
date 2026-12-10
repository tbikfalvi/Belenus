//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#include "usermanager.h"

#include "database.h"
#include "logger.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QSqlError>
#include <QVariant>

namespace {

// Kompatibilitási ellenőrzőérték a WebSync speciális root ágából.
constexpr auto legacyRootDigest = "7c01fcbe9cab6ae14c98c76cf943a7b2be6a7922";

} // namespace

UserManager::UserManager(DatabaseManager &database, Logger &logger) : database(database), logger(logger)
{
}

// A WebSync szűrésével és sorrendjével tölti a listát. A belépéshez csak a név szükséges.
QStringList UserManager::activeUserNames()
{
    QStringList names;
    {
        auto query = database.executeSelect(QStringLiteral(
            "SELECT name FROM users WHERE active = 1 ORDER BY name"));
        if (query.isActive()) {
            while (query.next())
                names.append(query.value(0).toString());
            if (query.lastError().isValid())
                names.clear();
        }
    }
    database.close();
    return names;
}

bool UserManager::isLoggedIn() const
{
    return group != Group::Anonymous;
}

bool UserManager::has(Group required) const
{
    return isLoggedIn() && group >= required;
}

const QString &UserManager::userName() const
{
    return currentUser;
}

// A régi Qt 4 toAscii() ebben a programban Latin-1 bájtokat adott a SHA-1 bemenetéhez.
bool UserManager::login(const QString &name, const QString &password)
{
    const auto candidate = name.trimmed();
    group = candidate.isEmpty() ? Group::Anonymous
                                : authenticate(candidate, QCryptographicHash::hash(password.toLatin1(), QCryptographicHash::Sha1).toHex());
    currentUser = isLoggedIn() ? candidate : QString();
    // A hitelesítésből csak az eredményt naplózzuk, nevet és jelszót nem.
    logger.write(isLoggedIn() ? Logger::Level::Info : Logger::Level::Warning, "UserManager",
                 isLoggedIn() ? QStringLiteral("Sign-in succeeded.") : QStringLiteral("Sign-in failed."));
    emit sessionChanged();
    if (isLoggedIn())
        emit signedIn(currentUser);
    return isLoggedIn();
}

// A kézi és az automatikus kijelentkezés ugyanazt a munkamenetet zárja le.
void UserManager::logout(LogoutReason reason)
{
    if (!isLoggedIn())
        return;
    group = Group::Anonymous;
    currentUser.clear();
    logger.write(Logger::Level::Info, "UserManager", reason == LogoutReason::Inactivity
                 ? QStringLiteral("User automatically signed out after 1 minute of inactivity.")
                 : QStringLiteral("User signed out."));
    emit sessionChanged();
    emit signedOut(reason);
}

UserManager::Group UserManager::authenticate(const QString &name, const QByteArray &digest)
{
    // A MySQL névillesztése is lehet kis- és nagybetűtől független, ezért a root név
    // egyetlen írásmódja sem kerülhet át a normál adatbázisos hitelesítésbe.
    if (name.compare(QStringLiteral("root"), Qt::CaseInsensitive) == 0)
        return digest == legacyRootDigest ? Group::SystemAdministrator : Group::Anonymous;

    // Az UTF-8 név csak hexadecimális számjegyként kerül az SQL-be, idézőjelként nem.
    const auto encodedName = QString::fromLatin1(name.toUtf8().toHex());
    Group authenticatedGroup = Group::Anonymous;
    {
        auto query = database.executeSelect(QStringLiteral(
            "SELECT password, accGroup FROM users WHERE active = 1 AND name <> 'root' "
            "AND name = CONVERT(X'%1' USING utf8mb4)")
            .arg(encodedName));
        if (query.isActive() && query.next()) {
            bool validGroup = false;
            const int storedGroup = query.value(1).toInt(&validGroup);
            const bool matches = query.value(0).toString() == QString::fromLatin1(digest);
            if (matches && validGroup && storedGroup >= int(Group::Operator) &&
                storedGroup <= int(Group::SystemAdministrator) && !query.next() && !query.lastError().isValid())
                authenticatedGroup = static_cast<Group>(storedGroup);
        }
    }
    database.close();
    return authenticatedGroup;
}
