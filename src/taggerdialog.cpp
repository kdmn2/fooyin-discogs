#include "taggerdialog.h"

#include "client.h"
#include "core/mapping.h"
#include "core/matcher.h"
#include "trackadapter.h"

#include <core/library/musiclibrary.h>
#include <utils/settings/settingsmanager.h>

#include <QBuffer>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSplitter>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace Discogs {
namespace {
constexpr auto IdRole      = Qt::UserRole;
constexpr auto KindRole    = Qt::UserRole + 1;
//! Set once a release row's track count is queued or shown
constexpr auto CountRole   = Qt::UserRole + 2;
constexpr auto TracksColumn = 3;
// Requests of the per-minute limit kept back from track counts for what the user asks for
constexpr auto CountReserve = 15;
constexpr auto PerPage     = 100;
// Prolific artists have thousands of entries; versions of one master rarely pass a few hundred
constexpr auto MaxArtistPages  = 30;
constexpr auto MaxVersionPages = 10;
constexpr qint64 SearchHit = -1;

enum Kind
{
    ReleaseItem = 0,
    MasterItem,
    Placeholder,
};

QString duration(int secs)
{
    return secs > 0 ? u"%1:%2"_s.arg(secs / 60).arg(secs % 60, 2, 10, QChar{u'0'}) : QString{};
}

QString display(const QStringList& values)
{
    return values.join(u"; "_s);
}

QTreeWidget* createTree(const QStringList& headers, QWidget* parent)
{
    auto* tree = new QTreeWidget(parent);
    tree->setHeaderLabels(headers);
    tree->setUniformRowHeights(true);
    tree->setAlternatingRowColors(true);
    return tree;
}

QTreeWidgetItem* releaseItem(const QJsonObject& json, Kind kind, const QString& title, const QString& year,
                             const QString& format, const QString& label, const QString& catno,
                             const QString& country)
{
    // Discogs gives "0" when the year is unknown
    auto* item = new QTreeWidgetItem(
        {title, year == "0"_L1 ? QString{} : year, format, QString{}, label, catno, country});
    item->setTextAlignment(TracksColumn, Qt::AlignRight | Qt::AlignVCenter);
    item->setData(0, IdRole, json.value("id"_L1).toInteger());
    item->setData(0, KindRole, kind);
    item->setToolTip(0, title);
    item->setToolTip(2, format);
    return item;
}

void addPlaceholder(QTreeWidgetItem* item)
{
    auto* child = new QTreeWidgetItem(item, {TaggerDialog::tr("Loading…")});
    child->setData(0, KindRole, Placeholder);
}

QString joinArray(const QJsonValue& value)
{
    QStringList out;
    for(const auto& item : value.toArray()) {
        out.append(item.toString());
    }
    out.removeDuplicates();
    return out.join(u", "_s);
}

QString safeFileName(QString name, const QString& fallback)
{
    static const QRegularExpression illegal{u"[/\\\\:*?\"<>|\\x00-\\x1f]"_s};
    name.replace(illegal, u"_"_s);
    while(name.startsWith(u'.')) {
        name.remove(0, 1);
    }
    return name.isEmpty() ? fallback : name;
}

struct ImageType
{
    QString mime;
    QString suffix;
};

std::optional<ImageType> imageType(const QByteArray& data)
{
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    const QByteArray format = QImageReader{&buffer}.format();
    if(format == "jpeg") {
        return ImageType{u"image/jpeg"_s, u"jpg"_s};
    }
    if(format == "png") {
        return ImageType{u"image/png"_s, u"png"_s};
    }
    return {};
}

//! Returns false only if a file should have been written and could not be
bool saveImage(const QStringList& dirs, const QString& baseName, const QByteArray& data, bool overwrite)
{
    const auto type = imageType(data);
    if(!type) {
        return false;
    }
    bool ok{true};
    for(const QString& dir : dirs) {
        const QString path = QDir{dir}.filePath(baseName + u'.' + type->suffix);
        if(!overwrite && QFileInfo::exists(path)) {
            continue;
        }
        QSaveFile file{path};
        ok = file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit() && ok;
    }
    return ok;
}
} // namespace

TaggerDialog::TaggerDialog(Client* client, Fooyin::MusicLibrary* library, Fooyin::SettingsManager* settings,
                           const Fooyin::TrackList& tracks, std::function<void()> openSettings, QWidget* parent)
    : QDialog{parent}
    , m_client{client}
    , m_library{library}
    , m_settings{settings}
    , m_openSettings{std::move(openSettings)}
    , m_config{loadConfig(*settings)}
    , m_tracks{tracks}
    , m_searchContext{std::make_unique<QObject>()}
    , m_artistContext{std::make_unique<QObject>()}
{
    setWindowTitle(tr("Discogs Tagger"));

    m_pages = new QStackedWidget(this);
    m_pages->addWidget(createFindPage());
    m_pages->addWidget(createMatchPage());
    m_pages->addWidget(createPreviewPage());

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    m_status->setTextFormat(Qt::PlainText);

    auto* configure = new QPushButton(tr("Settings…"), this);
    m_back          = new QPushButton(tr("Back"), this);
    m_next          = new QPushButton(tr("Next"), this);
    m_close         = new QPushButton(tr("Cancel"), this);
    for(auto* button : {configure, m_back, m_next, m_close}) {
        // Return in a text field must not press a button
        button->setAutoDefault(false);
    }

    QObject::connect(configure, &QPushButton::clicked, this, [this] {
        m_openSettings();
        m_config = loadConfig(*m_settings);
        if(m_pages->currentIndex() == Preview) {
            fetchExtraData([this] { buildPreview(); });
        }
    });
    QObject::connect(m_back, &QPushButton::clicked, this,
                     [this] { setPage(static_cast<Page>(m_pages->currentIndex() - 1)); });
    QObject::connect(m_next, &QPushButton::clicked, this, &TaggerDialog::next);
    QObject::connect(m_close, &QPushButton::clicked, this, &QDialog::reject);
    QObject::connect(m_client, &Client::rateLimited, this, [this](int seconds) {
        setStatus(tr("Discogs rate limit reached, retrying in %1 s…").arg(seconds));
    });

    auto* buttons = new QHBoxLayout();
    buttons->addWidget(configure);
    buttons->addStretch();
    buttons->addWidget(m_back);
    buttons->addWidget(m_next);
    buttons->addWidget(m_close);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(m_pages, 1);
    layout->addWidget(m_status);
    layout->addLayout(buttons);
    resize(1000, 640);
    setPage(Find);

    if(!m_client->hasToken()) {
        setStatus(tr("No Discogs access token is set. Add one in Settings, then search."));
    }
    else if(m_config.autoSearch && !m_artistEdit->text().isEmpty()) {
        search();
    }
}

