//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#define APPLICATION_VERSION_NUMBER  "2.4.0.0"
#define DATABASE_VERSION_NUMBER     "2.4.0.0"

#include "applicationsettings.h"
#include "connectionmonitor.h"
#include "database.h"
#include "filemanager.h"
#include "languagemanager.h"
#include "licencemanager.h"
#include "logger.h"
#include "mainwindow.h"
#include "traycontroller.h"
#include "usermanager.h"
#include "webcommunication.h"

#include <QApplication>
#include <QIcon>
#include <QMessageBox>
#include <QScopeGuard>
#include <QTextStream>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

// A központi komponenseket a főablak előtt hozza létre, így azok tovább élnek az ablaknál.
int main(int argc, char *argv[])
{
    // A szervezet és az alkalmazás neve a helyi beállítások útvonalát is meghatározza.
    QApplication app(argc, argv);
#ifdef Q_OS_WIN
    // A Windows munkamenet-névterében a mutex létrehozása atomi. Az objektum
    // létezése jelzi a futó példányt, ezért nincs szükség mutex-tulajdonlásra.
    SetLastError(ERROR_SUCCESS);
    const HANDLE instance = CreateMutexW(nullptr, FALSE, L"Local\\KiwiSun.BelenusWebApp.SingleInstance");
    const DWORD lockError = GetLastError();
    if (!instance || lockError == ERROR_ALREADY_EXISTS) {
        // A második példány azonnal elengedi a saját handle-jét. Az első példányt
        // nem érinti, és üzleti objektumok vagy mentési események létrehozása előtt kilép.
        if (instance)
            CloseHandle(instance);
        const bool hungarian = LanguageManager::selectedLanguage() == QStringLiteral("hu");
        const auto title = QStringLiteral("Belenus WebApp");
        if (instance) {
            QMessageBox::warning(nullptr, title, hungarian
                ? QStringLiteral("A Belenus WebApp már fut. Egyszerre csak egy példány indítható.")
                : QStringLiteral("Belenus WebApp is already running. Only one instance can be started at a time."));
            return 0;
        }
        QMessageBox::critical(nullptr, title, (hungarian
            ? QStringLiteral("Az egypéldányos indítás nem ellenőrizhető (Windows-hibakód: %1).")
            : QStringLiteral("Could not verify single-instance startup (Windows error code: %1)."))
            .arg(static_cast<qulonglong>(lockError)));
        return 1;
    }
    // Az összes üzleti objektum után zárul le. Váratlan leállásnál a Windows
    // zárja le a folyamat handle-jét, így nem marad hátra zárolási fájl.
    const auto releaseInstance = qScopeGuard([instance] { CloseHandle(instance); });
#endif

    app.setOrganizationName(QStringLiteral("KiwiSun"));
    app.setApplicationName(QStringLiteral("BelenusWebApp"));
    app.setApplicationVersion(QStringLiteral(APPLICATION_VERSION_NUMBER));
    app.setWindowIcon(QIcon(QStringLiteral(":/icons/webapp.png")));

    // A napló már az indulási beállítások és a modulok inicializálása előtt elérhető.
    Logger logger;
    logger.open();
    ApplicationSettings::loadLogLevel(logger);
    logger.write(Logger::Level::Info, "WebApp", QStringLiteral("WebApp started"));

    // Az induló nyelvet a felület létrehozása előtt töltjük be.
    LanguageManager language(logger);
    language.install();

    // Minden SQL-művelet ugyanazt a központi kapcsolatot használja.
    DatabaseManager database(logger);
    // A parancssori meghajtópróba az eredménnyel kilép, ablak és kapcsolatfigyelés nélkül.
    if (app.arguments().contains(QStringLiteral("--check-qmysql"))) {
        QTextStream(stdout) << database.driverMessage().text() << Qt::endl;
        return database.driverAvailable() ? 0 : 1;
    }

    // A licencmodul a közös adatbázis-, HTTPS-, fájl- és naplókezelőre épül.
    FileManager files;
    WebCommunication web(logger);
    UserManager users(database, logger);
    // A láthatóság adatbázis-beállítás, az ablak geometriája helyi fájlból érkezik.
    ApplicationSettings settings(database, logger, users);
    settings.loadSyncIntervals();
    LicenceManager licences(database, web, files, logger, users, settings);
    const bool showAtStartup = settings.loadShowWindow();
    ConnectionMonitor monitor(database, web, settings, logger);
    MainWindow window(licences, logger, language, settings, monitor, users, showAtStartup);
    window.restoreWindowGeometry(files.loadWindowGeometry(logger), logger);
    // A tálca vissza tudja nyitni az ablakot, ezért az elrejtés nem állítja le a programot.
    TrayController tray(window, monitor, users, licences);
    window.setTrayAvailable(tray.available());
    QApplication::setQuitOnLastWindowClosed(false);

    // Kézi HTTPS-művelet közben az időzítő nem indít párhuzamos tokenpróbát.
    QObject::connect(&licences, &LicenceManager::networkBusyChanged, &monitor, &ConnectionMonitor::setManualBusy);
    // A geometriát és az erőforrásokat a tényleges leállításkor kezeljük, amíg a modulok még élnek.
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &app, [&] {
        files.saveWindowGeometry(window.windowGeometryForSave(), logger);
        settings.saveSyncIntervals();
        settings.saveLogLevel();
        monitor.stop();
        licences.stopCounterMonitoring();
        web.shutdown();
        window.saveWebServerAddress();
        tray.stop();
        database.close();
        logger.write(Logger::Level::Info, "WebApp", QStringLiteral("WebApp stopped"));
    });
    // Ha nincs használható tálca, a főablak a rejtett indulási beállítás mellett is megjelenik.
    if (showAtStartup || !tray.available())
        window.show();
    // A kapcsolatfigyelés rejtett induláskor is fut. Az eseményciklus kézbesíti az időzítő és a HTTPS jelzéseit.
    monitor.start();
    licences.startCounterMonitoring();
    return app.exec();
}
