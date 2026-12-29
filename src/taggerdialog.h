#pragma once

#include "core/fields.h"
#include "settings.h"

#include <core/track.h>

#include <QDialog>

#include <functional>
#include <memory>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QStackedWidget;
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;

namespace Fooyin {
class AudioLoader;
class MusicLibrary;
class SettingsManager;
} // namespace Fooyin

namespace Discogs {
class Client;

/*!
 * The three tagging steps of foo_discogger: find the release, match its tracks
 * to files, preview the tags and write them.
 */
class TaggerDialog : public QDialog
{
    Q_OBJECT

public:
    TaggerDialog(Client* client, Fooyin::MusicLibrary* library, Fooyin::SettingsManager* settings,
                 const Fooyin::TrackList& tracks, std::function<void()> openSettings, QWidget* parent = nullptr);

    //! Skips the search and loads this release
    void loadRelease(qint64 id);

private:
    enum Page
    {
        Find = 0,
        Match,
        Preview,
    };

    [[nodiscard]] QWidget* createFindPage();
    [[nodiscard]] QWidget* createMatchPage();
    [[nodiscard]] QWidget* createPreviewPage();
    void setPage(Page page);
    void setStatus(const QString& text);
    void updateButtons();

    // Find page
    void search();
    void showArtist(qint64 artistId);
    void loadArtistReleases(qint64 artistId, int page);
    void loadVersions(QTreeWidgetItem* master, int page);
    void applyFilter();
    //! Queues track counts for the release rows on screen
    void requestTrackCounts();
    void fetchNextTrackCount();
    void resetTrackCounts();
    void next();

    // Match page
    void gotRelease(const Release& release);
    void autoMatch();
    void fillMatchLists();
    void moveFile(int offset);
    void removeFile();

    // Preview page
    void fetchExtraData(std::function<void()> done);
    void buildPreview();
    void write();
    void writeArtwork(const Fooyin::TrackList& written, const QString& summary);
    void finish(const QString& summary);

    Client* m_client;
    Fooyin::MusicLibrary* m_library;
    Fooyin::SettingsManager* m_settings;
    std::function<void()> m_openSettings;
    Config m_config;

    Fooyin::TrackList m_tracks;
    Release m_release;
    ExtraData m_extra;
    //! Indices into m_tracks in matched order; position i goes with release track i
    QList<int> m_fileOrder;
    //! Changed tags per track index
    struct Change
    {
        int track;
        QString tag;
        QStringList before;
        QStringList after;
    };
    QList<Change> m_changes;
    //! Guards replies for a search or release that is no longer wanted
    std::unique_ptr<QObject> m_searchContext;
    std::unique_ptr<QObject> m_artistContext;
    //! Release rows waiting for a track count; cleared with m_artistContext
    QList<QTreeWidgetItem*> m_countQueue;
    bool m_countPending{false};
    //! Release list pages still loading; counts wait so they don't slow the list down
    int m_listLoads{0};
    QTimer* m_countTimer{nullptr};
    QTimer* m_countRetry{nullptr};
    bool m_loading{false};
    bool m_writing{false};

    QStackedWidget* m_pages{nullptr};
    QLabel* m_status;
    QPushButton* m_back{nullptr};
    QPushButton* m_next{nullptr};
    QPushButton* m_close{nullptr};

    QLineEdit* m_artistEdit;
    QLineEdit* m_albumEdit;
    QLineEdit* m_filterEdit;
    QLineEdit* m_idEdit;
    QListWidget* m_artistList{nullptr};
    QTreeWidget* m_releaseTree{nullptr};

    QLabel* m_releaseLabel;
    QTreeWidget* m_releaseTracks{nullptr};
    QTreeWidget* m_fileTracks{nullptr};

    QTreeWidget* m_previewTree{nullptr};
};
} // namespace Discogs
