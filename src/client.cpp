#include "client.h"

#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Discogs {
namespace {
constexpr auto CacheKiB   = 16 * 1024;
constexpr auto MaxRetries = 3;
constexpr auto TimeoutMs  = 30000;
// Discogs asks every client to identify itself
constexpr auto UserAgent = "fooyin-discogs/0.3";

bool sameOrigin(const QUrl& a, const QUrl& b)
{
    return a.scheme() == b.scheme() && a.host() == b.host() && a.port() == b.port();
}
} // namespace

Client::Client(std::shared_ptr<QNetworkAccessManager> network, QObject* parent)
    : QObject{parent}
    , m_network{std::move(network)}
    , m_baseUrl{u"https://api.discogs.com"_s}
    , m_cache{CacheKiB}
{ }

void Client::setToken(const QString& token)
{
    if(token.trimmed() != m_token) {
        m_token = token.trimmed();
        clearCache();
    }
}

QString Client::token() const
{
    return m_token;
}

bool Client::hasToken() const
{
    return !m_token.isEmpty();
}

void Client::setBaseUrl(const QUrl& url)
{
    m_baseUrl = url;
}

void Client::clearCache()
{
    m_cache.clear();
}

bool Client::canSpare(const QString& path, int reserve) const
{
    QUrl url{m_baseUrl};
    url.setPath(url.path() + path);
    if(m_cache.contains(url)) {
        return true;
    }
    if(m_busy || !m_queue.isEmpty()) {
        return false;
    }
    if(m_remaining < 0) {
        return true;
    }
    // The limit is a moving one-minute window, so about one request comes back each second
    return m_remaining + static_cast<int>(m_remainingAge.elapsed() / 1000) >= reserve;
}

void Client::get(const QString& path, const QUrlQuery& query, QObject* context, JsonHandler handler)
{
    QUrl url{m_baseUrl};
    url.setPath(url.path() + path);
    url.setQuery(query);

    enqueue({.url     = url,
             .context = context,
             .handler = [handler = std::move(handler)](const QByteArray& data, const QString& error) {
                 if(!error.isEmpty()) {
                     handler({}, error);
                     return;
                 }
                 const QJsonDocument doc = QJsonDocument::fromJson(data);
                 if(!doc.isObject()) {
                     handler({}, Client::tr("Discogs sent an unreadable response"));
                     return;
                 }
                 handler(doc.object(), {});
             }});
}

void Client::download(const QUrl& url, QObject* context, DataHandler handler)
{
    if(url.scheme() != "https"_L1 && !sameOrigin(url, m_baseUrl)) {
        handler({}, tr("Refusing to download from %1").arg(url.toDisplayString()));
        return;
    }
    enqueue({.url = url, .context = context, .handler = std::move(handler)});
}

void Client::enqueue(Request request)
{
    m_queue.enqueue(std::move(request));
    sendNext();
}

void Client::sendNext()
{
    while(!m_busy && !m_queue.isEmpty()) {
        Request request = m_queue.dequeue();
        if(!request.context) {
            continue;
        }
        if(const QByteArray* cached = m_cache.object(request.url)) {
            const QByteArray data = *cached;
            // Deliver from the event loop so callers never re-enter themselves
            QTimer::singleShot(0, request.context.data(),
                               [handler = request.handler, data] { handler(data, {}); });
            continue;
        }

        QNetworkRequest req{request.url};
        req.setHeader(QNetworkRequest::UserAgentHeader, QString::fromLatin1(UserAgent));
        req.setTransferTimeout(TimeoutMs);
        if(sameOrigin(request.url, m_baseUrl)) {
            if(!m_token.isEmpty()) {
                req.setRawHeader("Authorization", "Discogs token=" + m_token.toUtf8());
            }
            // Never let a redirect carry the token elsewhere
            req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::SameOriginRedirectPolicy);
        }

        m_busy               = true;
        QNetworkReply* reply = m_network->get(req);
        QObject::connect(reply, &QNetworkReply::finished, this,
                         [this, reply, request = std::move(request)] { finished(reply, request); });
    }
}

void Client::finished(QNetworkReply* reply, Request request)
{
    reply->deleteLater();

    const int status          = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool isApi          = sameOrigin(request.url, m_baseUrl);
    const QByteArray data     = reply->readAll();
    const QByteArray remaining = reply->rawHeader("X-Discogs-Ratelimit-Remaining");

    if(isApi && !remaining.isEmpty()) {
        m_remaining = remaining.toInt();
        m_remainingAge.start();
    }
    if(status == 429) {
        m_remaining = 0;
        m_remainingAge.start();
    }

    if(status == 429 && request.attempts < MaxRetries) {
        const int seconds = std::clamp(reply->rawHeader("Retry-After").toInt(), 0, 120);
        const int wait    = seconds > 0 ? seconds : 20;
        ++request.attempts;
        m_queue.prepend(std::move(request));
        Q_EMIT rateLimited(wait);
        QTimer::singleShot(wait * 1000, this, [this] {
            m_busy = false;
            sendNext();
        });
        return;
    }

    QString error;
    if(status == 401) {
        error = tr("Discogs rejected the request. Check the access token in the plugin settings.");
    }
    else if(status == 404) {
        error = tr("Not found on Discogs");
    }
    else if(reply->error() != QNetworkReply::NoError) {
        error = reply->errorString();
    }
    else {
        m_cache.insert(request.url, new QByteArray{data}, static_cast<int>(data.size() / 1024) + 1);
    }

    if(request.context) {
        request.handler(data, error);
    }

    // Pause when the window is nearly used up (the limit is per minute)
    const int delay = isApi && !remaining.isEmpty() && remaining.toInt() <= 1 ? 3000 : 0;
    QTimer::singleShot(delay, this, [this] {
        m_busy = false;
        sendNext();
    });
}
} // namespace Discogs
