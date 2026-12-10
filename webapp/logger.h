//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#pragma once

#include <QFile>
#include <QObject>
#include <QStringList>

// Az alkalmazás közös fájlnaplója. A hívók csak naplózható eseményadatokat adnak át.
// A fájlhibát megőrzi a főablak számára, hogy a hibajelzéshez ne kelljen működő napló.
class Logger : public QObject {
    Q_OBJECT

public:
    // A WebSync cSeverity és a mentett LogLevel értékeivel kompatibilis.
    enum class Level { None = 1, Error = 2, Warning = 3, Info = 4, Debug = 5 };
    static const char *levelName(Level level);
    Level level() const { return threshold; }
    void setLevel(Level level) { threshold = level; }
    bool open();
    void write(Level level, const char *component, const QString &event, const QString &sessionEvent = {});
    const QString &error() const;
    const QStringList &sessionLines() const { return lines; }

signals:
    void lineAdded(const QString &line);

private:
    Level threshold = Level::Debug;
    QFile file;
    QString lastError;
    QStringList lines;
};
