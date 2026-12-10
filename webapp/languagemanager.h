//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#pragma once

#include <QTranslator>

#include <memory>

class Logger;
class UserManager;

// A Belenus nyelvi beállítását olvassa, és a WebApp saját fordítóját tartja életben.
class LanguageManager {
public:
    explicit LanguageManager(Logger &logger);
    static QString selectedLanguage(Logger *logger = nullptr);
    void install();
    // A kézi választás csak a futó példányra érvényes.
    bool changeLanguage(const QString &language, const UserManager &users);
    QString currentLanguage() const;

private:
    bool setLanguage(const QString &language);

    Logger &logger;
    std::unique_ptr<QTranslator> translator;
    QString activeLanguage = QStringLiteral("en");
};
