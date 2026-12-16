#pragma once

#include "core/formatter.h"

#include <QList>

namespace Discogs {
//! As in foo_discogger: write only empty tags, update only existing ones, or both
enum class Action : int
{
    Write = 0,
    Update,
    WriteAndUpdate,
};

struct Mapping
{
    QString tag;
    QString format;
    bool enabled{true};
    Action action{Action::WriteAndUpdate};

    bool operator==(const Mapping&) const = default;
};
using Mappings = QList<Mapping>;

[[nodiscard]] Mappings defaultMappings();
[[nodiscard]] QByteArray serialiseMappings(const Mappings& mappings);
//! Returns the defaults if data is empty or unreadable
[[nodiscard]] Mappings parseMappings(const QByteArray& data);

//! Whether applying @p action replaces @p current with @p value. An empty value never removes a tag.
[[nodiscard]] bool shouldWrite(Action action, const QStringList& current, const QStringList& value);
//! Whether any enabled mapping refers to a field starting with @p prefix
[[nodiscard]] bool usesField(const Mappings& mappings, const QString& prefix);
} // namespace Discogs
