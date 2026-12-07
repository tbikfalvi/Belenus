//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#include "filemanager.h"

#include "logger.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

namespace {

// Az útvonal a main() által megadott szervezet- és alkalmazásnévből képződik.
QString windowSettingsDirectory()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
}

const auto geometryKey = QStringLiteral("MainWindow/geometry");

} // namespace

// Az EXE könyvtárához viszonyít, így az indító munkakönyvtárától független.
QString FileManager::applicationFilePath(const QString &name) const
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(name);
}

// A path célfájlt a body változatlan bájtjaival cseréli le.
// Sikertelen mentéskor false értéket és az error paraméterben fájlhibát ad vissza.
bool FileManager::save(const QString &path, const QByteArray &body, QString &error) const
{
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly) && file.write(body) == body.size() && file.commit())
        return true;
    error = file.errorString();
    return false;
}

// A felhasználó helyi alkalmazásadat-könyvtárából olvas, a fájl hiánya normális első indításkor.
QByteArray FileManager::loadWindowGeometry(Logger &logger) const
{
    const auto directory = windowSettingsDirectory();
    if (directory.isEmpty()) {
        logger.write(Logger::Level::Warning, "FileManager", QStringLiteral("Local application data path unavailable; window geometry not restored."));
        return {};
    }

    QSettings settings(QDir(directory).filePath(QStringLiteral("window.ini")), QSettings::IniFormat);
    const auto geometry = settings.value(geometryKey).toByteArray();
    if (settings.status() != QSettings::NoError) {
        logger.write(Logger::Level::Warning, "FileManager", QStringLiteral("Could not read window.ini (QSettings status %1).").arg(settings.status()));
        return {};
    }
    return geometry;
}

// A Qt saját bájttömbjét írja a helyi INI-fájlba, és leállás előtt szinkronizálja a lemezre.
void FileManager::saveWindowGeometry(const QByteArray &geometry, Logger &logger) const
{
    if (geometry.isEmpty())
        return;
    const auto directory = windowSettingsDirectory();
    if (directory.isEmpty() || !QDir().mkpath(directory)) {
        logger.write(Logger::Level::Error, "FileManager", QStringLiteral("Could not prepare the local directory for window.ini."));
        return;
    }

    QSettings settings(QDir(directory).filePath(QStringLiteral("window.ini")), QSettings::IniFormat);
    settings.setValue(geometryKey, geometry);
    settings.sync();
    if (settings.status() != QSettings::NoError)
        logger.write(Logger::Level::Error, "FileManager", QStringLiteral("Could not save window.ini (QSettings status %1).").arg(settings.status()));
}
