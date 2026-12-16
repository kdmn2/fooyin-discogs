#pragma once

#include "core/formatter.h"
#include "core/models.h"

namespace Discogs {
struct FieldOptions
{
    NameOptions names;
    bool padTrackNumbers{true};
    bool numberPerDisc{true};
};

struct ExtraData
{
    QList<ArtistInfo> artists; //!< Details of the release artists, only if fetched
    int masterYear{0};
};

//! All format fields for one track of a release
[[nodiscard]] FieldMap buildFields(const Release& release, const Track& track, const FieldOptions& options,
                                   const ExtraData& extra = {});
//! Names of every field buildFields() can produce
[[nodiscard]] QStringList fieldNames();
} // namespace Discogs
