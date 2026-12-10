//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#include "traycontroller.h"

#include "connectionmonitor.h"
#include "licencemanager.h"
#include "mainwindow.h"
#include "usermanager.h"

#include <QAction>
#include <QIcon>
#include <QPainter>
#include <QPixmap>

TrayController::TrayController(MainWindow &window, ConnectionMonitor &monitor, const UserManager &users,
                               LicenceManager &licences)
    : openAction(menu.addAction(QString())),
      databaseAction(menu.addAction(QString())),
      serverAction(menu.addAction(QString())),
      exitAction(nullptr),
      trayAvailable(QSystemTrayIcon::isSystemTrayAvailable())
{
    // A menü az ablakműveleteket a két csak olvasható állapotjelzéstől választja el.
    menu.insertSeparator(databaseAction);
    menu.addSeparator();
    exitAction = menu.addAction(QIcon(QStringLiteral(":/icons/exit.png")), QString());
    const auto updateExit = [this, &users] { exitAction->setEnabled(users.has(UserManager::Group::Operator)); };
    QObject::connect(&users, &UserManager::sessionChanged, &icon, updateExit);
    updateExit();
    databaseAction->setEnabled(false);
    serverAction->setEnabled(false);
    icon.setContextMenu(&menu);

    QObject::connect(openAction, &QAction::triggered, &window, &MainWindow::bringToFront);
    QObject::connect(exitAction, &QAction::triggered, &window, &MainWindow::quitApplication);
    QObject::connect(&icon, &QSystemTrayIcon::activated, &window, [&window](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::DoubleClick)
            window.bringToFront();
    });
    // A nyelvváltás és az ellenőrzési eredmény ugyanazt a menü- és ikonfrissítést indítja.
    QObject::connect(&window, &MainWindow::languageChanged, &icon, [this] { updatePresentation(); });
    QObject::connect(&monitor, &ConnectionMonitor::databaseChecked, &icon, [this](DatabaseManager::Status status) {
        databaseStatus = status == DatabaseManager::Status::Connected;
        updatePresentation();
    });
    QObject::connect(&monitor, &ConnectionMonitor::serverChecked, &icon, [this](bool ok) {
        serverStatus = ok;
        updatePresentation();
    });
    QObject::connect(&monitor, &ConnectionMonitor::serverUnavailable, &icon, [this] {
        serverStatus.reset();
        updatePresentation();
    });

    // Az üzleti eseményekből az aktuális nyelven készül értesítés, az ablaktól függetlenül.
    QObject::connect(&users, &UserManager::signedIn, &icon, [this](const QString &name) {
        showNotification(tr("Logged-in user: %1").arg(name), QSystemTrayIcon::Information);
    });
    QObject::connect(&users, &UserManager::signedOut, &icon, [this](UserManager::LogoutReason reason) {
        showNotification(reason == UserManager::LogoutReason::Inactivity
            ? tr("Automatically logged out due to inactivity.") : tr("The user has logged out."),
            QSystemTrayIcon::Information);
    });
    QObject::connect(&monitor, &ConnectionMonitor::databaseAvailabilityChanged, &icon, [this](bool available) {
        showNotification(available ? tr("Database connection restored.") : tr("Database connection lost."),
                         available ? QSystemTrayIcon::Information : QSystemTrayIcon::Warning);
    });
    QObject::connect(&monitor, &ConnectionMonitor::serverAvailabilityChanged, &icon, [this](bool available) {
        showNotification(available ? tr("Web server connection restored.") : tr("Web server connection lost."),
                         available ? QSystemTrayIcon::Information : QSystemTrayIcon::Warning);
    });
    QObject::connect(&window, &MainWindow::settingsSaved, &icon, [this] {
        showNotification(tr("Settings saved successfully."), QSystemTrayIcon::Information);
    });
    QObject::connect(&licences, &LicenceManager::notificationRequested, &icon, [this](LicenceManager::Notice notice) {
        switch (notice) {
        case LicenceManager::Notice::AutomaticSuccess:
            showNotification(tr("Automatic licence check successful. The licence is valid."), QSystemTrayIcon::Information);
            break;
        case LicenceManager::Notice::AutomaticFailure:
            showNotification(tr("Automatic licence check failed."), QSystemTrayIcon::Warning);
            break;
        case LicenceManager::Notice::ManualSuccess:
            showNotification(tr("Licence check successful. The licence is valid."), QSystemTrayIcon::Information);
            break;
        case LicenceManager::Notice::ManualFailure:
            showNotification(tr("Licence check failed."), QSystemTrayIcon::Warning);
            break;
        case LicenceManager::Notice::ReactivationSuccess:
            showNotification(tr("Licence key reactivation successful."), QSystemTrayIcon::Information);
            break;
        case LicenceManager::Notice::ReactivationFailure:
            showNotification(tr("Licence key reactivation failed."), QSystemTrayIcon::Warning);
            break;
        case LicenceManager::Notice::Invalid:
            showNotification(tr("The licence is invalid."), QSystemTrayIcon::Critical);
            break;
        }
    });
    updatePresentation();
    if (trayAvailable)
        icon.show();
}

