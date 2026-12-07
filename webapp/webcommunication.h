//====================================================================================
//
// Belenus WebApp alkalmazas (c) Bikfalvi Tamas
//
//====================================================================================

#pragma once

#include "uimessage.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QUrl>

#include <functional>
#include <optional>

class Logger;

// A HTTPS és a közös tokenprotokoll technikai rétege. Az üzleti válaszokat a hívó értelmezi.
class WebCommunication {
public:
    // A GET technikai eredménye. HTTP-státusz hálózati hiba esetén hiányozhat.
    struct Response {
        std::optional<int> status;
        QNetworkReply::NetworkError networkError;
        QString errorMessage;
        QString certificateErrors;
        QByteArray contentType;
        QByteArray body;

        QString statusText() const;
        bool tlsFailed() const;
    };

    // Siker esetén a token, hiba esetén a felületen újrafordítható üzenet használható.
    struct TokenResult {
        bool ok;
        QString value;
        UiMessage error;
    };

    explicit WebCommunication(Logger &logger);
    void shutdown();

    // Az eredménykezelő csak a context élettartama alatt hívható.
    void get(const QUrl &url, QObject *context, std::function<void(const Response &)> finished);
    void requestToken(const QUrl &server, QObject *context, std::function<void(const TokenResult &)> finished);
    static QUrl endpoint(QUrl server, const QString &file);

private:
    static TokenResult parseToken(const Response &response);

    Logger &logger;
    QNetworkAccessManager network;
    bool stopping = false;
};
