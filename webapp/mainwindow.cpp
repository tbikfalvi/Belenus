//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#include "mainwindow.h"

#include "applicationsettings.h"
#include "connectionmonitor.h"
#include "languagemanager.h"
#include "licencemanager.h"
#include "logger.h"
#include "usermanager.h"
#include "ui_mainwindow.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QCloseEvent>
#include <QEvent>
#include <QGuiApplication>
#include <QHideEvent>
#include <QIcon>
#include <QIntValidator>
#include <QLocale>
#include <QPixmap>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QScopedValueRollback>
#include <QRegion>
#include <QScreen>
#include <QSignalBlocker>
#include <QStyle>
#include <QStringList>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QVariant>
#include <QVBoxLayout>

#include <limits>

// A meglévő Designer-ablakot építi fel, majd beköti a műveleteket és visszajelzéseket.
MainWindow::MainWindow(LicenceManager &licences, Logger &logger, LanguageManager &languages,
                       ApplicationSettings &settings, ConnectionMonitor &monitor, UserManager &users, bool showAtStartup)
    : ui(std::make_unique<Ui::WebAppWindow>()), languages(languages), users(users), settings(settings), logError(logger.error())
{
    setWindowFlag(Qt::WindowMaximizeButtonHint);
    ui->setupUi(this);
    // A WebSync csúszkája azonnal állítja a küszöböt. A mentés külön esemény.
    ui->logLevel->setRange(int(Logger::Level::None), int(Logger::Level::Debug));
    ui->logLevel->setValue(int(logger.level()));
    ui->logLevelValue->setText(QString::fromLatin1(Logger::levelName(logger.level())));
    connect(ui->logLevel, &QSlider::valueChanged, this, [this, &logger](int value) {
        if (!this->users.has(UserManager::Group::Operator))
            return;
        const auto level = static_cast<Logger::Level>(value);
        logger.setLevel(level);
        const auto name = QString::fromLatin1(Logger::levelName(level));
        ui->logLevelValue->setText(name);
        logger.write(Logger::Level::Info, "MainWindow", QStringLiteral("Log level changed to %1.").arg(name));
    });
    // Az időközmezők másodpercben szerkesztik a beállításkezelőben tárolt értékeket.
    const auto bindInterval = [this](QLineEdit *field, int ApplicationSettings::SyncIntervals::*member) {
        field->setText(QString::number(this->settings.syncIntervals().*member));
        auto *validator = new QIntValidator(1, std::numeric_limits<int>::max(), field);
        auto locale = QLocale::c();
        locale.setNumberOptions(QLocale::RejectGroupSeparator);
        validator->setLocale(locale);
        field->setValidator(validator);
        connect(field, &QLineEdit::textEdited, this, [this, member](const QString &text) {
            bool valid = false;
            const int seconds = text.toInt(&valid);
            if (!valid || seconds <= 0)
                return;
            auto intervals = this->settings.syncIntervals();
            intervals.*member = seconds;
            this->settings.setSyncIntervals(intervals);
        });
        const auto restoreValue = [this, field, member] {
            field->setText(QString::number(this->settings.syncIntervals().*member));
        };
        connect(field, &QLineEdit::editingFinished, this, restoreValue);
        connect(&this->users, &UserManager::sessionChanged, this, restoreValue);
    };
    bindInterval(ui->cardsInterval, &ApplicationSettings::SyncIntervals::cards);
    bindInterval(ui->salesInterval, &ApplicationSettings::SyncIntervals::sales);
    bindInterval(ui->mailInterval, &ApplicationSettings::SyncIntervals::mail);
    // Induláskor a tárolt címet mutatjuk. A figyelő később követi a külső változásokat.
    settings.refreshWebConnectionSettings(true);
    const auto &webSettings = settings.webConnectionSettings();
    ui->communicationEnabled->setChecked(webSettings.communicationEnabled);
    ui->serverAddress->setText(webSettings.serverAddress);
    connect(ui->communicationEnabled, &QCheckBox::clicked, this, [&settings](bool enabled) {
        settings.saveHttpCommunicationEnabled(enabled);
    });
    connect(ui->serverAddress, &QLineEdit::textEdited, this, &MainWindow::editWebServerAddress);
    connect(&monitor, &ConnectionMonitor::webSettingsRead, this, &MainWindow::readWebSettings);
    // A szerkeszthető lista belső mezője megtartja a korábbi névhosszkorlátot.
    ui->sessionUser->lineEdit()->setMaxLength(20);
    ui->sessionUser->setEditText(settings.lastSignedInUser());
    connect(ui->sessionButton, &QPushButton::clicked, this, &MainWindow::authenticate);
    connect(ui->sessionPassword, &QLineEdit::returnPressed, this, &MainWindow::authenticate);
    // Az adatbázisból betöltött értéket mutatjuk. A bekötött mentés külön művelet lesz.
    ui->showAtStartup->setChecked(showAtStartup);
    // Csak a mentés gomb ír az adatbázisba; az aktuális ablak láthatósága nem változik.
    connect(ui->saveSettings, &QPushButton::clicked, this, [this, &settings, &logger] {
        // A mentési műveletek sorrendje és jogosultsága megmarad. Egy közös eredményt jelenítünk meg.
        QStringList errors;
        if (!saveWebServerAddress())
            errors.append(tr("Could not save the web server address."));
        if (this->users.has(UserManager::Group::Operator) && !settings.saveLogLevel())
            errors.append(tr("Could not save the log level."));
        if (this->users.has(UserManager::Group::Administrator)) {
            if (!settings.saveShowWindow(ui->showAtStartup->isChecked()))
                errors.append(tr("Could not save the startup setting."));
            if (!settings.saveSyncIntervals())
                errors.append(tr("Could not save the synchronization intervals."));
        }
        if (errors.isEmpty()) {
            logger.write(Logger::Level::Info, "MainWindow", QStringLiteral("Settings saved successfully."));
            emit settingsSaved();
            return;
        }
        logger.write(Logger::Level::Warning, "MainWindow", QStringLiteral("Settings could not be fully saved."));
        QMessageBox result(QMessageBox::Warning, tr("Save application settings"),
                           errors.join(QLatin1Char('\n')), QMessageBox::NoButton, this);
        result.addButton(tr("OK"), QMessageBox::AcceptRole);
        result.exec();
    });
    ui->language->addItem(QStringLiteral("English"), QStringLiteral("en"));
    ui->language->addItem(QStringLiteral("Magyar"), QStringLiteral("hu"));
    retranslateWindow();
    // A lista csak előkészíti a választást. A fordítót a mellette lévő gomb aktiválja.
    connect(ui->reloadLanguage, &QPushButton::clicked, this, [this] {
        const auto language = ui->language->currentData().toString();
        if (language.isEmpty() || language == this->languages.currentLanguage())
            return;
        if (!this->languages.changeLanguage(language, this->users))
            syncLanguageSelection();
    });

    // A kézi frissítés ugyanazt a helyi olvasást indítja, mint az első sikeres adatbázispróba.
    const auto refresh = [&licences] { licences.refreshLocalLicence(); };
    connect(ui->exitButton, &QPushButton::clicked, this, &MainWindow::quitApplication);
    connect(ui->sessionLogButton, &QPushButton::clicked, this, [this, &logger] {
        if (!this->users.has(UserManager::Group::SystemAdministrator))
            return;
        if (!sessionLog) {
            sessionLog = new QDialog(this, Qt::Window);
            sessionLog->setWindowTitle(ui->sessionLogButton->toolTip());
            sessionLog->resize(860, 500);
            auto *layout = new QVBoxLayout(sessionLog);
            auto *view = new QPlainTextEdit(sessionLog);
            view->setReadOnly(true);
            view->setLineWrapMode(QPlainTextEdit::NoWrap);
            view->setPlainText(logger.sessionLines().join(QLatin1Char('\n')));
            layout->addWidget(view);

            // Az új sorokat külön szövegkurzorral fűzzük hozzá, megőrizve a nézet helyzetét.
            connect(&logger, &Logger::lineAdded, view, [view](const QString &line) {
                auto *vertical = view->verticalScrollBar();
                auto *horizontal = view->horizontalScrollBar();
                const int top = vertical->value();
                const int left = horizontal->value();
                QTextCursor end(view->document());
                end.movePosition(QTextCursor::End);
                if (!view->document()->isEmpty())
                    end.insertBlock();
                end.insertText(line);
                vertical->setValue(top);
                horizontal->setValue(left);
            });
        }
        sessionLog->show();
        sessionLog->raise();
        sessionLog->activateWindow();
    });
    connect(ui->databaseRefresh, &QPushButton::clicked, &monitor, &ConnectionMonitor::refreshDatabase);
    connect(ui->databaseRefresh, &QPushButton::clicked, this, &MainWindow::refreshUserNames);
    connect(ui->licenceRefresh, &QPushButton::clicked, this, refresh);
    connect(ui->counterRefresh, &QPushButton::clicked, &licences, &LicenceManager::refreshLicenceCheckCounter);
    connect(&licences, &LicenceManager::licenceCounterChanged, this, [this](qint64 minutes, bool required, bool available) {
        licenceCheckMinutes = available ? std::optional<qint64>(minutes) : std::nullopt;
        licenceCheckRequired = required;
        renderLicenceCheckSchedule();
    });
    connect(&licences, &LicenceManager::nextLicenceCounterReadChanged, this, [this](const QDateTime &when) {
        nextLicenceCounterRead = when;
        renderNextLicenceCounterRead();
    });
    connect(ui->serverRefresh, &QPushButton::clicked, &licences, &LicenceManager::checkServer);
    connect(ui->onlineButton, &QPushButton::clicked, &licences, &LicenceManager::checkOnline);
    connect(ui->activateLicence, &QPushButton::clicked, &licences, &LicenceManager::reactivateCurrentLicence);

    // A licencmodul jeleiből külön jelenítjük meg a kapcsolat, a helyi licenc és az online eredmény állapotát.
    connect(&licences, &LicenceManager::databaseStatusChanged, this, &MainWindow::showDatabaseResult);
    connect(&licences, &LicenceManager::localLicenceRead, this, &MainWindow::showLocalLicence);
    connect(&licences, &LicenceManager::localLicenceReadFailed, this, [this](const UiMessage &message) {
        resetLocalLicence();
        localMessage = message;
        ui->licenceStatus->setText(localMessage.text());
    });
    const auto serverUnavailable = [this](const UiMessage &message) {
        serverStatus = ServerStatus::NotStarted;
        serverDetails = message;
        renderServerStatus();
    };
    connect(&licences, &LicenceManager::serverCheckNotStarted, this, serverUnavailable);
    connect(&licences, &LicenceManager::serverTokenResult, this, &MainWindow::showServerResult);
    connect(&licences, &LicenceManager::networkBusyChanged, this, &MainWindow::setNetworkBusy);
    // Mindkét indítás eredményét ugyanazon a fülön mutatjuk, ablaknyitás vagy fülváltás nélkül.
    connect(&licences, &LicenceManager::onlineStarted, this, [this] {
        showOnlineMessage(UiMessage([] { return tr("Checking licence online…"); }));
    });
    connect(&licences, &LicenceManager::reactivationStarted, this, [this] {
        showOnlineMessage(UiMessage([] { return tr("Reactivating current licence key…"); }));
    });
    connect(&licences, &LicenceManager::onlineFinished, this, &MainWindow::showOnlineMessage);
    // Az automatikus próbák ugyanazokat a jelzőket használják, a HTTPS-próba idejére foglalva a kézi gombokat.
    connect(&monitor, &ConnectionMonitor::databaseChecked, this,
            [this, refresh](DatabaseManager::Status status, const UiMessage &details) {
        const bool wasConnected = databaseStatus == DatabaseManager::Status::Connected;
        showDatabaseResult(status, details);
        // Kapcsolatvesztéskor töröljük a régi adatokat. Az első sikeres és a helyreállt kapcsolat újraolvas.
        if (status != DatabaseManager::Status::Connected)
            resetLocalLicence();
        else if (!wasConnected)
            refresh();
    });
    connect(&monitor, &ConnectionMonitor::serverChecked, this, &MainWindow::showServerResult);
    connect(&monitor, &ConnectionMonitor::serverUnavailable, this, serverUnavailable);
    connect(&monitor, &ConnectionMonitor::probeBusyChanged, this, [this](bool busy) {
        backgroundNetworkBusy = busy;
        applyPermissions();
    });
    // A tétlenséget csak bejelentkezett munkamenetben mérjük, rejtett ablak mellett is.
    inactivityTimer.setSingleShot(true);
    inactivityTimer.setTimerType(Qt::PreciseTimer);
    inactivityTimer.setInterval(60000);
    connect(&inactivityTimer, &QTimer::timeout, this, [this] {
        this->users.logout(UserManager::LogoutReason::Inactivity);
    });
    QCoreApplication::instance()->installEventFilter(this);
    connect(&users, &UserManager::sessionChanged, this, [this, refresh] {
        if (this->users.isLoggedIn())
            inactivityTimer.start();
        else
            inactivityTimer.stop();
        // A kijelentkezés elrejti a licencfület. A háttérellenőrzés eredménye ott marad.
        resetLocalLicence();
        renderSession();
        applyPermissions();
        if (this->users.has(UserManager::Group::KiwiAdministrator))
            refresh();
    });
    applyPermissions();
    QTimer::singleShot(0, this, &MainWindow::refreshUserNames);
}