// A Windows felülbírálhatja az öt másodperces megjelenítési időt.
void TrayController::showNotification(const QString &message, QSystemTrayIcon::MessageIcon severity)
{
    if (icon.isVisible() && QSystemTrayIcon::isSystemTrayAvailable() && QSystemTrayIcon::supportsMessages())
        icon.showMessage(QStringLiteral("Belenus WebApp"), message, severity, 5000);
}

bool TrayController::available() const
{
    return trayAvailable;
}

// Szabályos leállításkor eltávolítja az ikont, és leválasztja a menüt.
void TrayController::stop()
{
    icon.hide();
    icon.setContextMenu(nullptr);
}

// Az eredmény hiánya külön állapot. Csak a tényleges próba eredménye lehet siker vagy hiba.
QString TrayController::statusText(std::optional<bool> status)
{
    if (!status)
        return tr("Not checked");
    return *status ? tr("Connected") : tr("Connection failed");
}

// A felhő összesített színe mellett balra az adatbázis, jobbra a szerver állapota látható.
QIcon TrayController::statusIcon(std::optional<bool> database, std::optional<bool> server)
{
    const auto cloud = database == false || server == false ? QStringLiteral("webapp_red")
                     : database == true && server == true ? QStringLiteral("webapp")
                                                          : QStringLiteral("webapp_yellow");
    QPixmap pixmap(32, 32);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawPixmap(QRect(0, 0, 32, 32), QPixmap(QStringLiteral(":/icons/%1.png").arg(cloud)));
    const auto badge = [&](int x, std::optional<bool> status) {
        const auto color = !status ? QStringLiteral("yellow") : *status ? QStringLiteral("green") : QStringLiteral("red");
        painter.drawPixmap(QRect(x, 19, 13, 13), QPixmap(QStringLiteral(":/icons/status_%1.png").arg(color)));
    };
    badge(1, database);
    badge(18, server);
    painter.end();
    return QIcon(pixmap);
}

// A menü és az eszköztipp ugyanazokból az állapotokból és az aktuális fordításból épül fel.
void TrayController::updatePresentation()
{
    const auto databaseText = tr("Database: %1").arg(statusText(databaseStatus));
    const auto serverText = tr("HTTPS server: %1").arg(statusText(serverStatus));
    openAction->setText(tr("Open Belenus WebApp"));
    exitAction->setText(tr("Exit"));
    databaseAction->setText(databaseText);
    serverAction->setText(serverText);
    icon.setIcon(statusIcon(databaseStatus, serverStatus));
    icon.setToolTip(QStringLiteral("Belenus WebApp\n%1\n%2").arg(databaseText, serverText));
}
