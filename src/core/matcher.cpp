#include "core/matcher.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace Discogs {
namespace {
QString normalised(const QString& title)
{
    QString out;
    for(const QChar ch : title) {
        if(ch.isLetterOrNumber()) {
            out += ch.toCaseFolded();
        }
    }
    return out;
}

int score(const Track& track, const LocalFile& file, const MatchOptions& options)
{
    int total{0};

    if(const QString title = normalised(track.title); !title.isEmpty() && title == normalised(file.title)) {
        total += 100;
    }

    if(options.useNumber && file.trackNumber > 0) {
        const bool discKnown = file.discNumber > 0;
        if(file.trackNumber == track.numberOnDisc && (!discKnown || file.discNumber == track.disc)) {
            total += discKnown ? 40 : 30;
        }
    }

    if(options.useDuration && track.durationSecs > 0 && file.durationSecs > 0) {
        const int diff = std::abs(track.durationSecs - file.durationSecs);
        if(diff <= 2) {
            total += 50 - diff * 5;
        }
        else if(diff <= 8) {
            total += 20;
        }
    }

    return total;
}
} // namespace

QList<int> matchTracks(const QList<Track>& tracks, const QList<LocalFile>& files, const MatchOptions& options)
{
    struct Candidate
    {
        int score;
        int distance;
        int track;
        int file;
    };

    std::vector<Candidate> candidates;
    for(int t{0}; t < tracks.size(); ++t) {
        for(int f{0}; f < files.size(); ++f) {
            if(const int s = score(tracks.at(t), files.at(f), options); s > 0) {
                candidates.push_back({s, std::abs(t - f), t, f});
            }
        }
    }
    // Best score first; ties go to the pair closest in running order
    std::ranges::stable_sort(candidates, [](const Candidate& a, const Candidate& b) {
        return a.score != b.score ? a.score > b.score : a.distance < b.distance;
    });

    QList<int> result(tracks.size(), -1);
    std::vector<bool> used(static_cast<size_t>(files.size()), false);
    for(const Candidate& c : candidates) {
        if(result.at(c.track) < 0 && !used[c.file]) {
            result[c.track] = c.file;
            used[c.file]    = true;
        }
    }

    int next{0};
    for(int& match : result) {
        if(match >= 0) {
            continue;
        }
        while(next < files.size() && used[next]) {
            ++next;
        }
        if(next < files.size()) {
            match      = next;
            used[next] = true;
        }
    }

    return result;
}
} // namespace Discogs