MainWindow::~MainWindow()
{
    QCoreApplication::instance()->removeEventFilter(this);
}

// Csak a főablakhoz tartozó felület felhasználói bevitele hosszabbítja meg a munkamenetet.
bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    const auto type = event->type();
    if (inactivityTimer.isActive() && event->spontaneous() &&
        (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick ||
         type == QEvent::KeyPress || type == QEvent::Wheel)) {
        for (auto *receiver = watched; receiver; receiver = receiver->parent()) {
            if (receiver == this) {
                inactivityTimer.start();
                break;
            }
        }
    }
    return QDialog::eventFilter(watched, event);
}

// A programból történő mezőfrissítés nem ment. A következő kézi szerkesztés feloldja a jelzőt.
void MainWindow::readWebSettings(bool enabled, const QString &address)
{
    ui->communicationEnabled->setChecked(enabled);
    if (ui->serverAddress->text() != address) {
        serverAddressChanged = true;
        ui->serverAddress->setText(address);
    }
    ui->serverAddressLabel->setStyleSheet(address.isEmpty() ? QStringLiteral("QLabel {font: bold; color: red;}")
                                                           : QString());
}

void MainWindow::editWebServerAddress(const QString &address)
{
    if (!users.has(UserManager::Group::KiwiAdministrator))
        return;
    if (!serverAddressChanged)
        settings.saveWebServerAddress(address);
    else
        serverAddressChanged = false;

    ui->serverAddressLabel->setStyleSheet(address.isEmpty() ? QStringLiteral("QLabel {font: bold; color: red;}")
                                                           : QString());
}

