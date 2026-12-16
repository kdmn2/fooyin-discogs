#pragma once

#include "core/mapping.h"

#include <QString>

namespace Fooyin {
class SettingsManager;
}

namespace Discogs {
struct Config
{
    // Names and numbering
    bool useAnv{false};
    bool moveThe{false};
    bool stripSuffix{true};
    bool padTrackNumbers{true};
    bool numberPerDisc{true};
    // Matching
    bool matchDuration{true};
    bool matchNumber{true};
    bool skipVideo{true};
    bool splitSubTracks{false};
    bool autoSearch{true};
    // Artwork
    bool saveAlbumArt{false};
    bool albumArtAll{false};
    bool albumArtOverwrite{false};
    bool embedAlbumArt{false};
    bool saveArtistArt{false};
    bool artistArtOverwrite{false};
    QString albumArtName{QStringLiteral("cover")};
    QString artistArtName{QStringLiteral("artist")};

    Mappings mappings{defaultMappings()};
};

[[nodiscard]] Config loadConfig(const Fooyin::SettingsManager& settings);
void saveConfig(Fooyin::SettingsManager& settings, const Config& config);
} // namespace Discogs
