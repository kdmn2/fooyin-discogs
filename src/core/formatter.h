#pragma once

#include <QHash>
#include <QString>
#include <QStringList>

#include <memory>

namespace Discogs {
//! Field name (lower case) to its values
using FieldMap = QHash<QString, QStringList>;

/*!
 * Tag format strings, modelled on foo_discogger's title formatting with arrays.
 *
 *   %field%          values joined with ", "
 *   %<field>%        values kept separate (written as a multi-value tag)
 *   [ ... ]          dropped unless a field inside it has a value
 *   'text'           literal text ('' is a single quote)
 *   $function(a,b)   join, first, if, if2, unique, upper, lower, caps, trim, replace, num, left, contains
 */
class Format
{
public:
    explicit Format(const QString& pattern);
    ~Format();
    Format(Format&&) noexcept;
    Format& operator=(Format&&) noexcept;

    [[nodiscard]] QString error() const;
    //! Empty strings are removed from the result
    [[nodiscard]] QStringList evaluate(const FieldMap& fields) const;
    //! Field names referenced by the pattern
    [[nodiscard]] QStringList fields() const;

    struct Node;

private:
    std::unique_ptr<Node> m_root;
    QString m_error;
    QStringList m_fields;
};
} // namespace Discogs