// A meglévő mezőértéket a Mentés gomb és a szabályos leállítás is visszaírja.
bool MainWindow::saveWebServerAddress()
{
    return settings.saveWebServerAddress(ui->serverAddress->text());
}

// A listából kiválasztja a mezőben lévő nevet, vagy megtartja szerkeszthető szövegként.
void MainWindow::refreshUserNames()
{
    if (users.isLoggedIn())
        return;
    const auto typedName = ui->sessionUser->currentText();
    const auto names = users.activeUserNames();
    const QSignalBlocker blocker(ui->sessionUser);
    ui->sessionUser->clear();
    ui->sessionUser->addItems(names);
    const int index = ui->sessionUser->findText(typedName, Qt::MatchExactly | Qt::MatchCaseSensitive);
    ui->sessionUser->setCurrentIndex(index);
    if (index < 0)
        ui->sessionUser->setEditText(typedName);
}

// A gomb kijelentkezésre is szolgál. A jelszómezőt minden kísérlet után ürítjük.
void MainWindow::authenticate()
{
    if (users.isLoggedIn()) {
        users.logout();
        ui->sessionPassword->clear();
        ui->sessionUser->setFocus();
    } else {
        const auto password = ui->sessionPassword->text();
        ui->sessionPassword->clear();
        if (!users.login(ui->sessionUser->currentText(), password)) {
            QMessageBox warning(QMessageBox::Warning, tr("Sign in"),
                                tr("Sign-in failed. Check your credentials and try again."),
                                QMessageBox::NoButton, this);
            warning.addButton(tr("OK"), QMessageBox::AcceptRole);
            warning.exec();
            ui->sessionPassword->setFocus();
        } else {
            settings.rememberSignedInUser();
        }
    }
    renderSession();
}

