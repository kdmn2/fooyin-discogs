#include "settings.h"

#include <utils/settings/settingsmanager.h>

using namespace Qt::StringLiterals;

namespace Discogs {
namespace {
//! Calls fn(key, member) for every stored option
template <typename ConfigType, typename Fn>
void forEachOption(ConfigType& c, const Fn& fn)
{
    fn(u"Discogs/UseAnv"_s, c.useAnv);
    fn(u"Discogs/MoveThe"_s, c.moveThe);
    fn(u"Discogs/StripSuffix"_s, c.stripSuffix);
    fn(u"Discogs/PadTrackNumbers"_s, c.padTrackNumbers);
    fn(u"Discogs/NumberPerDisc"_s, c.numberPerDisc);
    fn(u"Discogs/MatchDuration"_s, c.matchDuration);
    fn(u"Discogs/MatchNumber"_s, c.matchNumber);
    fn(u"Discogs/SkipVideo"_s, c.skipVideo);
    fn(u"Discogs/SplitSubTracks"_s, c.splitSubTracks);
    fn(u"Discogs/AutoSearch"_s, c.autoSearch);
    fn(u"Discogs/SaveAlbumArt"_s, c.saveAlbumArt);
    fn(u"Discogs/AlbumArtAll"_s, c.albumArtAll);
    fn(u"Discogs/AlbumArtOverwrite"_s, c.albumArtOverwrite);
    fn(u"Discogs/EmbedAlbumArt"_s, c.embedAlbumArt);
    fn(u"Discogs/SaveArtistArt"_s, c.saveArtistArt);
    fn(u"Discogs/ArtistArtOverwrite"_s, c.artistArtOverwrite);
    fn(u"Discogs/AlbumArtName"_s, c.albumArtName);
    fn(u"Discogs/ArtistArtName"_s, c.artistArtName);
}
} // namespace

Config loadConfig(const Fooyin::SettingsManager& settings)
{
    Config config;
    forEachOption(config, [&settings](const QString& key, auto& value) {
        using Type = std::remove_reference_t<decltype(value)>;
        value      = settings.fileValue(key, QVariant::fromValue(value)).template value<Type>();
    });
    config.mappings = parseMappings(settings.fileValue(u"Discogs/Mappings"_s).toByteArray());
    return config;
}

void saveConfig(Fooyin::SettingsManager& settings, const Config& config)
{
    forEachOption(config, [&settings](const QString& key, const auto& value) {
        settings.fileSet(key, QVariant::fromValue(value));
    });
    settings.fileSet(u"Discogs/Mappings"_s, serialiseMappings(config.mappings));
}
} // namespace Discogs
