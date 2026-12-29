# Discogs Tagger for fooyin

A [fooyin](https://github.com/fooyin/fooyin) plugin that tags your files with release data and artwork from
[Discogs](https://www.discogs.com). It is a new implementation for fooyin (Qt/C++23), modelled on the features
and workflow of the foobar2000 component [foo_discogger](https://github.com/lxsdd/foo_discogger).
It shares no code with foo_discogger.

![Matching](screenshots/2-match.png)

## Features

- **Find the exact release:** searches by artist and title. Browse an artist's discography, open a master
  release to see all its versions, filter by title, year, format, label, catalogue number or country, or paste
  a release ID or discogs.com URL.
  Each release shows its track count, in bold when it equals the number of selected files. Counts are
  fetched for the rows on screen, at low priority, so they never hold up a search or slow the list down.
- **Match tracks to files** by title, duration and track/disc number. Move files up or down, or leave one out.
  Handles vinyl sides (A1, B2…), multi-disc numbering (1-05, CD2-3), headings and index tracks. Video discs
  (DVD, Blu-ray) are skipped by default. A track made of named parts (e.g. "3a, 3b" or "1.1, 1.2", as in
  prog suites or classical works) counts as one track, with the part names in `%<track_subtrack_titles>%`.
  An option treats each part as its own file instead.
- **Preview before writing:** each tag shows its current and new value, per file. Untick any tag you don't
  want to change.
- **Editable tag mappings:** each tag has a format string and an action. *Write* fills only empty tags,
  *Update* changes only existing ones, *Write and update* does both. The format language follows
  foo_discogger's array idea:
  - `%field%` joins multiple values, `%<field>%` writes them as a multi-value tag
  - `[ ... ]` is dropped when its fields are empty, `'text'` is a literal
  - `$join $first $if $if2 $unique $upper $lower $caps $trim $replace $num $left $contains`
  - About 70 fields, covering release, label, format, series, community rating, credits (composers,
    producers, remixers, featuring…), per-track positions and headings, and artist details (real name,
    members, aliases…). Hover the help text in the mappings tab to see them all.
- **Artwork:** saves the front cover, optionally every release image, and the artist picture to the album
  folder, or embeds the cover in the files.
- **Update tags from stored release:** retags files that already carry `DISCOGS_RELEASE_ID` without searching.
- **Open release / master / artist page** in the browser.
- **DATE** falls back to the master release year when Discogs doesn't know the year of a particular pressing.
- **Name options:** use the artist name variation printed on the release, move "The" to the end, strip
  Discogs' "(2)" suffixes, pad track numbers, number tracks per disc.
- Respects the Discogs rate limit, caches responses in memory and uses fooyin's proxy settings.
- Stores the access token with fooyin's account store, the same way fooyin stores scrobbler credentials.

The menu is **right-click → Tagging → Discogs**. Every action can also get a shortcut under
*Settings → Shortcuts*.

## Setup

1. Create a personal access token at <https://www.discogs.com/settings/developers> ("Generate new token").
2. Install the plugin (below), then open **Tagging → Discogs → Settings…** and paste the token.

## Install

`dist/fooyin-discogs-linux-x64.fyplugin` is built for fooyin **0.16.x** on Linux x64. Install it with fooyin's
plugin settings page (*Settings → Plugins → Install*). You can also unpack the `.so` inside it into
`~/.local/lib/fooyin/plugins/`. For the Flatpak version, use
`~/.var/app/org.fooyin.fooyin/.local/lib/fooyin/plugins/`.

fooyin only loads plugins built for the same plugin interface version (`org.fooyin.fooyin.plugin/2` for
0.16.x). After a fooyin upgrade that changes it, rebuild the plugin.

## Build

Using Docker. This downloads the fooyin SDK and builds in Ubuntu 24.04 to match the official packages:

```sh
tools/docker-build.sh
```

Or by hand, given the fooyin SDK from the fooyin release page and Qt 6 development packages:

```sh
cmake -S . -B build -G Ninja -DCMAKE_PREFIX_PATH=/path/to/fooyin-sdk
cmake --build build
ctest --test-dir build
cmake --build build --target package_plugin
```

## Layout

- `src/core/`: Discogs logic with no fooyin dependency. Covers JSON parsing, tracklist numbering, the format
  language, fields, matching and mappings. Unit tested in `tests/`.
- `src/client.*`: the API client (queue, rate limit, cache, token).
- `src/taggerdialog.*`: the find → match → preview/write wizard.
- `src/settingsdialog.*`, `src/settings.*`: options and mapping editor.
- `src/discogsplugin.*`: the fooyin plugin entry point and menu actions.

## Not ported from foo_discogger

- OAuth login. A personal token gives the same access with less setup.
- The persistent on-disk cache and the tag-history/undo log. fooyin's own undo does not cover these writes.
- foo_discogger's full title-formatting language (`$zip`, `$multi_*`…). The functions above cover the
  default mappings.
- Per-image selection of which artwork to save.

This plugin uses Discogs' API but is not affiliated with, sponsored or endorsed by Discogs.

Licensed under the GNU GPL v3 or later (see `COPYING`).
