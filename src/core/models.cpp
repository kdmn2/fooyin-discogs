#include "core/models.h"

#include <QJsonArray>
#include <QRegularExpression>

#include <algorithm>
#include <optional>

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
        || track.position.startsWith("bd"_L1, Qt::CaseInsensitive)
        || track.position.startsWith("blu"_L1, Qt::CaseInsensitive)
        || track.position.startsWith("vhs"_L1, Qt::CaseInsensitive);
}

int countMedia(const Release& release, bool vinylOnly)
{
    int count{0};
    for(const Medium& format : release.formats) {
        const bool vinyl = format.name == "Vinyl"_L1 || format.name == "Acetate"_L1 || format.name == "Shellac"_L1;
        if(vinylOnly ? vinyl : (format.name != "Box Set"_L1 && format.name != "All Media"_L1)) {
            count += format.qty;
        }
    }
    return count;
}

/*!
 * Which medium a position belongs to: "CD2-5" -> "CD2", "2-05" -> "2", "DVD-Bonus 1" -> "DVD",
 * side "C3" of a double LP -> side pair 1. Discs are then numbered in order of appearance.
 */
QString mediumKey(const QString& position, int mediaCount, int vinylDiscs)
{
    static const QRegularExpression numbered{u"^([A-Za-z]*)\\s*(\\d+)\\s*([-.])\\s*\\S"_s};
    static const QRegularExpression prefixed{u"^([A-Za-z]+)\\s*-"_s};
    static const QRegularExpression side{u"^([A-Z])(?![A-Za-z])"_s};

    if(const auto match = numbered.match(position);
       match.hasMatch() && (mediaCount > 1 || match.captured(3) == "-"_L1)) {
        return match.captured(1).toUpper() + QString::number(match.captured(2).toInt());
    }
    if(const auto match = prefixed.match(position); match.hasMatch()) {
        return match.captured(1).toUpper();
    }
    if(vinylDiscs > 1) {
        if(const auto match = side.match(position); match.hasMatch()) {
            return u"side%1"_s.arg((match.captured(1).at(0).unicode() - u'A') / 2);
        }
    }
    return {};
}

void numberTracks(Release& release)
{
    const int mediaCount = countMedia(release, false);
    const int vinylDiscs = countMedia(release, true);

    int sequence{0};
    int onDisc{0};
    int disc{0};
    std::optional<QString> lastKey;

    for(Track& track : release.tracks) {
        const QString key = mediumKey(track.position, mediaCount, vinylDiscs);
        if(key != lastKey) {
            lastKey = key;
            onDisc  = 0;
            ++disc;
        }
        track.disc         = disc;
        track.numberOnDisc = ++onDisc;
        track.sequence     = ++sequence;
    }

    release.discCount = std::max(disc, 1);
}

//! "5a" -> "5", "A1b" -> "A1", and on a single medium "3.2" -> "3". Empty if not a sub-track position.
QString subTrackBase(const QString& position, bool singleMedium)
{
    static const QRegularExpression letter{u"^(.*\\d)\\s*\\.?([a-z])$"_s};
    static const QRegularExpression dotted{u"^(.*\\d)\\.(\\d+)$"_s};
    if(const auto match = letter.match(position); match.hasMatch()) {
        return match.captured(1);
    }
    if(const auto match = dotted.match(position); singleMedium && match.hasMatch()) {
        return match.captured(1);
    }
    return {};
}

//! Parts played as one track become one track; their names are kept as sub-titles
Track mergeParts(const QList<Track>& parts, const QString& position, const QString& title, int durationSecs)
{
    Track track;
    track.position = position;
    for(const Track& part : parts) {
        track.subTitles.append(part.title);
        track.credits.append(part.credits);
        if(track.artists.isEmpty()) {
            track.artists = part.artists;
        }
    }
    track.title = title.isEmpty() ? track.subTitles.join(u" / "_s) : title;
    if(durationSecs <= 0) {
        for(const Track& part : parts) {
            durationSecs += part.durationSecs;
        }
    }
    track.durationSecs = durationSecs;
    return track;
}