QWidget* TaggerDialog::createFindPage()
{
    auto* page = new QWidget(this);

    const Fooyin::Track first = m_tracks.empty() ? Fooyin::Track{} : m_tracks.front();
    QString artist            = first.albumArtists().value(0, first.artists().value(0));
    if(artist.compare("Various Artists"_L1, Qt::CaseInsensitive) == 0) {
        artist = u"Various"_s;
    }

    m_artistEdit = new QLineEdit(artist, page);
    m_albumEdit  = new QLineEdit(first.album(), page);
    m_artistEdit->setPlaceholderText(tr("Artist"));
    m_albumEdit->setPlaceholderText(tr("Release title"));
    auto* searchButton = new QPushButton(tr("Search"), page);
    searchButton->setAutoDefault(false);

    m_artistList = new QListWidget(page);
    m_filterEdit = new QLineEdit(page);
    m_filterEdit->setPlaceholderText(tr("Filter releases (title, year, format, label, catalogue number, country)"));
    m_releaseTree = createTree(
        {tr("Title"), tr("Year"), tr("Format"), tr("Tracks"), tr("Label"), tr("Catalogue #"), tr("Country")},
        page);
    m_releaseTree->header()->resizeSection(0, 280);
    m_releaseTree->header()->resizeSection(1, 60);
    m_releaseTree->header()->resizeSection(2, 160);
    m_releaseTree->header()->resizeSection(TracksColumn, 55);
    m_releaseTree->headerItem()->setToolTip(
        TracksColumn, tr("Tracks on the release, counted as the tagger will match them. Bold when it equals the "
                         "number of selected files."));

    // Counts need a request per release, so only rows that come into view are fetched
    m_countTimer = new QTimer(this);
    m_countTimer->setSingleShot(true);
    m_countTimer->setInterval(200);
    m_countRetry = new QTimer(this);
    m_countRetry->setSingleShot(true);
    m_countRetry->setInterval(1000);
    QObject::connect(m_countRetry, &QTimer::timeout, this, &TaggerDialog::fetchNextTrackCount);
    QObject::connect(m_countTimer, &QTimer::timeout, this, &TaggerDialog::requestTrackCounts);
    QObject::connect(m_releaseTree->verticalScrollBar(), &QScrollBar::valueChanged, m_countTimer,
                     qOverload<>(&QTimer::start));
    QObject::connect(m_releaseTree, &QTreeWidget::itemExpanded, m_countTimer, qOverload<>(&QTimer::start));

    const qint64 stored = commonReleaseId(m_tracks);
    m_idEdit            = new QLineEdit(stored > 0 ? QString::number(stored) : QString{}, page);
    m_idEdit->setPlaceholderText(tr("Release ID or release page URL"));
    auto* webButton = new QPushButton(tr("View on Discogs"), page);
    webButton->setAutoDefault(false);

    auto* releases       = new QWidget(page);
    auto* releasesLayout = new QVBoxLayout(releases);
    releasesLayout->setContentsMargins({});
    releasesLayout->addWidget(m_filterEdit);
    releasesLayout->addWidget(m_releaseTree);

    auto* splitter = new QSplitter(page);
    splitter->addWidget(m_artistList);
    splitter->addWidget(releases);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({220, 760});

    auto* top = new QHBoxLayout();
    top->addWidget(m_artistEdit);
    top->addWidget(m_albumEdit);
    top->addWidget(searchButton);

    auto* bottom = new QHBoxLayout();
    bottom->addWidget(new QLabel(tr("Release:"), page));
    bottom->addWidget(m_idEdit, 1);
    bottom->addWidget(webButton);

    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins({});
    layout->addLayout(top);
    layout->addWidget(splitter, 1);
    layout->addLayout(bottom);

    QObject::connect(searchButton, &QPushButton::clicked, this, &TaggerDialog::search);
    QObject::connect(m_artistEdit, &QLineEdit::returnPressed, this, &TaggerDialog::search);
    QObject::connect(m_albumEdit, &QLineEdit::returnPressed, this, &TaggerDialog::search);
    QObject::connect(m_idEdit, &QLineEdit::returnPressed, this, &TaggerDialog::next);
    QObject::connect(m_idEdit, &QLineEdit::textChanged, this, &TaggerDialog::updateButtons);
    QObject::connect(m_filterEdit, &QLineEdit::textChanged, this, &TaggerDialog::applyFilter);
    QObject::connect(m_artistList, &QListWidget::currentItemChanged, this, [this](QListWidgetItem* item) {
        if(item) {
            showArtist(item->data(IdRole).toLongLong());
        }
    });
    QObject::connect(m_releaseTree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        if(item && item->data(0, KindRole).toInt() == ReleaseItem) {
            m_idEdit->setText(item->data(0, IdRole).toString());
        }
    });
    QObject::connect(m_releaseTree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        if(item->data(0, KindRole).toInt() == ReleaseItem) {
            next();
        }
    });
    QObject::connect(m_releaseTree, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) {
        if(item->data(0, KindRole).toInt() == MasterItem && item->childCount() == 1
           && item->child(0)->data(0, KindRole).toInt() == Placeholder) {
            ++m_listLoads;
            loadVersions(item, 1);
        }
    });
    QObject::connect(webButton, &QPushButton::clicked, this, [this] {
        const auto* item = m_releaseTree->currentItem();
        if(item && item->data(0, KindRole).toInt() == MasterItem) {
            QDesktopServices::openUrl(
                QUrl{u"https://www.discogs.com/master/%1"_s.arg(item->data(0, IdRole).toLongLong())});
        }
        else if(const qint64 id = parseReleaseId(m_idEdit->text()); id > 0) {
            QDesktopServices::openUrl(QUrl{u"https://www.discogs.com/release/%1"_s.arg(id)});
        }
    });

    return page;
}

