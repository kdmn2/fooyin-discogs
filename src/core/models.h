#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace Discogs {
struct Artist
{
    qint64 id{0};
    QString name;
    QString anv;  //!< Artist name variation as printed on this release
    QString join; //!< Text joining this artist to the next one
    QString role;
    QString tracks; //!< Positions a release-level credit applies to
};
using Artists = QList<Artist>;

struct Label
{
    qint64 id{0};
    QString name;
    QString catno;
};

struct Medium
{
    QString name;
    int qty{1};
    QStringList descriptions;
    QString text;
};

struct Image
{
    bool primary{false};
    QString uri;
    int width{0};
    int height{0};
};

//! One playable entry of a release tracklist, with headings and index tracks resolved
struct Track
{
    QString position;
    QString title;
    QString heading;
    QString indexTitle;    //!< Title of the parent index track, for sub-tracks kept separate
    QStringList subTitles; //!< Names of the parts of a track made of several parts
    int durationSecs{0};
    Artists artists;
    Artists credits;
    // Derived from the position
    int disc{1};
    int numberOnDisc{1};
    int sequence{1};
};

struct Release
{
    qint64 id{0};
    qint64 masterId{0};
    QString title;
    Artists artists;
    Artists credits;
    QList<Label> labels;
    QList<Label> series;
    QList<Medium> formats;
    QStringList genres;
    QStringList styles;
    QStringList barcodes;
    QString country;
    QString released;
    int year{0};
    QString notes;
    QString uri;
    QString dateAdded;
    QString dateChanged;
    QString submitter;
    double rating{0};
    int ratingCount{0};
    int have{0};
    int want{0};
    QList<Image> images;
    QList<Track> tracks;
    int discCount{1};
};

struct ArtistInfo
{
    qint64 id{0};
    QString name;
    QString realName;
    QString profile;
    QStringList urls;
    QStringList nameVariations;
    QStringList aliases;
    QStringList members;
    QStringList groups;
    QList<Image> images;
};

struct NameOptions
{
    bool useAnv{false};
    bool moveThe{false};
    bool stripSuffix{true};
};

struct TracklistOptions
{
    bool skipVideo{true};
    //! Make each named part of a track (positions like "3a" or "3.1") a track of its own
    bool splitSubTracks{false};
};

[[nodiscard]] Release parseRelease(const QJsonObject& json, const TracklistOptions& options = {});
[[nodiscard]] ArtistInfo parseArtist(const QJsonObject& json);

//! "3:05" or "1:02:03" to seconds, 0 if unknown
[[nodiscard]] int parseDuration(const QString& text);
//! Accepts a bare number, "[r123]", "r123" or a discogs.com release URL. Returns 0 otherwise.
[[nodiscard]] qint64 parseReleaseId(const QString& text);

[[nodiscard]] QString displayName(const Artist& artist, const NameOptions& options);
[[nodiscard]] QString cleanName(QString name, const NameOptions& options);
[[nodiscard]] QStringList artistNames(const Artists& artists, const NameOptions& options);
//! Names combined using the join strings Discogs supplies ("A & B", "A feat. B")
[[nodiscard]] QString joinArtists(const Artists& artists, const NameOptions& options);
} // namespace Discogs
