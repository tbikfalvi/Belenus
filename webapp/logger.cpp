//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#include "logger.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>

// Az EXE melletti naplóhoz fűz hozzá. A hiba a felületen is megjeleníthető.
bool Logger::open()
{
    file.setFileName(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("webapp.log")));
    if (file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        return true;
    lastError = file.errorString();
    return false;
}

const char *Logger::levelName(Level level)
{
    switch (level) {
    case Level::None: return "NONE";
    case Level::Error: return "ERROR";
    case Level::Warning: return "WARNING";
    case Level::Info: return "INFO";
    case Level::Debug: return "DEBUG";
    }
    return "INVALID";
}

// Mindkét kimenetre ugyanaz a szűrés érvényes: NONE mindent tilt, DEBUG minden eseményt átenged.
// A fájlt minden rekord után lemezre ürítjük, írási hiba után bezárjuk.
void Logger::write(Level level, const char *component, const QString &event, const QString &sessionEvent)
{
    if (level == Level::None || level > threshold)
        return;
    const auto prefix = QStringLiteral("%1 [%2] [%3] ")
                          .arg(QDateTime::currentDateTime().toString(Qt::ISODateWithMs),
                               QString::fromLatin1(levelName(level)), QString::fromLatin1(component));
    if (file.isOpen()) {
        const auto data = (prefix + event + QLatin1Char('\n')).toUtf8();
        if (file.write(data) != data.size() || !file.flush()) {
            lastError = file.errorString();
            file.close();
        }
    }
    // A részletes változat csak a futás memóriájába és a jogosultsággal védett nézetbe kerül.
    const auto line = prefix + (sessionEvent.isNull() ? event : sessionEvent);
    lines.append(line);
    emit lineAdded(line);
}

const QString &Logger::error() const
{
    return lastError;
}