QWidget* TaggerDialog::createMatchPage()
{
    auto* page     = new QWidget(this);
    m_releaseLabel = new QLabel(page);
    m_releaseLabel->setTextFormat(Qt::PlainText);
    m_releaseLabel->setWordWrap(true);

    m_releaseTracks = createTree({tr("Position"), tr("Discogs track"), tr("Length")}, page);
    m_fileTracks    = createTree({tr("File"), tr("Length")}, page);
    for(auto* tree : {m_releaseTracks, m_fileTracks}) {
        tree->setRootIsDecorated(false);
        tree->header()->setStretchLastSection(false);
    }
    m_releaseTracks->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_fileTracks->header()->setSectionResizeMode(0, QHeaderView::Stretch);

    auto* up     = new QPushButton(tr("Move file up"), page);
    auto* down   = new QPushButton(tr("Move file down"), page);
    auto* remove = new QPushButton(tr("Don't tag file"), page);
    auto* reset  = new QPushButton(tr("Match again"), page);
    auto* buttons = new QHBoxLayout();
    for(auto* button : {up, down, remove, reset}) {
        button->setAutoDefault(false);
        buttons->addWidget(button);
    }
    buttons->addStretch();

    auto* splitter = new QSplitter(page);
    splitter->addWidget(m_releaseTracks);
    splitter->addWidget(m_fileTracks);
    splitter->setSizes({500, 500});

    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins({});
    layout->addWidget(m_releaseLabel);
    layout->addWidget(splitter, 1);
    layout->addLayout(buttons);

    QObject::connect(up, &QPushButton::clicked, this, [this] { moveFile(-1); });
    QObject::connect(down, &QPushButton::clicked, this, [this] { moveFile(1); });
    QObject::connect(remove, &QPushButton::clicked, this, &TaggerDialog::removeFile);
    QObject::connect(reset, &QPushButton::clicked, this, &TaggerDialog::autoMatch);

    return page;
}

QWidget* TaggerDialog::createPreviewPage()
{
    m_previewTree = createTree({tr("Tag / file"), tr("Current value"), tr("New value")}, this);
    m_previewTree->header()->resizeSection(0, 320);
    m_previewTree->header()->resizeSection(1, 320);
    QObject::connect(m_previewTree, &QTreeWidget::itemChanged, this, &TaggerDialog::updateButtons);
    return m_previewTree;
}

void TaggerDialog::setPage(Page page)
{
    m_pages->setCurrentIndex(page);
    setStatus({});
    updateButtons();
}

void TaggerDialog::setStatus(const QString& text)
{
    m_status->setText(text);
}

void TaggerDialog::updateButtons()
{
    if(!m_next) {
        return;
    }
    const int page = m_pages->currentIndex();
    m_back->setEnabled(page > Find && !m_writing && !m_loading);
    m_close->setEnabled(!m_writing);
    m_next->setText(page == Preview ? tr("Write tags") : tr("Next"));

    bool enabled = !m_loading && !m_writing;
    if(page == Find) {
        enabled = enabled && parseReleaseId(m_idEdit->text()) > 0;
    }
    else if(page == Match) {
        enabled = enabled && std::ranges::any_of(m_fileOrder, [](int file) { return file >= 0; });
    }
    else {
        bool checked = m_config.saveAlbumArt || m_config.embedAlbumArt || m_config.saveArtistArt;
        for(int i{0}; i < m_previewTree->topLevelItemCount(); ++i) {
            checked = checked || m_previewTree->topLevelItem(i)->checkState(0) == Qt::Checked;
        }
        enabled = enabled && checked;
    }
    m_next->setEnabled(enabled);
}

