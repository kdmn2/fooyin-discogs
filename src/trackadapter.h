#pragma once

#include "core/matcher.h"

#include <core/track.h>

namespace Discogs {
[[nodiscard]] QStringList readTag(const Fooyin::Track& track, const QString& tag);
void writeTag(Fooyin::Track& track, const QString& tag, const QStringList& values);
[[nodiscard]] LocalFile toLocalFile(const Fooyin::Track& track);
//! The Discogs release ID shared by all tracks, or 0
[[nodiscard]] qint64 commonReleaseId(const Fooyin::TrackList& tracks);
} // namespace Discogs
