#include "core/formatter.h"

#include <algorithm>
#include <vector>

using namespace Qt::StringLiterals;

namespace Discogs {
struct Format::Node
{
    enum class Type : uint8_t
    {
        Sequence,
        Literal,
        Field,
        ArrayField,
        Optional,
        Function,
    };

    Type type{Type::Sequence};
    QString text;
    std::vector<Node> children;
};

namespace {
using Node = Format::Node;

struct Function
{
    QLatin1StringView name;
    int minArgs;
    int maxArgs;
};

constexpr Function Functions[] = {
    {"join"_L1, 1, 2},  {"first"_L1, 1, 1},   {"if"_L1, 2, 3},  {"if2"_L1, 2, 2}, {"unique"_L1, 1, 1},
    {"upper"_L1, 1, 1}, {"lower"_L1, 1, 1},   {"caps"_L1, 1, 1}, {"trim"_L1, 1, 1}, {"replace"_L1, 3, 3},
    {"num"_L1, 2, 2},   {"left"_L1, 2, 2},  {"contains"_L1, 2, 2},
};

class Parser
{
public:
    Parser(const QString& input, QStringList& fields)
        : m_input{input}
        , m_fields{fields}
    { }

    QString error;

    Node parse()
    {
        Node node = sequence({});
        return node;
    }

private:
    [[nodiscard]] bool atEnd() const
    {
        return m_pos >= m_input.size() || !error.isEmpty();
    }

    Node sequence(const QString& terminators)
    {
        Node seq;
        QString literal;
        const auto flush = [&seq, &literal]() {
            if(!literal.isEmpty()) {
                seq.children.push_back({.type = Node::Type::Literal, .text = literal, .children = {}});
                literal.clear();
            }
        };

        while(!atEnd()) {
            const QChar ch = m_input.at(m_pos);
            if(terminators.contains(ch)) {
                break;
            }
            ++m_pos;

            if(ch == u'\'') {
                const auto end = m_input.indexOf(u'\'', m_pos);
                if(end < 0) {
                    error = u"Unterminated quote"_s;
                    break;
                }
                literal += end == m_pos ? u"'"_s : m_input.mid(m_pos, end - m_pos);
                m_pos = end + 1;
            }
            else if(ch == u'%') {
                flush();
                seq.children.push_back(field());
            }
            else if(ch == u'[') {
                flush();
                Node optional{.type = Node::Type::Optional, .text = {}, .children = {}};
                optional.children.push_back(sequence(u"]"_s));
                expect(u']');
                seq.children.push_back(std::move(optional));
            }
            else if(ch == u'$') {
                flush();
                seq.children.push_back(function());
            }
            else {
                literal += ch;
            }
        }
        flush();
        return seq;
    }

    void expect(QChar ch)
    {
        if(!error.isEmpty()) {
            return;
        }
        if(m_pos < m_input.size() && m_input.at(m_pos) == ch) {
            ++m_pos;
        }
        else {
            error = u"Expected '%1'"_s.arg(ch);
        }
    }

    Node field()
    {
        const auto end = m_input.indexOf(u'%', m_pos);
        if(end < 0) {
            error = u"Unterminated %field%"_s;
            return {};
        }
        QString name = m_input.mid(m_pos, end - m_pos).trimmed().toLower();
        m_pos        = end + 1;

        auto type = Node::Type::Field;
        if(name.startsWith(u'<') && name.endsWith(u'>')) {
            type = Node::Type::ArrayField;
            name = name.mid(1, name.size() - 2);
        }
        m_fields.append(name);
        return {.type = type, .text = name, .children = {}};
    }

    Node function()
    {
        const auto open = m_input.indexOf(u'(', m_pos);
        if(open < 0) {
            error = u"Expected '(' after function name"_s;
            return {};
        }
        Node node{.type = Node::Type::Function, .text = m_input.mid(m_pos, open - m_pos).toLower(), .children = {}};
        m_pos = open + 1;

        const auto* known = std::ranges::find_if(Functions, [&node](const Function& f) { return node.text == f.name; });
        if(known == std::end(Functions)) {
            error = u"Unknown function $%1"_s.arg(node.text);
            return node;
        }

        while(error.isEmpty()) {
            node.children.push_back(sequence(u",)"_s));
            if(m_pos < m_input.size() && m_input.at(m_pos) == u',') {
                ++m_pos;
                continue;
            }
            expect(u')');
            break;
        }

        const auto args = static_cast<int>(node.children.size());
        if(error.isEmpty() && (args < known->minArgs || args > known->maxArgs)) {
            error = u"Wrong number of arguments for $%1"_s.arg(node.text);
        }
        return node;
    }