void MainWindow::renderSession()
{
    const bool signedIn = users.isLoggedIn();
    updateWindowTitle();
    ui->sessionUser->setEnabled(!signedIn);
    ui->sessionPassword->setEnabled(!signedIn);
    ui->sessionButton->setText(signedIn ? tr("Sign out") : tr("Sign in"));
    ui->sessionButton->setIcon(QIcon(signedIn ? QStringLiteral(":/icons/40x40_logout.png")
                                             : QStringLiteral(":/icons/ok.png")));
}

// Csak a munkamenetben hitelesített név kerülhet a címsorba.
void MainWindow::updateWindowTitle()
{
    const auto userName = users.isLoggedIn() ? users.userName() : tr("<no user signed in>");
    setWindowTitle(QStringLiteral("Belenus WebApp - v%1 - %2")
                       .arg(QCoreApplication::applicationVersion(), userName));
}

// A jogosultsági és foglaltsági feltételek együtt érvényesek, a modulok külön is ellenőrzik a műveleteket.
void MainWindow::applyPermissions()
{
    const bool operate = users.has(UserManager::Group::Operator);
    const bool settings = users.has(UserManager::Group::Administrator);
    const bool licences = users.has(UserManager::Group::KiwiAdministrator);
    const bool networkIdle = !manualNetworkBusy && !backgroundNetworkBusy;
    ui->language->setEnabled(operate);
    ui->logLevel->setEnabled(operate);
    ui->reloadLanguage->setEnabled(operate);
    ui->exitButton->setEnabled(operate);
    const bool canViewSessionLog = users.has(UserManager::Group::SystemAdministrator);
    ui->sessionLogButton->setVisible(canViewSessionLog);
    if (!canViewSessionLog && sessionLog)
        sessionLog->hide();
    ui->showAtStartup->setEnabled(settings);
    ui->cardsInterval->setEnabled(settings);
    ui->salesInterval->setEnabled(settings);
    ui->mailInterval->setEnabled(settings);
    ui->serverAddress->setEnabled(licences);
    ui->serverRefresh->setEnabled(operate && networkIdle);
    if (!licences && ui->tabs->currentWidget() == ui->licenceTab)
        ui->tabs->setCurrentWidget(ui->statusTab);
    ui->tabs->setTabEnabled(ui->tabs->indexOf(ui->licenceTab), licences);
    ui->localLicenceGroup->setVisible(licences);
    ui->licenceRefresh->setEnabled(licences);
    ui->counterRefresh->setEnabled(licences);
    ui->onlineButton->setEnabled(licences && networkIdle);
    ui->activateLicence->setEnabled(licences && networkIdle && localLicenceId > 1);
}

