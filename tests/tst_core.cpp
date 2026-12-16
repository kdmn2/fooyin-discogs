#include "core/fields.h"
#include "core/mapping.h"
#include "core/matcher.h"
#include "fixtures.h"

#include <QJsonDocument>
#include <QTest>

using namespace Discogs;
using namespace Qt::StringLiterals;

namespace {
Release sample()
{
    return parseRelease(QJsonDocument::fromJson(SampleRelease).object());
}

QStringList run(const QString& pattern, const FieldMap& fields)
{
    const Format format{pattern};
    return format.error().isEmpty() ? format.evaluate(fields) : QStringList{u"ERROR"_s};
}
} // namespace

class CoreTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void durationsAndIds()
    {
        QCOMPARE(parseDuration(u"3:05"_s), 185);
        QCOMPARE(parseDuration(u"1:02:03"_s), 3723);
        QCOMPARE(parseDuration(u"x"_s), 0);
        for(const auto& text : {u"249504"_s, u"[r249504]"_s, u"r249504"_s,
                                u"https://www.discogs.com/release/249504-Some-Title"_s,
                                u"https://www.discogs.com/de/release/249504"_s}) {
            QCOMPARE(parseReleaseId(text), 249504);
        }
        QCOMPARE(parseReleaseId(u"https://www.discogs.com/master/5"_s), 0);
        QCOMPARE(parseReleaseId(u"abc"_s), 0);
    }

    void release()
    {
        const Release r = sample();
        QCOMPARE(r.tracks.size(), 4);
        QCOMPARE(r.tracks[0].heading, u"Dusk"_s);
        QCOMPARE(r.tracks[2].indexTitle, u"Suite"_s);
        // Vinyl sides A and B are disc 1, C starts disc 2
        QCOMPARE(r.discCount, 2);
        QCOMPARE(r.tracks[2].disc, 1);
        QCOMPARE(r.tracks[2].numberOnDisc, 3);
        QCOMPARE(r.tracks[3].disc, 2);
        QCOMPARE(r.tracks[3].numberOnDisc, 1);
        QVERIFY(r.images.front().primary);
    }

    void cdDiscNumbers()
    {
        const auto r = parseRelease(QJsonDocument::fromJson(TwoCdRelease).object());
        QCOMPARE(r.discCount, 2);
        QCOMPARE(r.tracks[2].disc, 2);
        QCOMPARE(r.tracks[2].numberOnDisc, 1);
    }

    void subTracks()
    {
        const QJsonObject json = QJsonDocument::fromJson(SuiteRelease).object();
        const Release r        = parseRelease(json);
        QCOMPARE(r.tracks.size(), 3);
        QCOMPARE(r.tracks[0].position, u"1"_s);
        QCOMPARE(r.tracks[0].title, u"Close To The Edge"_s);
        QCOMPARE(r.tracks[0].durationSecs, 1130);
        QCOMPARE(r.tracks[0].subTitles, (QStringList{u"The Solid Time Of Change"_s, u"Total Mass Retain"_s}));
        QVERIFY(r.tracks[0].heading.isEmpty());
        QCOMPARE(r.tracks[1].title, u"And You And I"_s);
        QCOMPARE(r.tracks[1].position, u"2"_s);
        QVERIFY(r.tracks[2].heading.isEmpty());
        QCOMPARE(r.tracks[2].numberOnDisc, 3);

        const Release split = parseRelease(json, {.splitSubTracks = true});
        QCOMPARE(split.tracks.size(), 5);
        QCOMPARE(split.tracks[2].indexTitle, u"And You And I"_s);
    }

    void videoDiscs()
    {
        const QJsonObject json = QJsonDocument::fromJson(BoxRelease).object();
        const Release audio    = parseRelease(json);
        QCOMPARE(audio.tracks.size(), 3);
        QCOMPARE(audio.discCount, 2);
        const Release all = parseRelease(json, {.skipVideo = false});
        QCOMPARE(all.discCount, 3);
        QCOMPARE(all.tracks[4].disc, 3);
        QCOMPARE(all.tracks[4].numberOnDisc, 2);
    }

    void names()
    {
        const Release r = sample();
        QCOMPARE(joinArtists(r.artists, {}), u"The Lamps & Ada Vell"_s);
        QCOMPARE(joinArtists(r.artists, {.useAnv = true, .moveThe = true}), u"Lamps, The & A. Vell"_s);
    }

    void format()
    {
        const FieldMap f{{u"a"_s, {u"x"_s, u"y"_s}}, {u"b"_s, {u"one"_s}}, {u"n"_s, {u"7"_s}}};
        QCOMPARE(run(u"%a%"_s, f), QStringList{u"x, y"_s});
        QCOMPARE(run(u"%<a>%"_s, f), (QStringList{u"x"_s, u"y"_s}));
        QCOMPARE(run(u"%b%: %<a>%"_s, f), (QStringList{u"one: x"_s, u"one: y"_s}));
        QCOMPARE(run(u"%b%[ (%missing%)]"_s, f), QStringList{u"one"_s});
        QCOMPARE(run(u"$if2(%missing%,%b%)"_s, f), QStringList{u"one"_s});
        QCOMPARE(run(u"$num(%n%,3)"_s, f), QStringList{u"007"_s});
        QCOMPARE(run(u"$join(%<a>%,' / ')"_s, f), QStringList{u"x / y"_s});
        QCOMPARE(run(u"$upper($first(%<a>%))"_s, f), QStringList{u"X"_s});
        QCOMPARE(run(u"$if($contains(%b%,ON),yes,no)"_s, f), QStringList{u"yes"_s});
        QCOMPARE(run(u"'100%' ''"_s, f), QStringList{u"100% '"_s});
        QCOMPARE(run(u"%missing%"_s, f), QStringList{});
        for(const auto& bad : {u"%a"_s, u"$nope(1)"_s, u"[x"_s, u"$if(1)"_s, u"'"_s}) {
            QVERIFY2(!Format{bad}.error().isEmpty(), qPrintable(bad));
        }
    }

    void fields()
    {
        const Release r = sample();
        const auto a2   = buildFields(r, r.tracks[1], {});
        QCOMPARE(a2.value(u"track_number"_s), QStringList{u"02"_s});
        QCOMPARE(a2.value(u"track_total"_s), QStringList{u"3"_s});
        QCOMPARE(a2.value(u"artists"_s), QStringList{u"Guest"_s});
        QCOMPARE(a2.value(u"release_date"_s), QStringList{u"1987-03"_s});
        QCOMPARE(a2.value(u"release_catalog_numbers"_s), QStringList{u"QT-1"_s});
        QCOMPARE(a2.value(u"credit_producers"_s), QStringList{u"Kim Roe"_s});
        QVERIFY(a2.value(u"credit_composers"_s).isEmpty());
        const auto b1 = buildFields(r, r.tracks[2], {.numberPerDisc = false});
        QCOMPARE(b1.value(u"credit_composers"_s), QStringList{u"Lee Poe"_s});
        QCOMPARE(b1.value(u"track_total"_s), QStringList{u"4"_s});
        QVERIFY(fieldNames().contains(u"artist_members"_s));
    }

    void defaultFormatsAreValid()
    {
        const QStringList known = fieldNames();
        for(const Mapping& m : defaultMappings()) {
            const Format format{m.format};
            QVERIFY2(format.error().isEmpty(), qPrintable(m.tag + u": "_s + format.error()));
            for(const QString& field : format.fields()) {
                QVERIFY2(known.contains(field), qPrintable(field));
            }
        }
        const Release r = sample();
        QCOMPARE(Format{u"$if($contains(%release_media%,Vinyl),%track_position%)"_s}.evaluate(
                     buildFields(r, r.tracks[0], {})),
                 QStringList{u"A1"_s});
    }

    void mappings()
    {
        const Mappings defaults = defaultMappings();
        QCOMPARE(parseMappings(serialiseMappings(defaults)), defaults);
        QCOMPARE(parseMappings("garbage"), defaults);

        QVERIFY(shouldWrite(Action::Write, {}, {u"a"_s}));
        QVERIFY(!shouldWrite(Action::Write, {u"b"_s}, {u"a"_s}));
        QVERIFY(shouldWrite(Action::Update, {u"b"_s}, {u"a"_s}));
        QVERIFY(!shouldWrite(Action::Update, {}, {u"a"_s}));
        QVERIFY(!shouldWrite(Action::WriteAndUpdate, {u"a"_s}, {u"a"_s}));
        QVERIFY(!shouldWrite(Action::WriteAndUpdate, {u"a"_s}, {}));
        QVERIFY(usesField(defaults, u"master_release_year"_s));
        QVERIFY(!usesField(defaults, u"artist_profile"_s));
    }

    void matching()
    {
        const Release r = sample();
        // Shuffled files are put right by duration alone
        QCOMPARE(matchTracks(r.tracks, {{.durationSecs = 90}, {.durationSecs = 120}, {.durationSecs = 186},
                                        {.durationSecs = 241}}),
                 (QList<int>{2, 3, 1, 0}));
        // and by title
        QCOMPARE(matchTracks(r.tracks, {{.title = u"coda"_s}, {.title = u"ring-road"_s}, {.title = u"part one"_s},
                                        {.title = u"IGNITION"_s}}),
                 (QList<int>{3, 1, 2, 0}));
        // With nothing to go on, keep the given order; missing files stay unmatched
        QCOMPARE(matchTracks(r.tracks, {{}, {}}), (QList<int>{0, 1, -1, -1}));
    }
};

QTEST_APPLESS_MAIN(CoreTest)
#include "tst_core.moc"