void TaggerDialog::search()
{
    const QString artist = m_artistEdit->text().trimmed();
    const QString album  = m_albumEdit->text().trimmed();
    if(artist.isEmpty() && album.isEmpty()) {
        return;
    }

    m_searchContext = std::make_unique<QObject>();
    m_artistContext = std::make_unique<QObject>();
    resetTrackCounts();
    m_artistList->clear();
    m_releaseTree->clear();
    m_filterEdit->clear();
    setStatus(tr("Searching…"));

    auto* context = m_searchContext.get();

    auto* hits = new QListWidgetItem(tr("Matching releases"), m_artistList);
    hits->setData(IdRole, SearchHit);
    m_artistList->setCurrentItem(hits);

    if(!artist.isEmpty()) {
        QUrlQuery query;
        query.addQueryItem(u"type"_s, u"artist"_s);
        query.addQueryItem(u"q"_s, QString::fromLatin1(QUrl::toPercentEncoding(artist)));
        query.addQueryItem(u"per_page"_s, u"50"_s);
        m_client->get(u"/database/search"_s, query, context, [this](const QJsonObject& json, const QString& error) {
            if(!error.isEmpty()) {
                setStatus(error);
                return;
            }
            for(const auto& value : json.value("results"_L1).toArray()) {
                const QJsonObject result = value.toObject();
                auto* item = new QListWidgetItem(result.value("title"_L1).toString(), m_artistList);
                item->setData(IdRole, result.value("id"_L1).toInteger());
            }
        });
    }
}

void TaggerDialog::showArtist(qint64 artistId)
{
    m_artistContext = std::make_unique<QObject>();
    resetTrackCounts();
    m_releaseTree->clear();
    setStatus(tr("Loading releases…"));

    if(artistId != SearchHit) {
        ++m_listLoads;
        loadArtistReleases(artistId, 1);
        return;
    }

    QUrlQuery query;
    query.addQueryItem(u"type"_s, u"release"_s);
    const auto add = [&query](const QString& key, const QString& value) {
        if(!value.isEmpty()) {
            query.addQueryItem(key, QString::fromLatin1(QUrl::toPercentEncoding(value)));
        }
    };
    add(u"artist"_s, m_artistEdit->text().trimmed());
    add(u"release_title"_s, m_albumEdit->text().trimmed());
    query.addQueryItem(u"per_page"_s, QString::number(PerPage));

    m_client->get(
        u"/database/search"_s, query, m_artistContext.get(), [this](const QJsonObject& json, const QString& error) {
            if(!error.isEmpty()) {
                setStatus(error);
                return;
            }
            for(const auto& value : json.value("results"_L1).toArray()) {
                const QJsonObject r = value.toObject();
                // Search titles read "Artist - Title"
                QString title = r.value("title"_L1).toString();
                if(const auto dash = title.indexOf(" - "_L1); dash > 0) {
                    title = title.mid(dash + 3);
                }
                m_releaseTree->addTopLevelItem(releaseItem(
                    r, ReleaseItem, title, r.value("year"_L1).toString(),
                    joinArray(r.value("format"_L1)), joinArray(r.value("label"_L1)),
                    r.value("catno"_L1).toString(), r.value("country"_L1).toString()));
            }
            setStatus(m_releaseTree->topLevelItemCount() > 0
                          ? QString{}
                          : tr("No matching releases. Pick an artist, or enter a release ID."));
            m_countTimer->start();
        });
}

void TaggerDialog::loadArtistReleases(qint64 artistId, int page)
{
    QUrlQuery query;
    query.addQueryItem(u"sort"_s, u"year"_s);
    query.addQueryItem(u"per_page"_s, QString::number(PerPage));
    query.addQueryItem(u"page"_s, QString::number(page));

    m_client->get(
        u"/artists/%1/releases"_s.arg(artistId), query, m_artistContext.get(),
        [this, artistId, page](const QJsonObject& json, const QString& error) {
            if(!error.isEmpty()) {
                --m_listLoads;
                setStatus(error);
                return;
            }
            for(const auto& value : json.value("releases"_L1).toArray()) {
                const QJsonObject r = value.toObject();
                const bool master   = r.value("type"_L1).toString() == "master"_L1;
                QString title       = r.value("title"_L1).toString();
                if(const QString role = r.value("role"_L1).toString(); !role.isEmpty() && role != "Main"_L1) {
                    title += u" [%1]"_s.arg(role);
                }
                auto* item = releaseItem(r, master ? MasterItem : ReleaseItem, title,
                                         r.value("year"_L1).toVariant().toString(),
                                         master ? tr("Master release") : r.value("format"_L1).toString(),
                                         r.value("label"_L1).toString(), {}, {});
                m_releaseTree->addTopLevelItem(item);
                if(master) {
                    addPlaceholder(item);
                }
            }

            const int pages = json.value("pagination"_L1).toObject().value("pages"_L1).toInt();
            if(page < std::min(pages, MaxArtistPages)) {
                setStatus(tr("Loading releases… (%1 of %2)").arg(page * PerPage).arg(
                    json.value("pagination"_L1).toObject().value("items"_L1).toInt()));
                loadArtistReleases(artistId, page + 1);
            }
            else {
                --m_listLoads;
                setStatus(pages > MaxArtistPages
                              ? tr("Showing the first %1 releases. Search for the title, or enter a release ID.")
                                    .arg(MaxArtistPages * PerPage)
                              : QString{});
                // Narrow to the album if that leaves anything to choose from
                m_filterEdit->setText(m_albumEdit->text().trimmed());
                const auto visible = [this] {
                    for(int i{0}; i < m_releaseTree->topLevelItemCount(); ++i) {
                        if(!m_releaseTree->topLevelItem(i)->isHidden()) {
                            return true;
                        }
                    }
                    return false;
                };
                if(!visible()) {
                    m_filterEdit->clear();
                }
            }
            applyFilter();
        });
}

