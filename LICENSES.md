# Third-party material

The program is GPL-2.0-or-later (see LICENSE). It includes:

- **Interface icons** (every `icons*` folder under `src/ui`): drawings from
  [Keyline Icons](https://github.com/keyline-icons/keyline-icons),
  [MIT licence](src/ui/player/LICENSE-Keyline-Icons.txt), copyright 2026
  Keyline Icons, with only the colour set; the table below names the source
  of each file. An icon in an `icons-dark` folder is the same drawing as its
  twin in `icons`, in a dark colour for light buttons and themes. The speed
  dial in `src/ui/player/icons*/speed.svg` and the "downloaded" mark are
  drawn for this program in the Keyline style (24 px grid, 2 px round
  stroke).
  The Discord mark (`src/ui/controls/icons*/discord.svg`) is
  the filled `brand-discord` from
  [Tabler Icons](https://github.com/tabler/tabler-icons) 3.60.0,
  [MIT licence](src/ui/controls/LICENSE-Tabler-Icons.txt), copyright
  2020-2026 Paweł Kuna, with only the colour set (filled, so that it never
  reads as the gamepad beside it); the mark is a trademark of Discord Inc.
  The site icons in `src/ui/library/icons/sites` (links to a film on IMDb,
  TMDB, AniList, MyAnimeList, Shikimori) take their marks from
  [Simple Icons](https://github.com/simple-icons/simple-icons), CC0-1.0;
  the TVDB icon is from
  [Dashboard Icons](https://github.com/homarr-labs/dashboard-icons),
  Apache-2.0;
  the marks are trademarks of their owners, used only to name the site a
  link opens.
  The `licenses_check` test fails when an icon file has no row here or a row
  names a file that is gone.
- **Nunito** typeface (`src/ui/theme/fonts`: Regular, Medium, SemiBold, Bold,
  ExtraBold, Black), [SIL Open Font License 1.1](src/ui/theme/fonts/LICENSE-Nunito.txt),
  copyright 2014 The Nunito Project Authors. Embedded unmodified; the licence
  text ships with the font files.
- **SDL3** 3.4.20 (gamepad input: the joystick, gamepad and HIDAPI
  subsystems only), [zlib licence](packaging/licenses/SDL3.txt) (copyright
  notice in that file). Built from the release archive pinned in
  `deps/versions.json` (`cmake/JfdSdl3.cmake`) and linked into the
  executable, unmodified. It contains **HIDAPI**, which offers GPL-3.0, a
  BSD-style or its original licence; this program uses it under the
  [BSD-style licence](packaging/licenses/HIDAPI.txt). Both texts ship in the
  packages (AppImage: `usr/share/licenses/jellyfin-desktop-next`, MSI: the
  `licenses` folder).
- **doctest** (`third_party/doctest`, tests only), MIT; **nlohmann/json** and
  **Monocypher** under their own licences in `third_party/`.
- **Bundled with the packages** (not in this repository): Qt, libmpv,
  FFmpeg, libplacebo, libass, ICU, the Vulkan loader, Mesa llvmpipe and
  Microsoft's runtime redistributables, plus the build system's libraries in
  the AppImage. [packaging/licenses/THIRD-PARTY-NOTICES.txt](packaging/licenses/THIRD-PARTY-NOTICES.txt)
  lists each with its version, licence and source, and the licence texts are
  next to it (sources of the texts: `SOURCES.txt` there). The Windows
  `libmpv-2.dll` links about ninety libraries statically: `libmpv-windows.txt`
  there has the licence of each, and the release `libmpv-windows-<build>` of
  this repository their source code
  ([deps/libmpv-windows-sources.json](deps/libmpv-windows-sources.json),
  `.github/workflows/libmpv-sources.yml`). Both packages ship
  the folder; the MSI build fails on a DLL and the AppImage build on a
  library that has no notice, and `licenses_check` fails when a text or a
  pinned version is missing from the notices.

## Icons, one row per file

"Keyline Icons `name`" is the icon of that name in
[keyline-icons](https://github.com/keyline-icons/keyline-icons) (24 px; as
packed in `@iconify-json/keyline-icons` 1.2.30), with its path data unchanged
and only the colour set.

| File | Source | Licence |
|---|---|---|
| `src/ui/controls/icons/minus.svg` | Keyline Icons `minus` | MIT |
| `src/ui/controls/icons/grip.svg` | Keyline Icons `grip-vertical` | MIT |
| `src/ui/controls/icons/discord.svg` | Tabler Icons `brand-discord` (filled) | MIT |
| `src/ui/controls/icons/add.svg` | Keyline Icons `plus` | MIT |
| `src/ui/controls/icons/audio.svg` | Keyline Icons `volume` | MIT |
| `src/ui/controls/icons-dark/minus.svg` | Keyline Icons `minus` (dark) | MIT |
| `src/ui/controls/icons-dark/grip.svg` | Keyline Icons `grip-vertical` (dark) | MIT |
| `src/ui/controls/icons-dark/discord.svg` | Tabler Icons `brand-discord` (filled, dark) | MIT |
| `src/ui/controls/icons-dark/add.svg` | Keyline Icons `plus` (dark) | MIT |
| `src/ui/controls/icons-dark/audio.svg` | Keyline Icons `volume` (dark) | MIT |
| `src/ui/controls/icons/back.svg` | Keyline Icons `arrow-left` | MIT |
| `src/ui/controls/icons-dark/back.svg` | Keyline Icons `arrow-left` (dark) | MIT |
| `src/ui/controls/icons/check.svg` | Keyline Icons `check` | MIT |
| `src/ui/controls/icons-dark/check.svg` | Keyline Icons `check` (dark) | MIT |
| `src/ui/controls/icons/close.svg` | Keyline Icons `x` | MIT |
| `src/ui/controls/icons-dark/close.svg` | Keyline Icons `x` (dark) | MIT |
| `src/ui/controls/icons/delete.svg` | Keyline Icons `bin` | MIT |
| `src/ui/controls/icons-dark/delete.svg` | Keyline Icons `bin` (dark) | MIT |
| `src/ui/controls/icons/down.svg` | Keyline Icons `chevron-down` | MIT |
| `src/ui/controls/icons-dark/down.svg` | Keyline Icons `chevron-down` (dark) | MIT |
| `src/ui/controls/icons/download.svg` | Keyline Icons `download` | MIT |
| `src/ui/controls/icons-dark/download.svg` | Keyline Icons `download` (dark) | MIT |
| `src/ui/controls/icons/downloaded.svg` | Part of this program: the tray of Keyline Icons `download` with the tick of `check` | MIT (Keyline Icons parts) |
| `src/ui/controls/icons-dark/downloaded.svg` | Part of this program: the tray of Keyline Icons `download` with the tick of `check`, dark | MIT (Keyline Icons parts) |
| `src/ui/controls/icons/error.svg` | Keyline Icons `circle-alert` | MIT |
| `src/ui/controls/icons-dark/error.svg` | Keyline Icons `circle-alert` (dark) | MIT |
| `src/ui/controls/icons/favorite.svg` | Keyline Icons `heart-fill` | MIT |
| `src/ui/controls/icons-dark/favorite.svg` | Keyline Icons `heart-fill` (dark) | MIT |
| `src/ui/controls/icons/favorite-border.svg` | Keyline Icons `heart` | MIT |
| `src/ui/controls/icons-dark/favorite-border.svg` | Keyline Icons `heart` (dark) | MIT |
| `src/ui/controls/icons/filter.svg` | Keyline Icons `filter` | MIT |
| `src/ui/controls/icons-dark/filter.svg` | Keyline Icons `filter` (dark) | MIT |
| `src/ui/controls/icons/gamepad.svg` | Keyline Icons `gamepad` | MIT |
| `src/ui/controls/icons-dark/gamepad.svg` | Keyline Icons `gamepad` (dark) | MIT |
| `src/ui/controls/icons/grid-view.svg` | Keyline Icons `grid-2x2` | MIT |
| `src/ui/controls/icons-dark/grid-view.svg` | Keyline Icons `grid-2x2` (dark) | MIT |
| `src/ui/controls/icons/group.svg` | Keyline Icons `users` | MIT |
| `src/ui/controls/icons-dark/group.svg` | Keyline Icons `users` (dark) | MIT |
| `src/ui/controls/icons/home.svg` | Keyline Icons `home` | MIT |
| `src/ui/controls/icons-dark/home.svg` | Keyline Icons `home` (dark) | MIT |
| `src/ui/controls/icons/info.svg` | Keyline Icons `info` | MIT |
| `src/ui/controls/icons-dark/info.svg` | Keyline Icons `info` (dark) | MIT |
| `src/ui/controls/icons/left.svg` | Keyline Icons `chevron-left` | MIT |
| `src/ui/controls/icons-dark/left.svg` | Keyline Icons `chevron-left` (dark) | MIT |
| `src/ui/controls/icons/library.svg` | Keyline Icons `library-big` | MIT |
| `src/ui/controls/icons-dark/library.svg` | Keyline Icons `library-big` (dark) | MIT |
| `src/ui/controls/icons/link.svg` | Keyline Icons `link` | MIT |
| `src/ui/controls/icons-dark/link.svg` | Keyline Icons `link` (dark) | MIT |
| `src/ui/controls/icons/message.svg` | Keyline Icons `message` | MIT |
| `src/ui/controls/icons-dark/message.svg` | Keyline Icons `message` (dark) | MIT |
| `src/ui/controls/icons/bug.svg` | Keyline Icons `bug` | MIT |
| `src/ui/controls/icons-dark/bug.svg` | Keyline Icons `bug` (dark) | MIT |
| `src/ui/controls/icons/history.svg` | Keyline Icons `history` | MIT |
| `src/ui/controls/icons-dark/history.svg` | Keyline Icons `history` (dark) | MIT |
| `src/ui/controls/icons/logout.svg` | Keyline Icons `log-out` | MIT |
| `src/ui/controls/icons-dark/logout.svg` | Keyline Icons `log-out` (dark) | MIT |
| `src/ui/controls/icons/menu.svg` | Keyline Icons `menu` | MIT |
| `src/ui/controls/icons-dark/menu.svg` | Keyline Icons `menu` (dark) | MIT |
| `src/ui/controls/icons/more.svg` | Keyline Icons `more-horizontal` | MIT |
| `src/ui/controls/icons-dark/more.svg` | Keyline Icons `more-horizontal` (dark) | MIT |
| `src/ui/controls/icons/music.svg` | Keyline Icons `music-note` | MIT |
| `src/ui/controls/icons-dark/music.svg` | Keyline Icons `music-note` (dark) | MIT |
| `src/ui/controls/icons/palette.svg` | Keyline Icons `palette` | MIT |
| `src/ui/controls/icons-dark/palette.svg` | Keyline Icons `palette` (dark) | MIT |
| `src/ui/controls/icons/pause.svg` | Keyline Icons `pause-fill` | MIT |
| `src/ui/controls/icons-dark/pause.svg` | Keyline Icons `pause-fill` (dark) | MIT |
| `src/ui/controls/icons/play.svg` | Keyline Icons `play-fill` | MIT |
| `src/ui/controls/icons-dark/play.svg` | Keyline Icons `play-fill` (dark) | MIT |
| `src/ui/controls/icons/retry.svg` | Keyline Icons `refresh-cw` | MIT |
| `src/ui/controls/icons-dark/retry.svg` | Keyline Icons `refresh-cw` (dark) | MIT |
| `src/ui/controls/icons/right.svg` | Keyline Icons `chevron-right` | MIT |
| `src/ui/controls/icons-dark/right.svg` | Keyline Icons `chevron-right` (dark) | MIT |
| `src/ui/controls/icons/search.svg` | Keyline Icons `search` | MIT |
| `src/ui/controls/icons-dark/search.svg` | Keyline Icons `search` (dark) | MIT |
| `src/ui/controls/icons/settings.svg` | Keyline Icons `settings` | MIT |
| `src/ui/controls/icons-dark/settings.svg` | Keyline Icons `settings` (dark) | MIT |
| `src/ui/controls/icons/sort.svg` | Keyline Icons `list-sort` | MIT |
| `src/ui/controls/icons-dark/sort.svg` | Keyline Icons `list-sort` (dark) | MIT |
| `src/ui/controls/icons/subtitles.svg` | Keyline Icons `subtitles` | MIT |
| `src/ui/controls/icons-dark/subtitles.svg` | Keyline Icons `subtitles` (dark) | MIT |
| `src/ui/controls/icons/tune.svg` | Keyline Icons `sliders-horizontal` | MIT |
| `src/ui/controls/icons-dark/tune.svg` | Keyline Icons `sliders-horizontal` (dark) | MIT |
| `src/ui/controls/icons/tv.svg` | Keyline Icons `tv` | MIT |
| `src/ui/controls/icons-dark/tv.svg` | Keyline Icons `tv` (dark) | MIT |
| `src/ui/controls/icons/movie.svg` | Keyline Icons `film` | MIT |
| `src/ui/controls/icons-dark/movie.svg` | Keyline Icons `film` (dark) | MIT |
| `src/ui/controls/icons/sparkles.svg` | Keyline Icons `sparkles` | MIT |
| `src/ui/controls/icons-dark/sparkles.svg` | Keyline Icons `sparkles` (dark) | MIT |
| `src/ui/controls/icons/collections.svg` | Keyline Icons `layers` | MIT |
| `src/ui/controls/icons-dark/collections.svg` | Keyline Icons `layers` (dark) | MIT |
| `src/ui/controls/icons/up.svg` | Keyline Icons `chevron-up` | MIT |
| `src/ui/controls/icons-dark/up.svg` | Keyline Icons `chevron-up` (dark) | MIT |
| `src/ui/controls/icons/window.svg` | Keyline Icons `app-window` | MIT |
| `src/ui/controls/icons-dark/window.svg` | Keyline Icons `app-window` (dark) | MIT |
| `src/ui/player/icons/stats.svg` | Keyline Icons `activity` | MIT |
| `src/ui/player/icons/skipIntro.svg` | Keyline Icons `skip-forward` | MIT |
| `src/ui/player/icons/audioDelay.svg` | Keyline Icons `timer` | MIT |
| `src/ui/player/icons/subtitleStyle.svg` | Keyline Icons `captions` | MIT |
| `src/ui/player/icons/quality.svg` | Keyline Icons `video` | MIT |
| `src/ui/player/icons/pipExit.svg` | Keyline Icons `picture-in-picture-off` | MIT |
| `src/ui/player/icons/audio.svg` | Keyline Icons `audio-lines` | MIT |
| `src/ui/player/icons-dark/stats.svg` | Keyline Icons `activity` (dark) | MIT |
| `src/ui/player/icons-dark/skipIntro.svg` | Keyline Icons `skip-forward` (dark) | MIT |
| `src/ui/player/icons-dark/audioDelay.svg` | Keyline Icons `timer` (dark) | MIT |
| `src/ui/player/icons-dark/subtitleStyle.svg` | Keyline Icons `captions` (dark) | MIT |
| `src/ui/player/icons-dark/quality.svg` | Keyline Icons `video` (dark) | MIT |
| `src/ui/player/icons-dark/pipExit.svg` | Keyline Icons `picture-in-picture-off` (dark) | MIT |
| `src/ui/player/icons-dark/audio.svg` | Keyline Icons `audio-lines` (dark) | MIT |
| `src/ui/player/icons/chapters.svg` | Keyline Icons `bookmarks` | MIT |
| `src/ui/player/icons-dark/chapters.svg` | Keyline Icons `bookmarks` (dark) | MIT |
| `src/ui/player/icons/episodes.svg` | Keyline Icons `list-video` | MIT |
| `src/ui/player/icons-dark/episodes.svg` | Keyline Icons `list-video` (dark) | MIT |
| `src/ui/player/icons/fullscreen.svg` | Keyline Icons `maximize` | MIT |
| `src/ui/player/icons-dark/fullscreen.svg` | Keyline Icons `maximize` (dark) | MIT |
| `src/ui/player/icons/fullscreenExit.svg` | Keyline Icons `minimize` | MIT |
| `src/ui/player/icons-dark/fullscreenExit.svg` | Keyline Icons `minimize` (dark) | MIT |
| `src/ui/player/icons/next.svg` | Keyline Icons `skip-forward-fill` | MIT |
| `src/ui/player/icons-dark/next.svg` | Keyline Icons `skip-forward-fill` (dark) | MIT |
| `src/ui/player/icons/pause.svg` | Keyline Icons `pause-fill` | MIT |
| `src/ui/player/icons-dark/pause.svg` | Keyline Icons `pause-fill` (dark) | MIT |
| `src/ui/player/icons/pip.svg` | Keyline Icons `picture-in-picture` | MIT |
| `src/ui/player/icons-dark/pip.svg` | Keyline Icons `picture-in-picture` (dark) | MIT |
| `src/ui/player/icons/play.svg` | Keyline Icons `play-fill` | MIT |
| `src/ui/player/icons-dark/play.svg` | Keyline Icons `play-fill` (dark) | MIT |
| `src/ui/player/icons/previous.svg` | Keyline Icons `skip-back-fill` | MIT |
| `src/ui/player/icons-dark/previous.svg` | Keyline Icons `skip-back-fill` (dark) | MIT |
| `src/ui/player/icons/stepBack.svg` | Keyline Icons `rotate-ccw` | MIT |
| `src/ui/player/icons-dark/stepBack.svg` | Keyline Icons `rotate-ccw` (dark) | MIT |
| `src/ui/player/icons/stepForward.svg` | Keyline Icons `rotate-cw` | MIT |
| `src/ui/player/icons-dark/stepForward.svg` | Keyline Icons `rotate-cw` (dark) | MIT |
| `src/ui/player/icons/subtitles.svg` | Keyline Icons `subtitles` | MIT |
| `src/ui/player/icons-dark/subtitles.svg` | Keyline Icons `subtitles` (dark) | MIT |
| `src/ui/player/icons/tune.svg` | Keyline Icons `sliders-horizontal` | MIT |
| `src/ui/player/icons-dark/tune.svg` | Keyline Icons `sliders-horizontal` (dark) | MIT |
| `src/ui/player/icons/volume.svg` | Keyline Icons `volume` | MIT |
| `src/ui/player/icons-dark/volume.svg` | Keyline Icons `volume` (dark) | MIT |
| `src/ui/player/icons/volumeOff.svg` | Keyline Icons `volume-x` | MIT |
| `src/ui/player/icons-dark/volumeOff.svg` | Keyline Icons `volume-x` (dark) | MIT |
| `src/ui/music/icons/volumeOff.svg` | Keyline Icons `volume-x` | MIT |
| `src/ui/music/icons/volume.svg` | Keyline Icons `volume` | MIT |
| `src/ui/music/icons-dark/volumeOff.svg` | Keyline Icons `volume-x` (dark) | MIT |
| `src/ui/music/icons-dark/volume.svg` | Keyline Icons `volume` (dark) | MIT |
| `src/ui/music/icons/music.svg` | Keyline Icons `music-note` | MIT |
| `src/ui/music/icons-dark/music.svg` | Keyline Icons `music-note` (dark) | MIT |
| `src/ui/music/icons/next.svg` | Keyline Icons `skip-forward-fill` | MIT |
| `src/ui/music/icons-dark/next.svg` | Keyline Icons `skip-forward-fill` (dark) | MIT |
| `src/ui/music/icons/pause.svg` | Keyline Icons `pause-fill` | MIT |
| `src/ui/music/icons-dark/pause.svg` | Keyline Icons `pause-fill` (dark) | MIT |
| `src/ui/music/icons/play.svg` | Keyline Icons `play-fill` | MIT |
| `src/ui/music/icons-dark/play.svg` | Keyline Icons `play-fill` (dark) | MIT |
| `src/ui/music/icons/previous.svg` | Keyline Icons `skip-back-fill` | MIT |
| `src/ui/music/icons-dark/previous.svg` | Keyline Icons `skip-back-fill` (dark) | MIT |
| `src/ui/music/icons/queue.svg` | Keyline Icons `list-music` | MIT |
| `src/ui/music/icons-dark/queue.svg` | Keyline Icons `list-music` (dark) | MIT |
| `src/ui/music/icons/repeat.svg` | Keyline Icons `repeat` | MIT |
| `src/ui/music/icons-dark/repeat.svg` | Keyline Icons `repeat` (dark) | MIT |
| `src/ui/music/icons/repeatOne.svg` | Keyline Icons `repeat-1` | MIT |
| `src/ui/music/icons-dark/repeatOne.svg` | Keyline Icons `repeat-1` (dark) | MIT |
| `src/ui/music/icons/shuffle.svg` | Keyline Icons `shuffle` | MIT |
| `src/ui/music/icons-dark/shuffle.svg` | Keyline Icons `shuffle` (dark) | MIT |
| `src/ui/library/icons/sites/anilist.svg` | Simple Icons `anilist` (16.38.1) on a rounded tile in the site's colours | CC0-1.0 (the mark is a trademark of its owner) |
| `src/ui/library/icons/sites/imdb.svg` | Simple Icons `imdb` (16.38.1) on a rounded tile in the site's colours | CC0-1.0 (the mark is a trademark of its owner) |
| `src/ui/library/icons/sites/myanimelist.svg` | Simple Icons `myanimelist` (16.38.1) on a rounded tile in the site's colours | CC0-1.0 (the mark is a trademark of its owner) |
| `src/ui/library/icons/sites/shikimori.svg` | Simple Icons `shikimori` (16.38.1) on a rounded tile in the site's colours | CC0-1.0 (the mark is a trademark of its owner) |
| `src/ui/library/icons/sites/tmdb.svg` | Simple Icons `themoviedatabase` (16.38.1) on a rounded tile in the site's colours | CC0-1.0 (the mark is a trademark of its owner) |
| `src/ui/library/icons/sites/tvdb.svg` | [Dashboard Icons](https://github.com/homarr-labs/dashboard-icons) `svg/tvdb.svg`, unchanged | Apache-2.0 (the mark is a trademark of its owner) |
| `src/ui/player/icons/speed.svg` | Part of this program: a speed dial drawn for it in the Keyline Icons style (24 px grid, 2 px round stroke) | GPL-2.0-or-later |
| `src/ui/player/icons-dark/speed.svg` | Part of this program: the same speed dial (dark) | GPL-2.0-or-later |
| `src/ui/controls/icons/user.svg` | Keyline Icons `user` | MIT |
| `src/ui/controls/icons-dark/user.svg` | Keyline Icons `user` (dark) | MIT |
| `src/ui/controls/icons/remote.svg` | Keyline Icons `remote-control` | MIT |
| `src/ui/controls/icons-dark/remote.svg` | Keyline Icons `remote-control` (dark) | MIT |
| `src/ui/controls/icons/update.svg` | Keyline Icons `circle-arrow-down` | MIT |
| `src/ui/controls/icons-dark/update.svg` | Keyline Icons `circle-arrow-down` (dark) | MIT |
| `src/ui/controls/icons/from-start.svg` | Keyline Icons `skip-back` | MIT |
| `src/ui/controls/icons-dark/from-start.svg` | Keyline Icons `skip-back` (dark) | MIT |
| `src/ui/controls/icons/undo.svg` | Keyline Icons `undo` | MIT |
| `src/ui/controls/icons-dark/undo.svg` | Keyline Icons `undo` (dark) | MIT |
| `src/ui/controls/icons/record.svg` | Keyline Icons `circle-record` | MIT |
| `src/ui/controls/icons-dark/record.svg` | Keyline Icons `circle-record` (dark) | MIT |
| `src/ui/controls/icons/globe.svg` | Keyline Icons `globe` | MIT |
| `src/ui/controls/icons-dark/globe.svg` | Keyline Icons `globe` (dark) | MIT |
| `src/ui/controls/icons/sort-ascending.svg` | Keyline Icons `arrow-up-narrow-wide` | MIT |
| `src/ui/controls/icons-dark/sort-ascending.svg` | Keyline Icons `arrow-up-narrow-wide` (dark) | MIT |
| `src/ui/controls/icons/sort-descending.svg` | Keyline Icons `arrow-down-wide-narrow` | MIT |
| `src/ui/controls/icons-dark/sort-descending.svg` | Keyline Icons `arrow-down-wide-narrow` (dark) | MIT |
| `src/ui/controls/icons/star.svg` | Keyline Icons `star-fill` | MIT |
| `src/ui/controls/icons-dark/star.svg` | Keyline Icons `star-fill` (dark) | MIT |
| `src/ui/controls/icons/livetv.svg` | Keyline Icons `broadcast` | MIT |
| `src/ui/controls/icons-dark/livetv.svg` | Keyline Icons `broadcast` (dark) | MIT |
| `src/ui/controls/icons/folder.svg` | Keyline Icons `folder-open` | MIT |
| `src/ui/controls/icons-dark/folder.svg` | Keyline Icons `folder-open` (dark) | MIT |
| `src/ui/controls/icons/stable-volume.svg` | Keyline Icons `waves` | MIT |
| `src/ui/controls/icons-dark/stable-volume.svg` | Keyline Icons `waves` (dark) | MIT |
| `src/ui/controls/icons/record-series.svg` | Keyline Icons `calendar-record` | MIT |
| `src/ui/controls/icons-dark/record-series.svg` | Keyline Icons `calendar-record` (dark) | MIT |