// Az első megjelenítés előtt a Qt állítja vissza a normál geometriát és az ablakállapotot.
void MainWindow::restoreWindowGeometry(const QByteArray &saved, Logger &logger)
{
    if (saved.isEmpty())
        return;
    if (!restoreGeometry(saved)) {
        logger.write(Logger::Level::Warning, "MainWindow", QStringLiteral("Saved window geometry could not be restored; using the default placement."));
        return;
    }

    fitRestoredGeometryToScreens();
    lastWindowGeometry = saveGeometry();
}

// Csak a már nem használható elhelyezést igazítja a jelenlegi monitorok munkaterületéhez.
void MainWindow::fitRestoredGeometryToScreens()
{
    const auto normal = normalGeometry();
    if (!normal.isValid())
        return;

    const int titleHeight = style()->pixelMetric(QStyle::PM_TitleBarHeight, nullptr, this);
    const auto frame = normal.adjusted(0, -titleHeight, 0, 0);
    QRegion desktop;
    const QScreen *target = QGuiApplication::primaryScreen();
    qint64 largestOverlap = 0;
    for (const auto *screen : QGuiApplication::screens()) {
        const auto area = screen->availableGeometry();
        desktop += area;
        const auto overlap = area.intersected(normal);
        const auto pixels = qint64(overlap.width()) * overlap.height();
        if (pixels > largestOverlap) {
            largestOverlap = pixels;
            target = screen;
        }
    }
    if (!target || (QRegion(frame) - desktop).isEmpty())
        return;

    const auto area = target->availableGeometry().adjusted(0, titleHeight, 0, 0);
    if (!area.isValid())
        return;
    const auto size = normal.size().boundedTo(area.size());
    const QPoint topLeft(qBound(area.x(), normal.x(), area.x() + area.width() - size.width()),
                         qBound(area.y(), normal.y(), area.y() + area.height() - size.height()));

    // A normál méretet javítjuk, majd szükség esetén visszaállítjuk a maximalizált állapotot.
    const auto state = windowState();
    if (state != Qt::WindowNoState)
        setWindowState(Qt::WindowNoState);
    setGeometry(QRect(topLeft, size));
    if (state != Qt::WindowNoState)
        setWindowState(state);
}