void TaggerDialog::loadVersions(QTreeWidgetItem* master, int page)
{
    const qint64 id = master->data(0, IdRole).toLongLong();

    QUrlQuery query;
    query.addQueryItem(u"per_page"_s, QString::number(PerPage));
    query.addQueryItem(u"page"_s, QString::number(page));

    // Items die with m_artistContext's generation: the tree is only cleared when it is replaced
    m_client->get(u"/masters/%1/versions"_s.arg(id), query, m_artistContext.get(),
                  [this, master, page](const QJsonObject& json, const QString& error) {
                      if(!error.isEmpty()) {
                          --m_listLoads;
                          master->child(0)->setText(0, error);
                          return;
                      }
                      if(page == 1) {
                          delete master->takeChild(0);
                      }
                      for(const auto& value : json.value("versions"_L1).toArray()) {
                          const QJsonObject r = value.toObject();
                          // "major_formats" holds CD / Vinyl / Cassette, "format" only the details
                          QString format = joinArray(r.value("major_formats"_L1));
                          if(const QString details = r.value("format"_L1).toString(); !details.isEmpty()) {
                              format += (format.isEmpty() ? QString{} : u", "_s) + details;
                          }
                          master->addChild(releaseItem(
                              r, ReleaseItem, r.value("title"_L1).toString(), r.value("released"_L1).toString(),
                              format, r.value("label"_L1).toString(),
                              r.value("catno"_L1).toString(), r.value("country"_L1).toString()));
                      }
                      const int pages = json.value("pagination"_L1).toObject().value("pages"_L1).toInt();
                      if(page < std::min(pages, MaxVersionPages)) {
                          loadVersions(master, page + 1);
                      }
                      else {
                          --m_listLoads;
                      }
                      applyFilter();
                  });
}

void TaggerDialog::applyFilter()
{
    const QStringList words = m_filterEdit->text().split(u' ', Qt::SkipEmptyParts);

    const auto text = [](const QTreeWidgetItem* item) {
        QString out;
        for(int column{0}; column < item->columnCount(); ++column) {
            out += item->text(column) + u' ';
        }
        return out;
    };
    const auto matches = [&words](const QString& haystack) {
        return std::ranges::all_of(
            words, [&haystack](const QString& word) { return haystack.contains(word, Qt::CaseInsensitive); });
    };

    for(int i{0}; i < m_releaseTree->topLevelItemCount(); ++i) {
        auto* item          = m_releaseTree->topLevelItem(i);
        const QString own   = text(item);
        bool anyChildShown  = false;
        // A version matches on its own details together with its master's, e.g. "discovery vinyl japan"
        for(int c{0}; c < item->childCount(); ++c) {
            auto* child = item->child(c);
            if(child->data(0, KindRole).toInt() == Placeholder) {
                continue;
            }
            const bool shown = matches(own + text(child));
            child->setHidden(!shown);
            anyChildShown = anyChildShown || shown;
        }
        item->setHidden(!matches(own) && !anyChildShown);
    }
    m_countTimer->start();
}

void TaggerDialog::resetTrackCounts()
{
    m_countQueue.clear();
    m_countPending = false;
    m_listLoads    = 0;
}

void TaggerDialog::requestTrackCounts()
{
    // Rebuilt each time, so rows scrolled away or filtered out since are dropped
    for(auto* queued : std::as_const(m_countQueue)) {
        queued->setData(0, CountRole, false);
    }
    m_countQueue.clear();

    const QRect view = m_releaseTree->viewport()->rect();
    const auto consider = [this, &view](QTreeWidgetItem* item) {
        if(item->isHidden() || item->data(0, KindRole).toInt() != ReleaseItem || item->data(0, CountRole).toBool()) {
            return;
        }
        if(m_releaseTree->visualItemRect(item).intersects(view)) {
            item->setData(0, CountRole, true);
            m_countQueue.append(item);
        }
    };
    for(int i{0}; i < m_releaseTree->topLevelItemCount(); ++i) {
        auto* item = m_releaseTree->topLevelItem(i);
        consider(item);
        if(item->isExpanded()) {
            for(int c{0}; c < item->childCount(); ++c) {
                consider(item->child(c));
            }
        }
    }
    fetchNextTrackCount();
}

void TaggerDialog::fetchNextTrackCount()
{
    if(m_countPending || m_countQueue.isEmpty() || m_listLoads > 0) {
        return;
    }
    QTreeWidgetItem* item = m_countQueue.front();
    // Same request as loadRelease, so picking a counted release comes from the cache
    const QString path = u"/releases/%1"_s.arg(item->data(0, IdRole).toLongLong());
    if(!m_client->canSpare(path, CountReserve)) {
        m_countRetry->start();
        return;
    }
    m_countQueue.removeFirst();
    m_countPending = true;

    m_client->get(path, {}, m_artistContext.get(),
                  [this, item](const QJsonObject& json, const QString& error) {
                      m_countPending = false;
                      if(error.isEmpty()) {
                          const Release release = parseRelease(
                              json, {.skipVideo = m_config.skipVideo, .splitSubTracks = m_config.splitSubTracks});
                          const auto count = release.tracks.size();
                          item->setText(TracksColumn, QString::number(count));
                          const int discs  = release.discCount;
                          item->setToolTip(TracksColumn, discs > 1 ? tr("%1 tracks on %2 discs").arg(count).arg(discs)
                                                                   : tr("%1 tracks").arg(count));
                          if(count == static_cast<qsizetype>(m_tracks.size())) {
                              QFont font = item->font(TracksColumn);
                              font.setBold(true);
                              item->setFont(TracksColumn, font);
                          }
                      }
                      else {
                          // Let it be tried again when it next comes into view
                          item->setData(0, CountRole, false);
                      }
                      fetchNextTrackCount();
                  });
}

