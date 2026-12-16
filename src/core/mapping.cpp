#include "core/mapping.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace Discogs {
Mappings defaultMappings()
{
    const auto on  = [](const QString& tag, const QString& format) { return Mapping{tag, format}; };
    const auto off = [](const QString& tag, const QString& format) { return Mapping{tag, format, false}; };

    return {
        on(u"TITLE"_s, u"%track_title%"_s),
        on(u"ARTIST"_s, u"%<artists>%"_s),
        on(u"ALBUM"_s, u"%release_title%"_s),
        on(u"ALBUMARTIST"_s, u"%release_artist%"_s),
        on(u"DATE"_s, u"$if2(%release_year%,%master_release_year%)"_s),
        on(u"GENRE"_s, u"%<release_genres>%"_s),
        on(u"STYLE"_s, u"%<release_styles>%"_s),
        on(u"TRACKNUMBER"_s, u"%track_number%"_s),
        on(u"TRACKTOTAL"_s, u"%track_total%"_s),
        on(u"DISCNUMBER"_s, u"%disc_number%"_s),
        on(u"DISCTOTAL"_s, u"%total_discs%"_s),
        on(u"DISCOGS_LABEL"_s, u"$unique(%<release_labels>%)"_s),
        on(u"DISCOGS_CATALOG"_s, u"$unique(%<release_catalog_numbers>%)"_s),
        on(u"DISCOGS_COUNTRY"_s, u"%release_country%"_s),
        on(u"DISCOGS_RELEASED"_s, u"%release_date%"_s),
        on(u"DISCOGS_MASTER_RELEASE_YEAR"_s, u"%master_release_year%"_s),
        on(u"DISCOGS_RELEASE_ID"_s, u"%release_id%"_s),
        on(u"DISCOGS_MASTER_RELEASE_ID"_s, u"%master_release_id%"_s),
        on(u"DISCOGS_ARTIST_ID"_s, u"%<artist_ids>%"_s),
        on(u"DISCOGS_LABEL_ID"_s, u"$unique(%<release_label_ids>%)"_s),
        off(u"COMPOSER"_s, u"$unique(%<credit_composers>%)"_s),
        off(u"DISCOGS_FORMAT"_s, u"%release_format%"_s),
        off(u"DISCOGS_BARCODE"_s, u"%<release_barcodes>%"_s),
        off(u"DISCOGS_SERIES"_s, u"%<release_series>%"_s),
        off(u"DISCOGS_RATING"_s, u"%release_rating%"_s),
        off(u"DISCOGS_VOTES"_s, u"%release_votes%"_s),
        off(u"DISCOGS_CREDIT_FEATURING"_s, u"%<credit_featuring>%"_s),
        off(u"DISCOGS_CREDIT_REMIXED_BY"_s, u"%<credit_remixers>%"_s),
        off(u"DISCOGS_CREDIT_PRODUCER"_s, u"%<credit_producers>%"_s),
        off(u"DISCOGS_RELEASE_CREDITS"_s, u"%<release_credits>%"_s),
        off(u"DISCOGS_TRACK_CREDITS"_s, u"%<track_credits>%"_s),
        off(u"DISCOGS_ARTIST_REALNAME"_s, u"%<artist_realname>%"_s),
        off(u"DISCOGS_ARTIST_MEMBERS"_s, u"%<artist_members>%"_s),
        off(u"DISCOGS_RELEASE_NOTES"_s, u"%release_notes%"_s),
        off(u"DISCOGS_TRACK_HEADING"_s, u"%track_heading%"_s),
        off(u"DISCOGS_INDEX_TRACK_TITLE"_s, u"%track_index_title%"_s),
        off(u"DISCOGS_SUBTRACKS"_s, u"%<track_subtrack_titles>%"_s),
        off(u"VINYLTRACK"_s, u"$if($contains(%release_media%,Vinyl),%track_position%)"_s),
    };
}

QByteArray serialiseMappings(const Mappings& mappings)
{
    QJsonArray array;
    for(const Mapping& m : mappings) {
        array.append(QJsonObject{{u"tag"_s, m.tag},
                                 {u"format"_s, m.format},
                                 {u"enabled"_s, m.enabled},
                                 {u"action"_s, static_cast<int>(m.action)}});
    }
    return QJsonDocument{array}.toJson(QJsonDocument::Compact);
}

Mappings parseMappings(const QByteArray& data)
{
    const QJsonDocument doc = QJsonDocument::fromJson(data);
    if(!doc.isArray()) {
        return defaultMappings();
    }

    Mappings out;
    for(const auto& item : doc.array()) {
        const QJsonObject obj = item.toObject();
        const int action      = std::clamp(obj.value("action"_L1).toInt(2), 0, 2);
        out.append({.tag     = obj.value("tag"_L1).toString().trimmed().toUpper(),
                    .format  = obj.value("format"_L1).toString(),
                    .enabled = obj.value("enabled"_L1).toBool(true),
                    .action  = static_cast<Action>(action)});
    }
    return out;
}

bool shouldWrite(Action action, const QStringList& current, const QStringList& value)
{
    if(value.isEmpty() || value == current) {
        return false;
    }
    const bool empty = std::ranges::all_of(current, [](const QString& v) { return v.isEmpty(); });
    switch(action) {
        case Action::Write:
            return empty;
        case Action::Update:
            return !empty;
        case Action::WriteAndUpdate:
            return true;
    }
    return false;
}

bool usesField(const Mappings& mappings, const QString& prefix)
{
    return std::ranges::any_of(mappings, [&prefix](const Mapping& m) {
        return m.enabled && std::ranges::any_of(Format{m.format}.fields(), [&prefix](const QString& field) {
                   return field.startsWith(prefix);
               });
    });
}
} // namespace Discogs