// Látható ablaknál az aktuális, rejtett ablaknál az utolsó eltárolt geometriát adja a leállítási kódnak.
QByteArray MainWindow::windowGeometryForSave() const
{
    return isVisible() ? saveGeometry() : lastWindowGeometry;
}

// Az elrejtés csak memóriába ment. A lemezre a közös leállítási útvonal ír.
void MainWindow::hideEvent(QHideEvent *event)
{
    if (!event->spontaneous())
        lastWindowGeometry = saveGeometry();
    QDialog::hideEvent(event);
}

void MainWindow::setTrayAvailable(bool available)
{
    trayAvailable = available;
}

// A tálcáról visszahozott ablaknál csak a minimalizált állapotot törli, a maximalizálást megőrzi.
void MainWindow::bringToFront()
{
    auto state = windowState();
    state.setFlag(Qt::WindowMinimized, false);
    setWindowState(state);
    show();
    raise();
    activateWindow();
}

// A valódi kilépés a tálcamenüből és az ablak Kilépés gombjáról is ide érkezik.
void MainWindow::quitApplication()
{
    if (quitting || confirmingQuit || !users.has(UserManager::Group::Operator))
        return;

    // A tálcamenüből is ugyanaz az egy megerősítő ablak nyílhat meg.
    const QScopedValueRollback<bool> confirmation(confirmingQuit, true);
    QMessageBox prompt(QMessageBox::Question, tr("Exit application"),
                       tr("Are you sure you want to close the application? Synchronization will stop if you exit."),
                       QMessageBox::Yes | QMessageBox::No, this);
    auto *exit = prompt.button(QMessageBox::Yes);
    auto *cancel = prompt.button(QMessageBox::No);
    exit->setText(tr("Yes"));
    cancel->setText(tr("No"));
    prompt.setDefaultButton(QMessageBox::No);
    prompt.setEscapeButton(cancel);
    prompt.exec();
    if (prompt.clickedButton() != exit)
        return;

    quitting = true;
    QCoreApplication::quit();
}

// Tálcaikon nélkül csak jóváhagyott kilépéskor zárjuk be az ablakot.
void MainWindow::closeEvent(QCloseEvent *event)
{
    if (quitting) {
        event->accept();
        return;
    }
    event->ignore();
    if (trayAvailable)
        hide();
    else
        QTimer::singleShot(0, this, &MainWindow::quitApplication);
}