void TaggerDialog::next()
{
    if(!m_next->isEnabled()) {
        return;
    }

    switch(m_pages->currentIndex()) {
        case Find:
            loadRelease(parseReleaseId(m_idEdit->text()));
            break;
        case Match:
            setPage(Preview);
            fetchExtraData([this] { buildPreview(); });
            break;
        case Preview:
            write();
            break;
    }
}

void TaggerDialog::loadRelease(qint64 id)
{
    if(id <= 0 || m_loading) {
        return;
    }
    m_loading = true;
    updateButtons();
    setStatus(tr("Loading release %1…").arg(id));

    m_client->get(u"/releases/%1"_s.arg(id), {}, this, [this](const QJsonObject& json, const QString& error) {
        m_loading = false;
        if(!error.isEmpty()) {
            setStatus(error);
            updateButtons();
            return;
        }
        gotRelease(parseRelease(json, {.skipVideo = m_config.skipVideo, .splitSubTracks = m_config.splitSubTracks}));
    });
}

void TaggerDialog::gotRelease(const Release& release)
{
    m_release = release;
    m_extra   = {};

    const NameOptions names{.useAnv = m_config.useAnv, .moveThe = false, .stripSuffix = m_config.stripSuffix};
    QStringList details{QString::number(release.year), release.country};
    // One entry per label, with all its catalogue numbers
    QStringList labelNames;
    QHash<QString, QStringList> catalogue;
    for(const auto& label : release.labels) {
        if(!labelNames.contains(label.name)) {
            labelNames.append(label.name);
        }
        if(label.catno.compare("none"_L1, Qt::CaseInsensitive) != 0) {
            catalogue[label.name].append(label.catno);
        }
    }
    for(const QString& name : std::as_const(labelNames)) {
        details.append(u"%1 %2"_s.arg(name, catalogue.value(name).join(u", "_s)).trimmed());
    }
    for(const auto& format : release.formats) {
        details.append(u"%1 × %2"_s.arg(format.qty).arg(format.name));
    }
    details.removeAll(u"0"_s);
    details.removeAll(QString{});
    m_releaseLabel->setText(u"%1 — %2\n%3"_s.arg(joinArtists(release.artists, names), release.title,
                                                 details.join(u" · "_s)));

    autoMatch();
    setPage(Match);
    if(release.tracks.size() != static_cast<qsizetype>(m_tracks.size())) {
        setStatus(tr("The release has %1 tracks and %2 files are selected. Check the matching.")
                      .arg(release.tracks.size())
                      .arg(m_tracks.size()));
    }
}

void TaggerDialog::autoMatch()
{
    QList<LocalFile> files;
    for(const auto& track : m_tracks) {
        files.append(toLocalFile(track));
    }
    m_fileOrder = matchTracks(m_release.tracks, files,
                              {.useDuration = m_config.matchDuration, .useNumber = m_config.matchNumber});

    // Files beyond the end of the tracklist stay listed, so they can be moved up
    for(int i{0}; i < files.size(); ++i) {
        if(!m_fileOrder.contains(i)) {
            m_fileOrder.append(i);
        }
    }
    fillMatchLists();
}

void TaggerDialog::fillMatchLists()
{
    m_releaseTracks->clear();
    m_fileTracks->clear();

    for(const auto& track : std::as_const(m_release.tracks)) {
        new QTreeWidgetItem(m_releaseTracks, {track.position, track.title, duration(track.durationSecs)});
    }

    for(qsizetype i{0}; i < m_fileOrder.size(); ++i) {
        const int file = m_fileOrder.at(i);
        if(file < 0) {
            new QTreeWidgetItem(m_fileTracks, {tr("— no file —")});
            continue;
        }
        const auto& track = m_tracks.at(static_cast<size_t>(file));
        auto* item        = new QTreeWidgetItem(
            m_fileTracks, {track.filenameExt(), duration(static_cast<int>((track.duration() + 500) / 1000))});
        item->setToolTip(0, track.prettyFilepath());
        if(i >= m_release.tracks.size()) {
            item->setText(0, tr("%1 (not tagged)").arg(track.filenameExt()));
            item->setForeground(0, palette().brush(QPalette::Disabled, QPalette::Text));
        }
    }
    updateButtons();
}

void TaggerDialog::moveFile(int offset)
{
    const int row    = m_fileTracks->indexOfTopLevelItem(m_fileTracks->currentItem());
    const int target = row + offset;
    if(row < 0 || target < 0 || target >= m_fileOrder.size()) {
        return;
    }
    m_fileOrder.swapItemsAt(row, target);
    fillMatchLists();
    m_fileTracks->setCurrentItem(m_fileTracks->topLevelItem(target));
}

void TaggerDialog::removeFile()
{
    const int row = m_fileTracks->indexOfTopLevelItem(m_fileTracks->currentItem());
    if(row < 0 || m_fileOrder.at(row) < 0) {
        return;
    }
    // Leave a gap so the other pairs stay where they are
    if(row < m_release.tracks.size()) {
        m_fileOrder[row] = -1;
    }
    else {
        m_fileOrder.removeAt(row);
    }
    fillMatchLists();
}

