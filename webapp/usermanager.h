//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

class DatabaseManager;
class Logger;

// A WebSync hitelesítését használja, és csak az aktuális futásra tartja meg a munkamenetet.
class UserManager : public QObject {
    Q_OBJECT

public:
    // Az értékek a users.accGroup mezőnek és a régi GROUP_* sorrendnek felelnek meg.
    enum class Group { Anonymous = 0, Operator = 1, Administrator = 2, KiwiAdministrator = 3, SystemAdministrator = 4 };

    UserManager(DatabaseManager &database, Logger &logger);
    QStringList activeUserNames();
    bool login(const QString &name, const QString &password);
    enum class LogoutReason { Manual, Inactivity };
    void logout(LogoutReason reason = LogoutReason::Manual);
    bool isLoggedIn() const;
    bool has(Group required) const;
    const QString &userName() const;

signals:
    void sessionChanged();
    void signedIn(const QString &name);
    void signedOut(UserManager::LogoutReason reason);

private:
    Group authenticate(const QString &name, const QByteArray &digest);

    DatabaseManager &database;
    Logger &logger;
    Group group = Group::Anonymous;
    QString currentUser;
};
