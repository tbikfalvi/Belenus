//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#include "traycontroller.h"

#include "connectionmonitor.h"
#include "mainwindow.h"
#include "usermanager.h"

#include <QAction>
#include <QIcon>
#include <QPainter>
#include <QPixmap>

TrayController::TrayController(MainWindow &window, ConnectionMonitor &monitor, const UserManager &users)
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
    updatePresentation();
    if (trayAvailable)
        icon.show();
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
    const auto cloud = database == false || server == false ? QStringLiteral("websync_red")
                     : database == true && server == true ? QStringLiteral("websync")
                                                          : QStringLiteral("websync_yellow");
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