// Az Escape által kezdeményezett bezárásra is az ablak bezárási szabálya érvényes.
void MainWindow::reject()
{
    close();
}

// A Qt nyelvváltási eseménye után a főablak, majd a nyelvjelzésre feliratkozó tálcamenü frissül.
void MainWindow::changeEvent(QEvent *event)
{
    QDialog::changeEvent(event);
    if (event->type() == QEvent::LanguageChange) {
        retranslateWindow();
        emit languageChanged();
    }
}

// A lista az aktív nyelvkódot követi. A tényleges váltást a nyelvi gomb indítja.
void MainWindow::syncLanguageSelection()
{
    const QSignalBlocker blocker(ui->language);
    ui->language->setCurrentIndex(ui->language->findData(languages.currentLanguage()));
}

// A Designer feliratai után az aktuális állapotokat is újrarajzolja, adatlekérés nélkül.
void MainWindow::retranslateWindow()
{
    ui->retranslateUi(this);
    if (sessionLog)
        sessionLog->setWindowTitle(ui->sessionLogButton->toolTip());
    ui->sessionUser->lineEdit()->setPlaceholderText(ui->sessionUser->accessibleName());
    syncLanguageSelection();
    renderSession();
    ui->logStatus->setVisible(!logError.isEmpty());
    if (!logError.isEmpty())
        ui->logStatus->setText(tr("Cannot open or write to webapp.log: %1").arg(logError));
    renderDatabaseStatus();
    renderServerStatus();
    renderLicenceCheckSchedule();
    renderNextLicenceCounterRead();
    if (!localMessage.isEmpty())
        ui->licenceStatus->setText(localMessage.text());
    if (!onlineMessage.isEmpty())
        ui->onlineStatus->setText(onlineMessage.text());
}

// Kicseréli a jelző ikonját és feliratát, egyben törli a korábbi hibaleírást.
void MainWindow::showConnection(QLabel *light, QLabel *status, const char *icon, const QString &message)
{
    light->setPixmap(QPixmap(QStringLiteral(":/icons/status_%1.png").arg(QString::fromLatin1(icon))));
    status->setText(message);
    status->setToolTip({});
}

// A státuszt és a késleltetett hibaüzenetet nyelvváltáskor az utolsó eredményből jeleníti meg.
void MainWindow::showDatabaseResult(DatabaseManager::Status status, const UiMessage &details)
{
    databaseStatus = status;
    databaseDetails = details;
    renderDatabaseStatus();
}

void MainWindow::renderDatabaseStatus()
{
    if (!databaseStatus)
        return;
    switch (*databaseStatus) {
    case DatabaseManager::Status::Connected:
        showConnection(ui->databaseLight, ui->databaseStatus, "green", tr("Connection succeeded."));
        break;
    case DatabaseManager::Status::DriverUnavailable:
        showConnection(ui->databaseLight, ui->databaseStatus, "red", tr("The QMYSQL driver could not be loaded."));
        break;
    case DatabaseManager::Status::OpenFailed:
        showConnection(ui->databaseLight, ui->databaseStatus, "red", tr("Connection failed."));
        ui->databaseStatus->setToolTip(databaseDetails.text());
        break;
    }
}

// A szerverjelző a tokenkérés technikai eredményét mutatja, a licenckód ettől külön jelenik meg.
void MainWindow::showServerResult(bool ok)
{
    serverStatus = ok ? ServerStatus::Connected : ServerStatus::Failed;
    renderServerStatus();
}

// A kapcsolatpróba állapotából választ ikont és feliratot. A részleteket szükség esetén a tooltip mutatja.
void MainWindow::renderServerStatus()
{
    switch (serverStatus) {
    case ServerStatus::Unchecked:
        break;
    case ServerStatus::Connecting:
        showConnection(ui->serverLight, ui->serverStatus, "yellow", tr("Connecting…"));
        break;
    case ServerStatus::Connected:
        showConnection(ui->serverLight, ui->serverStatus, "green", tr("HTTPS connection established."));
        break;
    case ServerStatus::Failed:
        showConnection(ui->serverLight, ui->serverStatus, "red", tr("Token request failed."));
        break;
    case ServerStatus::NotStarted:
        showConnection(ui->serverLight, ui->serverStatus, "yellow", tr("The server check did not start."));
        ui->serverStatus->setToolTip(serverDetails.text());
        break;
    }
}

