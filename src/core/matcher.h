#pragma once

#include "core/models.h"

namespace Discogs {
struct LocalFile
{
    int trackNumber{0};
    int discNumber{0};
    int durationSecs{0};
    QString title;
};

struct MatchOptions
{
    bool useDuration{true};
    bool useNumber{true};
};

/*!
 * For each release track, the index of the file matched to it, or -1.
 * Files with no evidence either way fill the remaining tracks in order.
 */
[[nodiscard]] QList<int> matchTracks(const QList<Track>& tracks, const QList<LocalFile>& files,
                                     const MatchOptions& options = {});
} // namespace Discogs
