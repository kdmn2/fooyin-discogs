#pragma once

// Raw strings live here because moc cannot parse them in the test source.

inline constexpr auto SampleRelease = R"j({
  "id": 42, "master_id": 7, "title": "Night Drive", "year": 1987, "released": "1987-03-00",
  "country": "UK", "genres": ["Electronic"], "styles": ["Synth-pop", "Ambient"],
  "artists": [{"id": 1, "name": "The Lamps (2)", "join": "&"}, {"id": 2, "name": "Ada Vell", "anv": "A. Vell"}],
  "extraartists": [{"name": "Kim Roe", "role": "Producer", "tracks": "A1 to A2"},
                   {"name": "Lee Poe", "role": "Written-By [Music]", "tracks": "B1"}],
  "labels": [{"id": 9, "name": "Quiet (3)", "catno": "QT-1"}, {"id": 9, "name": "Quiet (3)", "catno": "none"}],
  "formats": [{"name": "Vinyl", "qty": "2", "descriptions": ["LP", "Album"]}],
  "images": [{"type": "secondary", "uri": "https://x/2"}, {"type": "primary", "uri": "https://x/1"}],
  "tracklist": [
    {"type_": "heading", "title": "Dusk"},
    {"type_": "track", "position": "A1", "title": "Ignition", "duration": "3:05"},
    {"type_": "track", "position": "A2", "title": "Ring Road", "duration": "4:00",
     "artists": [{"id": 3, "name": "Guest"}]},
    {"type_": "index", "title": "Suite", "sub_tracks": [
      {"type_": "track", "position": "B1", "title": "Part One", "duration": "2:00"}]},
    {"type_": "track", "position": "C1", "title": "Coda", "duration": "1:30"}
  ]})j";

// Laid out like Yes - Close To The Edge (r11671963) and Steven Wilson - The Raven (r4318160)
inline constexpr auto SuiteRelease = R"j({"formats":[{"name":"CD","qty":"1"}],"tracklist":[
    {"type_":"heading","title":"Close To The Edge","duration":"18:50"},
    {"type_":"track","position":"1.1","title":"The Solid Time Of Change"},
    {"type_":"track","position":"1.2","title":"Total Mass Retain"},
    {"type_":"heading","title":"-"},
    {"type_":"index","title":"And You And I","duration":"10:09","sub_tracks":[
        {"type_":"track","position":"2a","title":"Cord Of Life"},{"type_":"track","position":"2b","title":"Eclipse"}]},
    {"type_":"track","position":"3","title":"Siberian Khatru","duration":"8:57"}]})j";

inline constexpr auto BoxRelease = R"j({"formats":[{"name":"CD","qty":"2"},{"name":"DVD","qty":"1"}],"tracklist":[
    {"type_":"track","position":"CD1-1","title":"a"},{"type_":"track","position":"CD1-2","title":"b"},
    {"type_":"track","position":"CD2-1","title":"c"},{"type_":"heading","title":"-"},
    {"type_":"track","position":"DVD-1","title":"a"},{"type_":"track","position":"DVD-Bonus 1","title":"Gallery"}]})j";

inline constexpr auto TwoCdRelease = R"j({"formats":[{"name":"CD","qty":"2"}],"tracklist":[
    {"type_":"track","position":"1-1","title":"a"},{"type_":"track","position":"1-2","title":"b"},
    {"type_":"track","position":"2-1","title":"c"}]})j";
