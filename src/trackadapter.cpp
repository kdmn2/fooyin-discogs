#include "trackadapter.h"

#include <QFileInfo>

using namespace Qt::StringLiterals;

namespace Discogs {
namespace {
enum class Field
{
    Title,
    Artist,
    Album,
    AlbumArtist,
    TrackNumber,
    TrackTotal,
    DiscNumber,
    DiscTotal,
    Genre,
    Composer,
    Performer,
    Comment,
    Date,
    Extra,
};

Field fieldFor(const QString& tag)
{
    static const QHash<QString, Field> fields{
        {u"TITLE"_s, Field::Title},           {u"ARTIST"_s, Field::Artist},
        {u"ALBUM"_s, Field::Album},           {u"ALBUMARTIST"_s, Field::AlbumArtist},
        {u"ALBUM ARTIST"_s, Field::AlbumArtist}, {u"TRACK"_s, Field::TrackNumber},
        {u"TRACKNUMBER"_s, Field::TrackNumber},  {u"TRACKTOTAL"_s, Field::TrackTotal},
        {u"TOTALTRACKS"_s, Field::TrackTotal},   {u"DISC"_s, Field::DiscNumber},
        {u"DISCNUMBER"_s, Field::DiscNumber},    {u"DISCTOTAL"_s, Field::DiscTotal},
        {u"TOTALDISCS"_s, Field::DiscTotal},     {u"GENRE"_s, Field::Genre},
        {u"COMPOSER"_s, Field::Composer},        {u"PERFORMER"_s, Field::Performer},
        {u"COMMENT"_s, Field::Comment},          {u"DATE"_s, Field::Date},
    };
    return fields.value(tag.toUpper(), Field::Extra);
}

QStringList single(const QString& value)
{
    // Unset track and disc numbers may be reported as "-1"
    return value.isEmpty() || value == "-1"_L1 ? QStringList{} : QStringList{value};
}
} // namespace

QStringList readTag(const Fooyin::Track& track, const QString& tag)
{
    switch(fieldFor(tag)) {
        case Field::Title:
            return single(track.title());
        case Field::Artist:
            return track.artists();
        case Field::Album:
            return single(track.album());
        case Field::AlbumArtist:
            return track.albumArtists();
        case Field::TrackNumber:
            return single(track.trackNumber());
        case Field::TrackTotal:
            return single(track.trackTotal());
        case Field::DiscNumber:
            return single(track.discNumber());
        case Field::DiscTotal:
            return single(track.discTotal());
        case Field::Genre:
            return track.genres();
        case Field::Composer:
            return track.composers();
        case Field::Performer:
            return track.performers();
        case Field::Comment:
            return single(track.comment());
        case Field::Date:
            return single(track.date());
        case Field::Extra:
            return track.extraTag(tag.toUpper());
    }
    return {};
}

void writeTag(Fooyin::Track& track, const QString& tag, const QStringList& values)
{
    const QString joined = values.join(u"; "_s);
    switch(fieldFor(tag)) {
        case Field::Title:
            track.setTitle(joined);
            break;
        case Field::Artist:
            track.setArtists(values);
            break;
        case Field::Album:
            track.setAlbum(joined);
            break;
        case Field::AlbumArtist:
            track.setAlbumArtists(values);
            break;
        case Field::TrackNumber:
            track.setTrackNumber(joined);
            break;
        case Field::TrackTotal:
            track.setTrackTotal(joined);
            break;
        case Field::DiscNumber:
            track.setDiscNumber(joined);
            break;
        case Field::DiscTotal:
            track.setDiscTotal(joined);
            break;
        case Field::Genre:
            track.setGenres(values);
            break;
        case Field::Composer:
            track.setComposers(values);
            break;
        case Field::Performer:
            track.setPerformers(values);
            break;
        case Field::Comment:
            track.setComment(joined);
            break;
        case Field::Date:
            track.setDate(joined);
            break;
        case Field::Extra:
            track.replaceExtraTag(tag.toUpper(), values);
            break;
    }
}

LocalFile toLocalFile(const Fooyin::Track& track)
{
    return {.trackNumber  = track.trackNumber().section(u'/', 0, 0).toInt(),
            .discNumber   = track.discNumber().section(u'/', 0, 0).toInt(),
            .durationSecs = static_cast<int>((track.duration() + 500) / 1000),
            .title        = track.title()};
}

qint64 commonReleaseId(const Fooyin::TrackList& tracks)
{
    qint64 id{0};
    for(const Fooyin::Track& track : tracks) {
        const qint64 value = track.extraTag(u"DISCOGS_RELEASE_ID"_s).value(0).toLongLong();
        if(value <= 0 || (id != 0 && value != id)) {
            return 0;
        }
        id = value;
    }
    return id;
}
} // namespace Discogs
