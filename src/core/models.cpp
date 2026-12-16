#include "core/models.h"

#include <QJsonArray>
#include <QRegularExpression>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Discogs {
namespace {
QString str(const QJsonObject& obj, QLatin1StringView key)
{
    return obj.value(key).toString().trimmed();
}

qint64 num(const QJsonObject& obj, QLatin1StringView key)
{
    return obj.value(key).toInteger();
}

QStringList strings(const QJsonValue& value)
{
    QStringList out;
    for(const auto& item : value.toArray()) {
        if(const QString text = item.toString().trimmed(); !text.isEmpty()) {
            out.append(text);
        }
    }
    return out;
}

QStringList namesOf(const QJsonValue& value)
{
    QStringList out;
    for(const auto& item : value.toArray()) {
        const QString name = str(item.toObject(), "name"_L1);
        if(!name.isEmpty()) {
            out.append(cleanName(name, {}));
        }
    }
    return out;
}

Artists parseArtists(const QJsonValue& value)
{
    Artists out;
    for(const auto& item : value.toArray()) {
        const QJsonObject obj = item.toObject();
        out.append({.id     = num(obj, "id"_L1),
                    .name   = str(obj, "name"_L1),
                    .anv    = str(obj, "anv"_L1),
                    .join   = str(obj, "join"_L1),
                    .role   = str(obj, "role"_L1),
                    .tracks = str(obj, "tracks"_L1)});
    }
    return out;
}

QList<Label> parseLabels(const QJsonValue& value)
{
    QList<Label> out;
    for(const auto& item : value.toArray()) {
        const QJsonObject obj = item.toObject();
        out.append({.id = num(obj, "id"_L1), .name = str(obj, "name"_L1), .catno = str(obj, "catno"_L1)});
    }
    return out;
}

QList<Image> parseImages(const QJsonValue& value)
{
    QList<Image> out;
    for(const auto& item : value.toArray()) {
        const QJsonObject obj = item.toObject();
        const Image image{.primary = str(obj, "type"_L1) == "primary"_L1,
                          .uri     = str(obj, "uri"_L1),
                          .width   = obj.value("width"_L1).toInt(),
                          .height  = obj.value("height"_L1).toInt()};
        if(!image.uri.isEmpty()) {
            out.append(image);
        }
    }
    std::ranges::stable_partition(out, [](const Image& image) { return image.primary; });
    return out;
}

Track parseTrack(const QJsonObject& obj)
{
    Track track;
    track.position     = str(obj, "position"_L1);
    track.title        = str(obj, "title"_L1);
    track.durationSecs = parseDuration(str(obj, "duration"_L1));
    track.artists      = parseArtists(obj.value("artists"_L1));
    track.credits      = parseArtists(obj.value("extraartists"_L1));
    return track;
}

bool isVideo(const Track& track)
{
    return track.position.startsWith("video"_L1, Qt::CaseInsensitive)
        || track.position.startsWith("dvd"_L1, Qt::CaseInsensitive)
        || track.position.startsWith("bd"_L1, Qt::CaseInsensitive);
}

void numberTracks(Release& release)
{
    // "2-05", "CD2-5", "2.05"
    static const QRegularExpression discTrack{u"^(?:[A-Za-z]*?)(\\d+)\\s*[-.]\\s*\\d+"_s};
    // Sub-track style "5.a" / "5a" must not be read as a disc
    static const QRegularExpression side{u"^([A-Z])(?![A-Za-z])"_s};

    int vinylDiscs{0};
    for(const Medium& format : release.formats) {
        if(format.name == "Vinyl"_L1 || format.name == "Acetate"_L1 || format.name == "Shellac"_L1) {
            vinylDiscs += format.qty;
        }
    }

    // A dotted position is only a disc number if the release has more than one disc;
    // otherwise "3.1" is a sub-track of track 3.
    int mediaCount{0};
    for(const Medium& format : release.formats) {
        if(format.name != "Box Set"_L1 && format.name != "All Media"_L1) {
            mediaCount += format.qty;
        }
    }

    int sequence{0};
    int lastDisc{-1};
    int onDisc{0};
    int discs{0};

    for(Track& track : release.tracks) {
        int disc{1};
        const auto match = discTrack.match(track.position);
        if(match.hasMatch() && (mediaCount > 1 || track.position.contains(u'-'))) {
            disc = match.captured(1).toInt();
        }
        else if(vinylDiscs > 1) {
            if(const auto sideMatch = side.match(track.position); sideMatch.hasMatch()) {
                disc = (sideMatch.captured(1).at(0).unicode() - u'A') / 2 + 1;
            }
        }

        if(disc != lastDisc) {
            lastDisc = disc;
            onDisc   = 0;
            ++discs;
        }
        track.disc         = disc;
        track.numberOnDisc = ++onDisc;
        track.sequence     = ++sequence;
    }

    release.discCount = std::max(discs, 1);
}
} // namespace

int parseDuration(const QString& text)
{
    if(text.isEmpty()) {
        return 0;
    }
    int total{0};
    for(const QString& part : text.split(u':')) {
        bool ok{false};
        const int value = part.trimmed().toInt(&ok);
        if(!ok || value < 0) {
            return 0;
        }
        total = total * 60 + value;
    }
    return total;
}