void TaggerDialog::fetchExtraData(std::function<void()> done)
{
    // Master and artist details cost extra requests, so fetch them only if a mapping needs them
    const bool wantMaster = m_release.masterId > 0 && m_extra.masterYear == 0
                         && usesField(m_config.mappings, u"master_release_year"_s);
    const bool wantArtists = m_extra.artists.isEmpty()
                          && (usesField(m_config.mappings, u"artist_realname"_s)
                              || usesField(m_config.mappings, u"artist_profile"_s)
                              || usesField(m_config.mappings, u"artist_urls"_s)
                              || usesField(m_config.mappings, u"artist_name_variations"_s)
                              || usesField(m_config.mappings, u"artist_aliases"_s)
                              || usesField(m_config.mappings, u"artist_members"_s)
                              || usesField(m_config.mappings, u"artist_groups"_s)
                              || m_config.saveArtistArt);

    QStringList paths;
    if(wantMaster) {
        paths.append(u"/masters/%1"_s.arg(m_release.masterId));
    }
    if(wantArtists) {
        for(const auto& artist : std::as_const(m_release.artists)) {
            // ID 194 is the "Various" placeholder
            if(artist.id > 0 && artist.id != 194) {
                paths.append(u"/artists/%1"_s.arg(artist.id));
            }
        }
    }

    if(paths.isEmpty()) {
        done();
        return;
    }

    m_loading = true;
    m_previewTree->clear();
    updateButtons();
    setStatus(tr("Loading details…"));

    auto remaining = std::make_shared<qsizetype>(paths.size());
    auto failure   = std::make_shared<QString>();
    for(const QString& path : std::as_const(paths)) {
        m_client->get(path, {}, this,
                      [this, path, remaining, failure, done](const QJsonObject& json, const QString& error) {
                          if(!error.isEmpty()) {
                              *failure = error;
                          }
                          else if(path.startsWith("/masters/"_L1)) {
                              m_extra.masterYear = json.value("year"_L1).toInt();
                          }
                          else {
                              m_extra.artists.append(parseArtist(json));
                          }
                          if(--*remaining == 0) {
                              m_loading = false;
                              done();
                              if(!failure->isEmpty()) {
                                  setStatus(tr("Some details could not be loaded: %1").arg(*failure));
                              }
                          }
                      });
    }
}

void TaggerDialog::buildPreview()
{
    const FieldOptions options{
        .names = {.useAnv = m_config.useAnv, .moveThe = m_config.moveThe, .stripSuffix = m_config.stripSuffix},
        .padTrackNumbers = m_config.padTrackNumbers,
        .numberPerDisc   = m_config.numberPerDisc};

    std::vector<std::pair<const Mapping*, Format>> formats;
    for(const Mapping& mapping : std::as_const(m_config.mappings)) {
        if(mapping.enabled) {
            formats.emplace_back(&mapping, Format{mapping.format});
        }
    }

    m_changes.clear();
    for(qsizetype i{0}; i < std::min(m_release.tracks.size(), m_fileOrder.size()); ++i) {
        const int file = m_fileOrder.at(i);
        if(file < 0) {
            continue;
        }
        const FieldMap fields = buildFields(m_release, m_release.tracks.at(i), options, m_extra);
        // Later mappings for the same tag see the result of earlier ones
        Fooyin::Track updated = m_tracks.at(static_cast<size_t>(file));
        for(const auto& [mapping, format] : formats) {
            const QStringList value  = format.evaluate(fields);
            const QStringList before = readTag(updated, mapping->tag);
            if(shouldWrite(mapping->action, before, value)) {
                writeTag(updated, mapping->tag, value);
                m_changes.append({file, mapping->tag, before, value});
            }
        }
    }

    const QSignalBlocker blocker{m_previewTree};
    m_previewTree->clear();
    QHash<QString, QTreeWidgetItem*> tags;
    for(const Change& change : std::as_const(m_changes)) {
        auto*& parent = tags[change.tag];
        if(!parent) {
            parent = new QTreeWidgetItem(m_previewTree, {change.tag});
            parent->setData(0, IdRole, change.tag);
            parent->setFlags(parent->flags() | Qt::ItemIsUserCheckable);
            parent->setCheckState(0, Qt::Checked);
            parent->setText(1, display(change.before));
            parent->setText(2, display(change.after));
        }
        else {
            if(parent->text(1) != display(change.before)) {
                parent->setText(1, tr("(various)"));
            }
            if(parent->text(2) != display(change.after)) {
                parent->setText(2, tr("(various)"));
            }
        }
        auto* child = new QTreeWidgetItem(parent, {m_tracks.at(static_cast<size_t>(change.track)).filenameExt(),
                                                   display(change.before), display(change.after)});
        child->setToolTip(1, child->text(1));
        child->setToolTip(2, child->text(2));
    }
    for(auto* parent : std::as_const(tags)) {
        parent->setText(0, u"%1 (%2)"_s.arg(parent->text(0)).arg(parent->childCount()));
    }

    updateButtons();
    setStatus(m_changes.isEmpty() ? tr("The tags already match this release.")
                                  : tr("Untick any tag you don't want to change. Expand a tag to see each file."));
}

