//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#pragma once

#include <QString>

class QByteArray;
class Logger;

// A diagnosztikai fájlokat az EXE mellett, az ablakgeometriát a felhasználó helyi alkalmazásadatai között kezeli.
class FileManager {
public:
    QString applicationFilePath(const QString &name) const;
    bool save(const QString &path, const QByteArray &body, QString &error) const;
    QByteArray loadWindowGeometry(Logger &logger) const;
    void saveWindowGeometry(const QByteArray &geometry, Logger &logger) const;
};
