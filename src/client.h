#pragma once

#include <QCache>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QQueue>
#include <QUrl>
#include <QUrlQuery>

#include <functional>
#include <memory>

class QNetworkAccessManager;
class QNetworkReply;

namespace Discogs {
/*!
 * Discogs API client. Requests are sent one at a time, respect the rate limit
 * and are cached in memory.
 */
class Client : public QObject
{
    Q_OBJECT

public:
    using JsonHandler = std::function<void(const QJsonObject& json, const QString& error)>;
    using DataHandler = std::function<void(const QByteArray& data, const QString& error)>;

    explicit Client(std::shared_ptr<QNetworkAccessManager> network, QObject* parent = nullptr);

    void setToken(const QString& token);
    [[nodiscard]] QString token() const;
    [[nodiscard]] bool hasToken() const;
    //! Points the client at a different server, for testing
    void setBaseUrl(const QUrl& url);
    void clearCache();

    /*!
     * Whether a background request for @p path could go out now without delaying anything the user asked for:
     * it is cached, or nothing else is queued and at least @p reserve requests of the per-minute limit are left.
     */
    [[nodiscard]] bool canSpare(const QString& path, int reserve) const;

    //! @p handler is not called if @p context is destroyed first
    void get(const QString& path, const QUrlQuery& query, QObject* context, JsonHandler handler);
    //! Image download. The API token is only sent to the API host.
    void download(const QUrl& url, QObject* context, DataHandler handler);

Q_SIGNALS:
    void rateLimited(int seconds);

private:
    struct Request
    {
        QUrl url;
        QPointer<QObject> context;
        DataHandler handler;
        int attempts{0};
    };

    void enqueue(Request request);
    void sendNext();
    void finished(QNetworkReply* reply, Request request);

    std::shared_ptr<QNetworkAccessManager> m_network;
    QUrl m_baseUrl;
    QString m_token;
    QQueue<Request> m_queue;
    QCache<QUrl, QByteArray> m_cache;
    bool m_busy{false};
    //! Last X-Discogs-Ratelimit-Remaining seen, and when; -1 before the first reply
    int m_remaining{-1};
    QElapsedTimer m_remainingAge;
};
} // namespace Discogs