void TaggerDialog::write()
{
    QStringList enabled;
    for(int i{0}; i < m_previewTree->topLevelItemCount(); ++i) {
        const auto* item = m_previewTree->topLevelItem(i);
        if(item->checkState(0) == Qt::Checked) {
            enabled.append(item->data(0, IdRole).toString());
        }
    }

    Fooyin::TrackList updated{m_tracks};
    QList<int> changed;
    for(const Change& change : std::as_const(m_changes)) {
        if(!enabled.contains(change.tag)) {
            continue;
        }
        writeTag(updated[static_cast<size_t>(change.track)], change.tag, change.after);
        if(!changed.contains(change.track)) {
            changed.append(change.track);
        }
    }

    // Every matched file takes part in the artwork step, changed or not
    Fooyin::TrackList matched;
    for(qsizetype i{0}; i < std::min(m_release.tracks.size(), m_fileOrder.size()); ++i) {
        if(const int file = m_fileOrder.at(i); file >= 0) {
            matched.push_back(updated.at(static_cast<size_t>(file)));
        }
    }

    Fooyin::TrackList toWrite;
    for(const int index : std::as_const(changed)) {
        toWrite.push_back(updated.at(static_cast<size_t>(index)));
    }

    m_writing = true;
    updateButtons();

    if(toWrite.empty()) {
        writeArtwork(matched, tr("No tags needed changing."));
        return;
    }

    setStatus(tr("Writing tags…"));
    const auto request = m_library->writeTrackMetadata(toWrite);
    auto* watcher      = new QFutureWatcher<Fooyin::WriteResult>(this);
    QObject::connect(watcher, &QFutureWatcher<Fooyin::WriteResult>::finished, this, [this, watcher, matched] {
        watcher->deleteLater();
        if(watcher->isCanceled() || watcher->future().resultCount() == 0) {
            finish(tr("Writing was cancelled."));
            return;
        }
        const Fooyin::WriteResult result = watcher->result();
        QString summary                  = tr("Wrote tags to %1 file(s).").arg(result.succeeded);
        if(result.failed > 0) {
            summary += u' ' + tr("%1 file(s) could not be written.").arg(result.failed);
        }
        writeArtwork(matched, summary);
    });
    watcher->setFuture(request.finished);
}

void TaggerDialog::writeArtwork(const Fooyin::TrackList& written, const QString& summary)
{
    struct Job
    {
        QUrl url;
        QString name;
        bool overwrite;
        bool save;
        bool embed;
    };
    QList<Job> jobs;

    if((m_config.saveAlbumArt || m_config.embedAlbumArt) && !m_release.images.isEmpty()) {
        const QString base = safeFileName(m_config.albumArtName, u"cover"_s);
        jobs.append({QUrl{m_release.images.front().uri}, base, m_config.albumArtOverwrite, m_config.saveAlbumArt,
                     m_config.embedAlbumArt});
        if(m_config.saveAlbumArt && m_config.albumArtAll) {
            for(qsizetype i{1}; i < m_release.images.size(); ++i) {
                jobs.append({QUrl{m_release.images.at(i).uri}, u"%1-%2"_s.arg(base).arg(i + 1),
                             m_config.albumArtOverwrite, true, false});
            }
        }
    }
    if(m_config.saveArtistArt && !m_extra.artists.isEmpty() && !m_extra.artists.front().images.isEmpty()) {
        jobs.append({QUrl{m_extra.artists.front().images.front().uri},
                     safeFileName(m_config.artistArtName, u"artist"_s), m_config.artistArtOverwrite, true, false});
    }

    if(jobs.isEmpty() || written.empty()) {
        finish(summary);
        return;
    }

    QStringList dirs;
    for(const auto& track : written) {
        if(!track.isInArchive() && !dirs.contains(track.path())) {
            dirs.append(track.path());
        }
    }

    setStatus(tr("Downloading artwork…"));
    auto remaining = std::make_shared<qsizetype>(jobs.size());
    auto failed    = std::make_shared<int>(0);
    auto cover     = std::make_shared<Fooyin::CoverImage>();

    const auto done = [this, remaining, failed, cover, written, summary] {
        if(--*remaining > 0) {
            return;
        }
        QString result = summary;
        if(*failed > 0) {
            result += u' ' + tr("%1 image(s) could not be downloaded or saved.").arg(*failed);
        }
        if(cover->data.isEmpty()) {
            finish(result);
            return;
        }
        // Runs after the tag write has finished, so the two never touch a file at once
        const Fooyin::TrackCoverData coverData{written, {{Fooyin::Track::Cover::Front, *cover}}};
        const auto request = m_library->writeTrackCovers(coverData);
        auto* watcher      = new QFutureWatcher<Fooyin::WriteResult>(this);
        QObject::connect(watcher, &QFutureWatcher<Fooyin::WriteResult>::finished, this,
                         [this, watcher, result] {
                             watcher->deleteLater();
                             QString text = result;
                             if(watcher->isCanceled() || watcher->future().resultCount() == 0
                                || watcher->result().failed > 0) {
                                 text += u' ' + tr("The cover could not be embedded in every file.");
                             }
                             finish(text);
                         });
        watcher->setFuture(request.finished);
    };

    for(const Job& job : std::as_const(jobs)) {
        m_client->download(job.url, this,
                           [job, dirs, failed, cover, done](const QByteArray& data, const QString& error) {
                               const auto type = error.isEmpty() ? imageType(data) : std::nullopt;
                               if(!type) {
                                   ++*failed;
                               }
                               else {
                                   if(job.save && !saveImage(dirs, job.name, data, job.overwrite)) {
                                       ++*failed;
                                   }
                                   if(job.embed) {
                                       *cover = {type->mime, data};
                                   }
                               }
                               done();
                           });
    }
}

void TaggerDialog::finish(const QString& summary)
{
    m_writing = false;
    setStatus(summary);
    updateButtons();
    m_next->setEnabled(false);
    m_back->setEnabled(false);
    m_close->setText(tr("Close"));
}
} // namespace Discogs
