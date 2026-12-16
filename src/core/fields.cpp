#include "core/fields.h"

#include <QRegularExpression>

using namespace Qt::StringLiterals;

namespace Discogs {
namespace {
QStringList one(const QString& value)
{
    return value.isEmpty() ? QStringList{} : QStringList{value};
}

QStringList number(qint64 value)
{
    return value > 0 ? QStringList{QString::number(value)} : QStringList{};
}

//! Whether a release credit limited to e.g. "1 to 3, 7" covers this position
bool creditApplies(const QString& tracks, const Track& track, const Release& release)
{
    if(tracks.isEmpty()) {
        return true;
    }

    const auto indexOf = [&release](const QString& position) {
        for(qsizetype i{0}; i < release.tracks.size(); ++i) {
            if(release.tracks.at(i).position.compare(position.trimmed(), Qt::CaseInsensitive) == 0) {
                return i;
            }
        }
        return qsizetype{-1};
    };

    static const QRegularExpression range{u"\\s+to\\s+"_s};
    for(const QString& part : tracks.split(u',', Qt::SkipEmptyParts)) {
        const QStringList ends = part.trimmed().split(range);
        if(ends.size() == 2) {
            const auto from = indexOf(ends.at(0));
            const auto to   = indexOf(ends.at(1));
            const auto pos  = indexOf(track.position);
            if(from >= 0 && to >= 0 && pos >= from && pos <= to) {
                return true;
            }
        }
        else if(part.trimmed().compare(track.position, Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    return false;
}

QStringList creditedAs(const Artists& credits, const QStringList& roles, const NameOptions& options)
{
    QStringList out;
    for(const Artist& artist : credits) {
        // "Remix [Additional], Producer" lists two roles
        QString role = artist.role;
        static const QRegularExpression detail{u"\\s*\\[[^\\]]*\\]"_s};
        role.remove(detail);
        for(const QString& part : role.split(u',')) {
            if(roles.contains(part.trimmed(), Qt::CaseInsensitive)) {
                out.append(displayName(artist, options));
                break;
            }
        }
    }
    out.removeDuplicates();
    return out;
}

QStringList creditLines(const Artists& credits, const NameOptions& options)
{
    QStringList out;
    for(const Artist& artist : credits) {
        out.append(artist.role + u" - "_s + displayName(artist, options));
    }
    return out;
}

QString formatDescription(const Release& release)
{
    QStringList out;
    for(const auto& format : release.formats) {
        QString text = format.qty > 1 ? u"%1 x %2"_s.arg(format.qty).arg(format.name) : format.name;
        if(!format.descriptions.isEmpty()) {
            text += u", "_s + format.descriptions.join(u", "_s);
        }
        if(!format.text.isEmpty()) {
            text += u", "_s + format.text;
        }
        out.append(text);
    }
    return out.join(u"; "_s);
}
} // namespace

FieldMap buildFields(const Release& release, const Track& track, const FieldOptions& options, const ExtraData& extra)
{
    FieldMap f;
    const NameOptions& names = options.names;

    f[u"release_id"_s]           = number(release.id);
    f[u"master_release_id"_s]    = number(release.masterId);
    f[u"master_release_year"_s]  = number(extra.masterYear);
    f[u"release_title"_s]        = one(release.title);
    f[u"release_artists"_s]      = artistNames(release.artists, names);
    f[u"release_artist"_s]       = one(joinArtists(release.artists, names));
    f[u"release_country"_s]      = one(release.country);
    f[u"release_year"_s]         = number(release.year);
    f[u"release_genres"_s]       = release.genres;
    f[u"release_styles"_s]       = release.styles;
    f[u"release_notes"_s]        = one(release.notes);
    f[u"release_barcodes"_s]     = release.barcodes;
    f[u"release_url"_s]          = one(release.uri);
    f[u"release_date_added"_s]   = one(release.dateAdded);
    f[u"release_date_changed"_s] = one(release.dateChanged);
    f[u"release_submitter"_s]    = one(release.submitter);
    f[u"release_rating"_s]   = release.ratingCount > 0 ? one(QString::number(release.rating, 'f', 2)) : QStringList{};
    f[u"release_votes"_s]    = number(release.ratingCount);
    f[u"release_have"_s]     = number(release.have);
    f[u"release_want"_s]     = number(release.want);
    f[u"release_format"_s]   = one(formatDescription(release));
    f[u"release_credits"_s]  = creditLines(release.credits, names);

    // "1987-00-00" style dates have unknown parts as zero
    const QStringList date = release.released.split(u'-');
    QStringList known;
    for(const QString& part : date) {
        if(part.toInt() == 0) {
            break;
        }
        known.append(part);
    }
    f[u"release_date"_s]  = one(known.join(u'-'));
    f[u"release_month"_s] = one(known.value(1));
    f[u"release_day"_s]   = one(known.value(2));

    for(const auto& label : release.labels) {
        f[u"release_labels"_s].append(cleanName(label.name, {}));
        f[u"release_label_ids"_s].append(number(label.id));
        // Discogs uses the literal "none" for an absent catalogue number
        if(label.catno.compare("none"_L1, Qt::CaseInsensitive) != 0) {
            f[u"release_catalog_numbers"_s].append(one(label.catno));
        }
    }
    for(const auto& series : release.series) {
        f[u"release_series"_s].append(series.name);
        f[u"release_series_numbers"_s].append(one(series.catno));
    }
    for(const auto& format : release.formats) {
        f[u"release_media"_s].append(format.name);
    }

    const int pad = options.padTrackNumbers ? 2 : 1;
    int discTracks{0};
    for(const Track& other : release.tracks) {
        discTracks += other.disc == track.disc ? 1 : 0;
    }
    const int trackNumber = options.numberPerDisc ? track.numberOnDisc : track.sequence;
    const int trackTotal  = options.numberPerDisc ? discTracks : static_cast<int>(release.tracks.size());

    f[u"track_number"_s]         = {u"%1"_s.arg(trackNumber, pad, 10, QChar{u'0'})};
    f[u"track_total"_s]          = number(trackTotal);
    f[u"total_tracks"_s]         = number(release.tracks.size());
    f[u"disc_number"_s]          = number(track.disc);
    f[u"total_discs"_s]          = number(release.discCount);
    f[u"track_position"_s]       = one(track.position);
    f[u"track_title"_s]          = one(track.title);
    f[u"track_heading"_s]        = one(track.heading);
    f[u"track_index_title"_s]    = one(track.indexTitle);
    f[u"track_subtrack_titles"_s] = track.subTitles;
    f[u"track_duration"_s]
        = track.durationSecs > 0
            ? one(u"%1:%2"_s.arg(track.durationSecs / 60).arg(track.durationSecs % 60, 2, 10, QChar{u'0'}))
            : QStringList{};

    const Artists& artists = track.artists.isEmpty() ? release.artists : track.artists;
    f[u"artists"_s]        = artistNames(artists, names);
    f[u"artist"_s]         = one(joinArtists(artists, names));
    for(const Artist& artist : artists) {
        f[u"artist_ids"_s].append(number(artist.id));
    }

    Artists credits = track.credits;
    for(const Artist& credit : release.credits) {
        if(creditApplies(credit.tracks, track, release)) {
            credits.append(credit);
        }
    }
    f[u"track_credits"_s]    = creditLines(track.credits, names);
    f[u"credit_composers"_s] = creditedAs(credits, {u"Composed By"_s, u"Written-By"_s, u"Written By"_s}, names);
    f[u"credit_lyricists"_s] = creditedAs(credits, {u"Lyrics By"_s, u"Words By"_s}, names);
    f[u"credit_producers"_s] = creditedAs(credits, {u"Producer"_s, u"Co-producer"_s}, names);
    f[u"credit_remixers"_s]  = creditedAs(credits, {u"Remix"_s}, names);
    f[u"credit_featuring"_s] = creditedAs(credits, {u"Featuring"_s}, names);
    f[u"credit_vocals"_s]    = creditedAs(credits, {u"Vocals"_s, u"Lead Vocals"_s}, names);

    for(const ArtistInfo& info : extra.artists) {
        f[u"artist_realname"_s].append(one(info.realName));
        f[u"artist_profile"_s].append(one(info.profile));
        f[u"artist_urls"_s].append(info.urls);
        f[u"artist_name_variations"_s].append(info.nameVariations);
        f[u"artist_aliases"_s].append(info.aliases);
        f[u"artist_members"_s].append(info.members);
        f[u"artist_groups"_s].append(info.groups);
    }

    return f;
}

QStringList fieldNames()
{
    Release release;
    release.labels.append(Label{});
    release.series.append(Label{});
    release.formats.append(Medium{});
    release.tracks.append(Track{});
    ExtraData extra;
    extra.artists.append(ArtistInfo{});
    Track track;
    track.artists.append(Artist{});

    QStringList names = buildFields(release, track, {}, extra).keys();
    names.sort();
    return names;
}
} // namespace Discogs