    const QString& m_input;
    QStringList& m_fields;
    qsizetype m_pos{0};
};

struct Result
{
    QStringList values;
    bool hasField{false}; //!< A referenced field had a value
};

bool isTrue(const QStringList& values)
{
    return std::ranges::any_of(values, [](const QString& v) { return !v.isEmpty(); });
}

//! Concatenation: a single value is repeated against each value of a list, two lists pair up
QStringList combine(const QStringList& a, const QStringList& b)
{
    if(a.isEmpty()) {
        return b;
    }
    if(b.isEmpty()) {
        return a;
    }
    const auto size = std::max(a.size(), b.size());
    QStringList out;
    for(qsizetype i{0}; i < size; ++i) {
        const QString left  = a.size() == 1 ? a.front() : a.value(i);
        const QString right = b.size() == 1 ? b.front() : b.value(i);
        out.append(left + right);
    }
    return out;
}

Result eval(const Node& node, const FieldMap& fields);

Result evalFunction(const Node& node, const FieldMap& fields)
{
    std::vector<Result> args;
    for(const Node& child : node.children) {
        args.push_back(eval(child, fields));
    }

    Result result;
    result.hasField = std::ranges::any_of(args, &Result::hasField);
    const QStringList& first = args.front().values;
    const auto arg = [&args](size_t i) { return args.size() > i ? args[i].values.join(u", "_s) : QString{}; };
    const auto map = [&first, &result](const auto& fn) {
        for(const QString& value : first) {
            result.values.append(fn(value));
        }
    };

    const QString& name = node.text;
    if(name == "join"_L1) {
        QStringList present{first};
        present.removeAll(QString{});
        result.values = {present.join(args.size() > 1 ? arg(1) : u", "_s)};
    }
    else if(name == "first"_L1) {
        result.values = first.mid(0, 1);
    }
    else if(name == "if"_L1) {
        if(isTrue(first)) {
            result.values = args[1].values;
        }
        else if(args.size() > 2) {
            result.values = args[2].values;
        }
    }
    else if(name == "if2"_L1) {
        result.values = isTrue(first) ? first : args[1].values;
    }
    else if(name == "contains"_L1) {
        const QString needle = arg(1);
        const bool found = std::ranges::any_of(first, [&needle](const QString& v) {
            return !needle.isEmpty() && v.contains(needle, Qt::CaseInsensitive);
        });
        result.values = {found ? u"1"_s : QString{}};
    }
    else if(name == "unique"_L1) {
        result.values = first;
        result.values.removeDuplicates();
    }
    else if(name == "upper"_L1) {
        map([](const QString& v) { return v.toUpper(); });
    }
    else if(name == "lower"_L1) {
        map([](const QString& v) { return v.toLower(); });
    }
    else if(name == "caps"_L1) {
        map([](QString v) {
            bool start{true};
            for(QChar& ch : v) {
                if(start) {
                    ch = ch.toUpper();
                }
                start = ch.isSpace() || ch == u'-' || ch == u'(';
            }
            return v;
        });
    }
    else if(name == "trim"_L1) {
        map([](const QString& v) { return v.trimmed(); });
    }
    else if(name == "replace"_L1) {
        const QString from = arg(1);
        const QString to   = arg(2);
        map([&from, &to](QString v) { return from.isEmpty() ? v : v.replace(from, to); });
    }
    else if(name == "num"_L1) {
        const int width = arg(1).toInt();
        map([width](const QString& v) {
            bool ok{false};
            v.toInt(&ok);
            return ok ? v.rightJustified(std::clamp(width, 0, 32), u'0') : v;
        });
    }
    else if(name == "left"_L1) {
        const int length = std::max(arg(1).toInt(), 0);
        map([length](const QString& v) { return v.left(length); });
    }
    return result;
}

Result eval(const Node& node, const FieldMap& fields)
{
    switch(node.type) {
        case Node::Type::Literal:
            return {.values = {node.text}};
        case Node::Type::Field:
        case Node::Type::ArrayField: {
            QStringList values = fields.value(node.text);
            values.removeAll(QString{});
            if(node.type == Node::Type::Field && values.size() > 1) {
                values = {values.join(u", "_s)};
            }
            const bool found = !values.isEmpty();
            if(!found) {
                values = {QString{}};
            }
            return {.values = values, .hasField = found};
        }
        case Node::Type::Optional: {
            Result inner = eval(node.children.front(), fields);
            return inner.hasField ? inner : Result{};
        }
        case Node::Type::Function:
            return evalFunction(node, fields);
        case Node::Type::Sequence: {
            Result result;
            for(const Node& child : node.children) {
                const Result part = eval(child, fields);
                result.values     = combine(result.values, part.values);
                result.hasField   = result.hasField || part.hasField;
            }
            return result;
        }
    }
    return {};
}
} // namespace

Format::Format(const QString& pattern)
{
    Parser parser{pattern, m_fields};
    m_root  = std::make_unique<Node>(parser.parse());
    m_error = parser.error;
}

Format::~Format()                            = default;
Format::Format(Format&&) noexcept            = default;
Format& Format::operator=(Format&&) noexcept = default;

QString Format::error() const
{
    return m_error;
}

QStringList Format::evaluate(const FieldMap& fields) const
{
    if(!m_error.isEmpty()) {
        return {};
    }
    QStringList values = eval(*m_root, fields).values;
    values.removeAll(QString{});
    return values;
}

QStringList Format::fields() const
{
    return m_fields;
}
} // namespace Discogs