void parseTracklist(Release& release, const QJsonArray& tracklist, const TracklistOptions& options)
{
    const bool singleMedium = countMedia(release, false) <= 1;

    struct Heading
    {
        QString title;
        int durationSecs{0};
        bool justSeen{false};
    } heading;

    // Consecutive plain tracks that are parts of one track, e.g. "1.1", "1.2"
    QList<Track> parts;
    QString partsBase;
    QString partsTitle;
    int partsDuration{0};

    const auto flushParts = [&] {
        if(!parts.isEmpty()) {
            Track track   = mergeParts(parts, partsBase, partsTitle, partsDuration);
            track.heading = partsTitle.isEmpty() ? heading.title : QString{};
            release.tracks.append(track);
            parts.clear();
        }
    };

    for(const auto& item : tracklist) {
        const QJsonObject obj = item.toObject();
        const QString type    = str(obj, "type_"_L1);
        const QJsonArray subs = obj.value("sub_tracks"_L1).toArray();

        if(type == "heading"_L1) {
            flushParts();
            QString title = str(obj, "title"_L1);
            // Discogs uses "-" as a plain separator
            heading = {.title        = title == "-"_L1 ? QString{} : title,
                       .durationSecs = parseDuration(str(obj, "duration"_L1)),
                       .justSeen     = true};
            continue;
        }

        if(!subs.isEmpty()) {
            flushParts();
            const Track parent = parseTrack(obj);
            QList<Track> children;
            bool partsOfOne{true};
            for(const auto& sub : subs) {
                Track child = parseTrack(sub.toObject());
                if(!child.position.isEmpty() && subTrackBase(child.position, singleMedium).isEmpty()) {
                    partsOfOne = false;
                }
                children.append(child);
            }

            if(partsOfOne && !options.splitSubTracks) {
                QString position = parent.position;
                if(position.isEmpty() && !children.isEmpty()) {
                    position = subTrackBase(children.front().position, singleMedium);
                }
                Track track = mergeParts(children, position, parent.title, parent.durationSecs);
                track.heading = heading.title;
                if(!parent.artists.isEmpty()) {
                    track.artists = parent.artists;
                }
                track.credits.append(parent.credits);
                release.tracks.append(track);
            }
            else {
                for(Track child : children) {
                    child.heading    = heading.title;
                    child.indexTitle = parent.title;
                    if(child.artists.isEmpty()) {
                        child.artists = parent.artists;
                    }
                    child.credits.append(parent.credits);
                    release.tracks.append(child);
                }
            }
            heading.justSeen = false;
            continue;
        }

        if(type == "index"_L1) {
            continue;
        }

        Track track          = parseTrack(obj);
        const QString base   = options.splitSubTracks ? QString{} : subTrackBase(track.position, singleMedium);
        if(!base.isEmpty()) {
            if(parts.isEmpty() || base != partsBase) {
                flushParts();
                partsBase = base;
                // A heading with a length straight before the parts names the whole track
                const bool named = heading.justSeen && heading.durationSecs > 0;
                partsTitle       = named ? heading.title : QString{};
                partsDuration    = named ? heading.durationSecs : 0;
                if(named) {
                    heading.title.clear();
                }
            }
            parts.append(track);
            heading.justSeen = false;
            continue;
        }

        flushParts();
        track.heading = heading.title;
        release.tracks.append(track);
        heading.justSeen = false;
    }
    flushParts();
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
        if(str(obj, "type"_L1) == "Barcode"_L1 && str(obj, "value"_L1).compare("none"_L1, Qt::CaseInsensitive) != 0) {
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

    parseTracklist(release, json.value("tracklist"_L1).toArray(), options);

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