// Kézi HTTPS-művelet idejére letiltja a szerverpróbát és az online licencellenőrzést.
void MainWindow::setNetworkBusy(bool busy)
{
    manualNetworkBusy = busy;
    applyPermissions();
    if (busy) {
        serverStatus = ServerStatus::Connecting;
        renderServerStatus();
    }
}

// Az online üzenet fordítási műveletét is megőrzi az újrafordításhoz.
void MainWindow::showOnlineMessage(const UiMessage &message)
{
    onlineMessage = message;
    ui->onlineStatus->setText(onlineMessage.text());
}

void MainWindow::resetLocalLicence()
{
    localLicenceId = 0;
    ui->activateLicence->setEnabled(false);
    ui->localSerial->clear();
    ui->localDate->clear();
    ui->localServerCode->clear();
    ui->localClientCode->clear();
    localMessage = {};
    ui->licenceStatus->setText(tr("Not loaded yet."));
}

// Az utolsó sikeres adatbázis-olvasásból képez feliratot, valós idejű visszaszámlálás nélkül.
void MainWindow::renderLicenceCheckSchedule()
{
    QString message;
    if (!licenceCheckMinutes) {
        message = tr("Time until licence check is unavailable.");
    } else if (licenceCheckRequired) {
        message = tr("Licence check required");
    } else {
        const int hours = int(*licenceCheckMinutes / 60);
        const int minutes = int(*licenceCheckMinutes % 60);
        QString duration;
        if (hours > 0)
            duration = tr("%n hour(s)", nullptr, hours);
        if (minutes > 0) {
            if (!duration.isEmpty())
                duration += QLatin1Char(' ');
            duration += tr("%n minute(s)", nullptr, minutes);
        }
        message = tr("Next licence check: in %1").arg(duration);
    }
    ui->schedule->setText(message);
    ui->schedule->setToolTip(message);
}

// Az időzítő jelzését helyi időben mutatja. Nyelvváltáskor csak a felirat frissül.
void MainWindow::renderNextLicenceCounterRead()
{
    const auto text = nextLicenceCounterRead.isValid()
        ? tr("Next database check: %1").arg(nextLicenceCounterRead.toLocalTime().toString(QStringLiteral("HH:mm:ss")))
        : tr("No check scheduled");
    ui->nextCounterRead->setText(text);
    ui->nextCounterRead->setToolTip(text);
}

// A LicenceManager jeléből a kódokat változtatás nélkül írja a meglévő mezőkbe.
void MainWindow::showLocalLicence(const Licence &licence)
{
    localLicenceId = licence.id;
    ui->localSerial->setText(licence.serial);
    ui->localDate->setText(licence.checkedAt);
    ui->localServerCode->setText(licence.serverCode);
    ui->localClientCode->setText(licence.clientCode);
    localMessage = UiMessage([emptyKey = licence.serial.trimmed().isEmpty(), status = licence.status] {
        return emptyKey ? tr("The local licence key is empty.") : localLicenceStatus(status);
    });
    ui->licenceStatus->setText(localMessage.text());
    applyPermissions();
}

// A tárolt azonosítókat érintetlenül hagyja, csak az ismert állapotok feliratát fordítja.
QString MainWindow::localLicenceStatus(const QString &status)
{
    if (status == QStringLiteral("VALIDATED"))
        return tr("Validated");
    if (status == QStringLiteral("UNVALIDATED"))
        return tr("Not validated");
    if (status == QStringLiteral("UNREGISTERED"))
        return tr("Not registered");
    if (status == QStringLiteral("INVALID"))
        return tr("Expired / Invalid");
    if (status == QStringLiteral("DEMO"))
        return tr("Demo");
    return status.isEmpty() ? tr("Unknown") : status;
}