qint64 parseReleaseId(const QString& text)
{
    static const QRegularExpression pattern{
        u"^\\s*(?:\\[?r=?\\s*)?(\\d+)\\]?\\s*$|discogs\\.com/(?:[a-z]{2}/)?(?:[^/]+/)?release/(\\d+)"_s,
        QRegularExpression::CaseInsensitiveOption};
    const auto match = pattern.match(text);
    if(!match.hasMatch()) {
        return 0;
    }
    return (match.captured(1).isEmpty() ? match.captured(2) : match.captured(1)).toLongLong();
}

QString cleanName(QString name, const NameOptions& options)
{
    static const QRegularExpression suffix{u"\\s+\\(\\d+\\)$"_s};
    if(options.stripSuffix) {
        name.remove(suffix);
    }
    if(options.moveThe && name.startsWith("The "_L1, Qt::CaseInsensitive)) {
        name = name.mid(4) + u", "_s + name.left(3);
    }
    return name;
}

QString displayName(const Artist& artist, const NameOptions& options)
{
    return cleanName(options.useAnv && !artist.anv.isEmpty() ? artist.anv : artist.name, options);
}

QStringList artistNames(const Artists& artists, const NameOptions& options)
{
    QStringList names;
    for(const Artist& artist : artists) {
        names.append(displayName(artist, options));
    }
    return names;
}

QString joinArtists(const Artists& artists, const NameOptions& options)
{
    QString out;
    for(qsizetype i{0}; i < artists.size(); ++i) {
        out += displayName(artists.at(i), options);
        if(i + 1 < artists.size()) {
            const QString& join = artists.at(i).join;
            if(join.isEmpty() || join == ","_L1) {
                out += u", "_s;
            }
            else {
                out += u' ' + join + u' ';
            }
        }
    }
    return out;
}

Release parseRelease(const QJsonObject& json, const TracklistOptions& options)
{
    Release release;
    release.id          = num(json, "id"_L1);
    release.masterId    = num(json, "master_id"_L1);
    release.title       = str(json, "title"_L1);
    release.artists     = parseArtists(json.value("artists"_L1));
    release.credits     = parseArtists(json.value("extraartists"_L1));
    release.labels      = parseLabels(json.value("labels"_L1));
    release.series      = parseLabels(json.value("series"_L1));
    release.genres      = strings(json.value("genres"_L1));
    release.styles      = strings(json.value("styles"_L1));
    release.country     = str(json, "country"_L1);
    release.released    = str(json, "released"_L1);
    release.year        = json.value("year"_L1).toInt();
    release.notes       = str(json, "notes"_L1);
    release.uri         = str(json, "uri"_L1);
    release.dateAdded   = str(json, "date_added"_L1);
    release.dateChanged = str(json, "date_changed"_L1);
    release.images      = parseImages(json.value("images"_L1));

    for(const auto& item : json.value("formats"_L1).toArray()) {
        const QJsonObject obj = item.toObject();
        release.formats.append({.name         = str(obj, "name"_L1),
                                .qty          = std::max(str(obj, "qty"_L1).toInt(), 1),
                                .descriptions = strings(obj.value("descriptions"_L1)),
                                .text         = str(obj, "text"_L1)});
    }

    for(const auto& item : json.value("identifiers"_L1).toArray()) {
        const QJsonObject obj = item.toObject();
        if(str(obj, "type"_L1) == "Barcode"_L1) {
            release.barcodes.append(str(obj, "value"_L1));
        }
    }

    const QJsonObject community = json.value("community"_L1).toObject();
    const QJsonObject rating    = community.value("rating"_L1).toObject();
    release.rating              = rating.value("average"_L1).toDouble();
    release.ratingCount         = rating.value("count"_L1).toInt();
    release.have                = community.value("have"_L1).toInt();
    release.want                = community.value("want"_L1).toInt();
    release.submitter           = str(community.value("submitter"_L1).toObject(), "username"_L1);

    QString heading;
    for(const auto& item : json.value("tracklist"_L1).toArray()) {
        const QJsonObject obj = item.toObject();
        const QString type    = str(obj, "type_"_L1);
        const QJsonArray subs = obj.value("sub_tracks"_L1).toArray();

        if(type == "heading"_L1) {
            heading = str(obj, "title"_L1);
        }
        else if(!subs.isEmpty()) {
            const Track parent = parseTrack(obj);
            for(const auto& sub : subs) {
                Track track      = parseTrack(sub.toObject());
                track.heading    = heading;
                track.indexTitle = parent.title;
                if(track.artists.isEmpty()) {
                    track.artists = parent.artists;
                }
                track.credits.append(parent.credits);
                release.tracks.append(track);
            }
        }
        else if(type != "index"_L1) {
            Track track   = parseTrack(obj);
            track.heading = heading;
            release.tracks.append(track);
        }
    }

    if(options.skipVideo && !std::ranges::all_of(release.tracks, isVideo)) {
        release.tracks.removeIf(isVideo);
    }

    numberTracks(release);
    return release;
}

ArtistInfo parseArtist(const QJsonObject& json)
{
    return {.id             = num(json, "id"_L1),
            .name           = str(json, "name"_L1),
            .realName       = str(json, "realname"_L1),
            .profile        = str(json, "profile"_L1),
            .urls           = strings(json.value("urls"_L1)),
            .nameVariations = strings(json.value("namevariations"_L1)),
            .aliases        = namesOf(json.value("aliases"_L1)),
            .members        = namesOf(json.value("members"_L1)),
            .groups         = namesOf(json.value("groups"_L1)),
            .images         = parseImages(json.value("images"_L1))};
}
} // namespace Discogs
