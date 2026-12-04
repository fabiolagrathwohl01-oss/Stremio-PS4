# Stremio PS4 — Netflix UI + Popcorn catalog (v1.6.4)

## v1.6.4 fix — branded Netflix / Prime Video series pages (2026-12-02, PKG built: `build_ps4/stremio-ps4-1.6.4.pkg`, 40,042,496 bytes, sha256 `80999911c4b5af7c9f25285a58d2ba95c3562e97c843219e9219e68d318d97f6`, param.sfo 01.06; binary carries 1.6.4 ×3 in the .oelf, 0 of 1.4.6; feature strings "Serviços", "Netflix", "Prime Video" confirmed in the .oelf)

**NOT changed: the season links that appear then disappear.** The
user reported the season links appear and then disappear, then
clarified those links come from the Torrentio addon. Torrentio
fixes are a closed direction for this project, so no Torrentio
code, stream loading, manifest handling or torrent playback was
touched, and the page-scroll fix that had been implemented for the
details screen was reverted in full (`src/ui/details_screen.{h,cpp}`
back to the v1.6.4 state — no `page_scroll_` / `pin_lists` /
`page_max` remains). The details screen is byte-identical in
behaviour to v1.6.4.

**Feature: branded service pages, narrowed scope** (`src/ui/service_screen.{h,cpp}`,
`card.{h,cpp}`, `components.{h,cpp}` only). Applies ONLY when the
service is Netflix or Prime Video AND the Filmes/Séries chip is on
Séries. Movies on those pages, and Disney+, Max, Globoplay, Apple TV+
entirely, keep the standard black theme — no change. Brand colours
are the `kServices` values, used pure: Netflix #E50914, Prime Video
#00A8E1, with white text throughout (the light blue is the user's
explicit choice). The poster pipeline was already fully wired
(`fetch_list` parses `poster_path`, `to_meta` → poster URL →
`poster_artwork` → `draw_artwork` → `images::first` async load), so
covers DO load on the service grid — the missing piece was the
TITLE: `draw_poster` drew no caption even though the grid reserves
`poster_caption_h()` (S(84)) for it, so service cells showed the
poster with an empty gap and no title. Branded series pages now draw
the title (`fonts_.card_title`, ellipsized to `card_w()`, white,
baseline `y + card_h() + S(32)`) and the `card_meta_line` subtitle
(`fonts_.small`, white, baseline `y + card_h() + S(60)`) under each
poster, in the same pass as the poster. The page itself is painted
the brand colour, the top bar goes light (white wordmark / active
underline / profile name — new optional `light` param on
`ui::top_bar`), the poster focus ring goes white (new optional
`white_ring` param on `draw_poster`), and status/error text and the
bottom hints go white (new optional fg param on `ui::hints` — the
label colour was hardcoded muted). All three new params default to
today's behaviour, so every other caller is unchanged. `kServices`
colours, provider resolution, the discover fetch and every other
screen are untouched. The rest of the app stays pure black.

**Verification.** Host syntax check (`g++ -std=c++17 -fsyntax-only
-Wall -Isrc -I/tmp/stubs -I/usr/include/freetype2`; the `/tmp/stubs`
Khronos GLES2 headers had vanished with the VM replacement and were
re-fetched from the official Khronos registries): all 4 changed TUs
pass with zero errors and zero warnings (`details_screen.cpp`,
`service_screen.cpp`, `card.cpp`, `components.cpp`), and the 10 other
UI TUs that include the changed headers pass too (defaults
unchanged). No source was modified to make a check pass. **Not
verified on a real PS4** — the pin/scroll behaviour on a series with
all three extras, and the branded pages' colours/captions, still
need the user's console run to confirm. Version stays 1.6.4; PKG built in this round (see header).

## v1.6.4 — Version-number bump only (2026-12-02, PKG built)

The user asked to change only the version number (1.4.6 -> 1.6.4). No
feature code, strings, or other files changed — only `VERSION` (now
`1.6.4`) and this note. `Makefile.ps4` derives param.sfo from `VERSION`,
so the package reports 01.06 and the binary carries 1.6.4. The VM had
been replaced again, so the toolchain was reinstalled first (OpenOrbis
v0.5.4 tarball sha256 verified `3c7cd5bb…`, libssl1.1 deb sha256
verified, clang-18 symlinks recreated; FFmpeg/HarfBuzz survived inside
the repo). `make -f Makefile.ps4 -j1` exit 0. PKG
`build_ps4/stremio-ps4-1.6.4.pkg`, 40,042,496 bytes, sha256
`16beceffafdb37197a26d08002d72f2a5671364fa7b39e66578504ead2ebbf10`,
param.sfo VERSION 01.06, binary carries 1.6.4 (3 occurrences in the
.oelf, 0 of 1.4.6). **Not verified on a real PS4** — nothing changed
functionally, so this is the same app as v1.4.6 with a new number.

## v1.4.6 — Stremio+ features port (2026-12-01, PKG built)

The user asked to improve the PKG using the Stremio+ installer
(`https://raw.githubusercontent.com/reliskdev/Stremio-Plus/main/install.ps1 | iex`)
as a base. That file is ONLY a Windows installer for the Stremio+
desktop mod (downloads stremio-plus.tar.gz + Node.js, runs setup) —
it contains no PS4 code and cannot be dropped into this app. So this
release ports Stremio+ FEATURES to the PS4 app, it does not reuse its
code. Stremio+ data sources (read from its repo, MIT): RT browse rows
via `www.rottentomatoes.com/cnapi/browse/{list}/{filters}` with a
browser UA; per-title/episode RT scores scraped from RT HTML
(fragile — NOT ported; TMDB is used for episode ratings instead);
TMDB watch/providers (JustWatch-powered). Six workstreams, each by a
separate worker, integrated by the coordinator. No torrent-direction
work. The "..." panel still opens only on X / the "..." chip.

1. **Rotten Tomatoes rows.** New `src/core/rotten.{h,cpp}`:
   `RottenClient` fetches `cnapi/browse/movies_at_home/sort:popular`
   and `.../critics:certified_fresh` (browser UA + `Accept:
   application/json`), 3 h raw-JSON cache in the data dir
   (`rotten_popular.json`, `rotten_certified.json`), parses
   `grid.list[]`, matches up to 15 titles/list to TMDB via new
   `TmdbClient::search_title` (exact title + year, else year, else
   first result). Home rows "Rotten Tomatoes: Populares" and
   "Certified Fresh"; posters show stacked pills `RT 92%`, `Popcorn
   95%`, gold `Certified Fresh` (tomato 🍅 glyph is not in the UI
   fonts — plain-text pills). Titles with no score show no pill,
   never a placeholder. Live-verified 2026-12-01: both endpoints
   HTTP 200, 30 items each; popular sample "You Can See Everything"
   97%/95% certified; CF sample "Whalefall" 75%/81%; edge cases
   handled (no score at all / critics-only). Host harness
   (`/tmp/rt-harness/`, real code + saved live responses): ALL PASS
   (popular 14/15 matched, certified 15/15; stale 4 h cache
   refetches). No TMDB key → rows hidden, like the other TMDB rows.
2. **Episode ratings grid.** New `TmdbClient::fetch_season_episodes`
   (`tv/{id}/season/{n}` → per-episode vote_average/vote_count,
   still_path parsed but not drawn). Details episodes column shows
   `★ 8.4 (123 votos)` per episode (no rating when 0 votes) and the
   section title becomes "Episodes · avaliações TMDB" once ratings
   land; watched ✓ still reads `watched_episodes.txt`. New last row
   "★ Episódio aleatório ótimo" picks the highest-rated UNWATCHED
   episode with ≥ 5 votes and plays it via the existing autoplay
   path; honest toasts when loading or when none qualifies. No RT
   episode scraping.
3. **Onde assistir (BR).** New `TmdbClient::fetch_watch_providers(type,
   tmdb_id, cb)` (`{movie|tv}/{id}/watch/providers`, BR only):
   details section "Onde assistir (BR)" with "Streaming: …" /
   "Comprar: …" / "Alugar: …" lines (text names only, no logos) and
   the attribution line "Dados: JustWatch via TMDB". No BR entry →
   section hidden. Offline harness (`/tmp/watch-test/`): 14/14 PASS.
4. **Serviços.** New `src/ui/service_screen.{h,cpp}` + Home row
   "Serviços" (Netflix, Prime Video, Disney+, Max, Globoplay, Apple
   TV+ as brand-colour tiles). Provider IDs resolved at runtime from
   TMDB `/watch/providers/movie` + `/tv` (live-verified: Netflix 8,
   Prime Video 119, Disney+ 337, Max 1899, Globoplay 307, Apple TV+
   350; TMDB still calls Max "HBO Max" and Apple TV+ "Apple TV" —
   matched by TMDB name, displayed with current brands). Service
   page: Filmes/Séries chips, 5-column poster grid via TMDB discover
   `with_watch_providers=<id>&watch_region=BR&sort_by=popularity.desc`
   (TMDB discover has no "this week" window — popularity ranking is
   the documented approximation). `is_series_path()` now also
   recognises `discover/tv`. No key → honest on-screen message.
5. **Curtir / Escolhido para você.** Expanded card gains actions 7
   (Curtir, ▲) and 8 (Não curtir, ▼) — 9 buttons total, drawn smaller
   to fit; a set like/dislike fills red. Stored in `likes.txt`
   (`+<id>\t<type>` / `−<id>\t<type>`, same pattern as
   watched/hidden). Home row "Escolhido para você" from liked
   titles' TMDB recommendations (first 3 liked, up to 6 each, same
   round as "Porque você assistiu"), excluding disliked, hidden and
   liked titles themselves; hidden when nothing is liked.
6. **Player upgrades.** (a) Subtitle sync offset in the player menu
   ("Legenda" row, −2 s…+2 s in 0.25 s steps, session only; applied
   to add-on SRT/VTT cues and embedded tracks via new
   `VideoPlayer::set_subtitle_offset` in the FFmpeg backend).
   (b) "Pular abertura (+85s)" menu button, labelled "fixo — não
   detectado", seeks +85 s (clamped to duration). (c) "Up next" card
   on episode end: next episode title + TMDB vote_average when
   known (resolved via `/find` + `fetch_season`; `TmdbSeason` now
   carries per-episode ratings), Play/Close; movies and "End of
   episode" sleep exit as before. No audio-learned skip intro, no
   seek previews (not portable to PS4).

**Verification.** Combined host syntax check (`g++ -std=c++17
-fsyntax-only -Wall`): all 8 changed TUs pass with zero errors and
zero warnings (`tmdb.cpp`, `rotten.cpp`, `stremio.cpp`, `card.cpp`,
`home_screen.cpp`, `details_screen.cpp`, `player_screen.cpp`,
`service_screen.cpp`). `video_ffmpeg.cpp` is not host-checkable
(needs libavcodec/SDL2/orbis headers); its 3-line change mirrors
the existing `set_speed`/`std::atomic<double>` pattern and is
confirmed by the PS4 toolchain build below. **PKG built
2026-12-02:** the VM had been replaced, so the toolchain was
reinstalled first (OpenOrbis v0.5.4 tarball sha256 verified
`3c7cd5bb…`, libssl1.1 deb sha256 verified, clang-18 symlinks
recreated; FFmpeg/HarfBuzz survived inside the repo).
`make -f Makefile.ps4 -j1` exit 0. PKG
`build_ps4/stremio-ps4-1.4.6.pkg`, 40,042,496 bytes, sha256
`f4a47997681df09d5933cdbe4400d248f629757419b434c2ca8c14f55752a78c`,
param.sfo VERSION 01.04 (major.minor only; binary carries 1.4.6,
22 occurrences in the .oelf, 0 of 1.4.5). Feature strings confirmed
in the binary (grep -a; plain `strings` splits on multi-byte UTF-8,
so accented labels were checked byte-wise): "Rotten Tomatoes:
Populares", "Certified Fresh", "Onde assistir (BR)", "Dados:
JustWatch via TMDB", "Serviços", "Escolhido para você", "Curtir" /
"Não curtir", "Episódio aleatório ótimo", "Pular abertura (+85s)",
"Up next", "Legenda". **Not verified on a real PS4** — RT fetch from
the console network stack, pill rendering, service pages, the like row,
subtitle offset, the 85 s skip and the Up next card all still need
the user's console run to confirm.

Fork of [Navinas3460/Stremio-PS4](https://github.com/Navinas3460/Stremio-PS4)
v1.1.0, GPL-3.0. **No TorrServer in this build** — removed at the user's
request (2026-11-25). Playback is only the built-in torrent engine
(`src/torrent/torrent_stream.cpp`, in-memory, no server, no PC on the LAN).

## v1.4.5 — All remaining Notflix features (2026-11-30, PKG built)

The user asked for every Notflix feature still missing. All nine items
below are implemented in this version; Downloads shipped (it did not
prove destabilizing). No torrent-direction work: no Torrentio changes,
no new sources — Downloads uses only the existing torrent engine
(TorrentStream) and RangeReader for direct URLs.

1. **Downloads (real).** New `src/core/downloads.{h,cpp}`: one worker
   thread, one active download, rest queued; writes to
   `<data dir>/downloads/`; index persisted in `downloads.txt`;
   progress via `rev` (throttled 2/s). Torrent streams: magnet from
   `StreamItem::playable_url()`, sequential 1 MiB reads through the
   existing TorrentStream (`open()` blocks up to 90 s). Direct URL
   streams: ranged reads via RangeReader (range-supporting servers
   only). YouTube watch URLs are not downloadable (state 3, honest
   error). New `src/ui/downloads_screen.{h,cpp}` replaces the
   placeholder: rows with state + progress bar, X = play (done) /
   cancel (downloading) / retry (failed), Square = delete, O = back.
   Offline playback: `StreamItem::playable_url()` (`src/core/
   models.cpp`) now returns absolute local paths and `file://` URLs
   for URL-source streams — without this the player opened an empty
   URL (found during integration; the FFmpeg backend already opens
   plain paths via avformat). AvPlayer backend and local paths are
   unverified — the FFmpeg backend is the verified path.
2. **Calendar (real).** New `src/ui/calendar_screen.{h,cpp}`: TMDB
   `tv/airing_today` + `tv/on_the_air`, merged/deduped, sorted by air
   date; per-row "Remind me" toggle (`toggle_reminder`, stored in
   `reminders.txt`). Home gains an "Esta semana" row (first 10 airing
   today) and shows today's reminders as a "Lembrete: …" line under
   the top bar. Menu Downloads/Calendar now open the real screens.
3. **"Porque você assistiu".** Home row from TMDB recommendations
   for up to 3 library titles (watched first), up to 6 each, merged
   and deduped; TMDB ids resolved directly or via `/find`.
4. **What to watch today:** "Animation" and "Bedtime" chips added
   (Bedtime = Animation/Family/Comedy, runtime ≤ 100 min when known,
   same 5-try repick logic). KIDS profile: all chips exclude
   Horror/Terror; age limit ≤ 7 also excludes Action/Crime/Thriller.
5. **Details:** cast row ("Elenco", top 8, TMDB `/credits`, photos
   or initials), season recap ("Anteriormente...", previous season
   overview from TMDB, season ≥ 2), Download button next to Play
   (4th button, live label: Download / Downloading N% / ✓ Downloaded
   / Download failed, retries on error), "Mark whole series as
   watched" as the first episodes row (per-episode ✓ marks).
6. **Player:** speed control (0.5x–2x, FFmpeg backend scales the
   audio master clock; pitch is NOT preserved — no atempo filter;
   AvPlayer backend stays 1x), sleep timer (Off/15/30/60 min/End of
   episode; wall-clock countdown, exits via the Circle path), Next
   episode button, Episodes column in the player menu (3rd column for
   series; Playback column holds Speed/Sleep/Next — menu panel
   renamed "Playback options", columns now dynamic widths).
7. **Profile PIN:** PIN entry overlay on the profile picker (numeric
   keys, masked, wrong PIN shakes + clears); required when switching
   out of a KIDS profile and when changing the KIDS age limit.
   PINs stored in `profile_pins.txt` (name + pin, "" = none).
8. **Settings:** Card size (Compact/Normal/Large — poster rows
   0.85x/1.0x/1.18x), Card open delay (Instant/0.25 s/0.5 s — delay
   between X on a poster and the panel opening; panel still opens
   only on X), KIDS age limit (7/10/13/16, PIN-gated), Profile PIN
   (set/remove; never displayed).
9. **Details:** "Mark whole series as watched" (see 5).

**New TMDB endpoints** (`src/core/tmdb.{h,cpp}`): `fetch_credits`,
`fetch_season`; `is_series_path()` now also matches paths starting
with `tv/` (so `tv/airing_today` types as series). **New Stremio
state** (`src/core/stremio.{h,cpp}`): reminders
(`reminders.txt`), UI prefs (`ui_prefs.txt`: card_size,
card_open_delay_ms, kids_age_limit), profile PINs
(`profile_pins.txt`), per-episode watched (`watched_episodes.txt`).
The TMDB key was not touched and appears in no new file.

**Verification.** `make -f Makefile.ps4 -j1` exit 0 (toolchain
reinstalled after the VM replacement: OpenOrbis v0.5.4 sha256
verified, clang-18, libssl1.1). PKG
`build_ps4/stremio-ps4-1.4.5.pkg`, 39,911,424 bytes, sha256
`c7a4b9f158a3cf3a415b12186f1a9d4fd061aaa443ff15d024120857285ae86d`,
param.sfo 01.04, binary carries 1.4.5 (9 occurrences in the .oelf);
feature strings confirmed in the binary (Elenco, Anteriormente,
Downloading, Remind me, Sleep timer, Next episode, Profile PIN,
Card size, Esta semana, Porque você assistiu, Trailer, Loading
trailer). **Not verified on a real PS4** — all nine features still
need the user's console run to confirm (especially: torrent
download throughput on the console, offline playback, speed pitch,
PIN flows, calendar fetch).

## v1.4.4 — Trailers don't work: "nao acontece nada" (2026-11-30, PKG build pending)

The user tested v1.4.3 on his PS4 and reported the trailers do not work,
then clarified: "nao acontece nada" — NOTHING happens when he presses
the Trailer button. No "Loading trailer…", no toast, no playback. A
resolution/playback failure would show a toast or the player error, so
the silence pointed at the action never firing — and the audit found
three independent root causes, all fixed here. No torrent/stream-list
code was touched.

### 1. The expanded panel closed by itself — the "nothing happens" root cause

**What the code did before.** `HomeScreen::update()` calls
`rebuild_rows()` whenever `board_rev` (or library/notification rev)
changes, and `rebuild_rows()` unconditionally set `expanded_open_ =
false`. But every board row that lands bumps `board_rev` — the home
has ~15 TMDB rows plus Cinemeta catalog and genre rows, each arriving
at a different time over the first minute after start-up. So while the
rows were still loading, the expanded more-info panel closed on its
own at the next row arrival. The user pressed X to open the panel, it
vanished by itself, and the next X only re-opened it instead of
activating the Trailer action he had walked to — from his side,
pressing the Trailer button did nothing.

**Fix (`src/ui/home_screen.cpp`, `rebuild_rows()`).** The rebuild now
remembers the expanded panel (its card's meta id + action index) and
restores it when the same card is still focused after the rebuild
(`carry_over` already keeps the row's selection, so the focused card
is the same one). The panel only closes when its card is gone — e.g.
hidden. Nothing else about the rebuild changed.

### 2. The Trailer button could never work on Cinemeta titles — no TMDB id

**What the code did before.** Both trailer paths gated on
`tmdb_id > 0` and otherwise showed "No trailer for this title".
`tmdb_id` is only set when the card's id starts with `"tmdb:"`
(`src/ui/card.cpp`); every title opened from a Cinemeta row only
carries the IMDb tt-id, so the Trailer button failed for the whole
Cinemeta catalog — most of the titles on the home page.

**Fix (`src/core/tmdb.{h,cpp}`, `src/ui/details_screen.cpp`,
`src/ui/home_screen.cpp`).** New `TmdbClient::fetch_tmdb_id(type,
imdb_id)` uses TMDB `/find/{imdb_id}?external_source=imdb_id` to
resolve the TMDB id from the tt-id. Both trailer paths resolve it
first when `tmdb_id <= 0` (details screen: the meta id, or the head
of an episode video id `"tt0944947:1:1"`; expanded card: the card's
meta id), cache it for later presses, and only then call
`fetch_trailer`. No TMDB match still shows "No trailer for this
title" — the button never silently dies.

**Evidence (live, 2026-11-30).** `/find/tt0111161` → movie 278
(Shawshank), `/find/tt0944947` → tv 1399 (Game of Thrones), an
unknown id → empty results. An offline harness compiled against the
app's real `json.cpp` and fed the saved live responses proves the
extraction: `HARNESS: ALL PASS` (`/tmp/trailer-test4/`, 5/5 checks).

### 3. YouTube's Innertube gate — the resolver itself is intermittent

**What the host tests showed (2026-11-30).** The v1.4.3 verification
had found the official The Odyssey trailer (Mzw2ttJD2qQ) returning
playability OK with itag 18. Re-testing the exact same video with the
exact same ANDROID request body returned `LOGIN_REQUIRED` ("Sign in
to confirm you're not a bot") with no `streamingData` at all — and
across 13 popular trailers (movies + series, TMDB official keys)
ANDROID, WEB and iOS clients all returned LOGIN_REQUIRED, 0/13
progressive formats. Later the same day the gate lifted entirely
(10/10 OK, same bodies). The gate is intermittent and time-varying:
it is not the client version, the headers, or the request shape —
the identical request passes or fails depending on the moment. The
public proxy fallbacks were all unreachable from the host too
(lemnoslife: connection closed; Piped: 403 on two instances;
Invidious: 403/timeout), and the watch-page scrape returns
playability OK but only ciphered formats (no plain-URL progressive
mp4) — so there is no verified fallback resolver, and none was
invented.

**Fix (`src/core/tmdb.cpp`, `resolve_youtube`).** The Innertube call
is now retried up to 3 attempts when the response has no
`streamingData` or a transport error, and the error names the stage:
`LOGIN_REQUIRED` → "YouTube asked to sign in (bot check) — try
again later"; any other reason → "YouTube: <reason>"; otherwise
"YouTube didn't return playable streams". The format selection is
unchanged (itag 22 720p, then 18 360p, progressive mp4 with a plain
URL only).

**Evidence (live, 2026-11-30).** With the gate lifted, the exact app
body returns OK with itag 18 for Mzw2ttJD2qQ; ffprobe on the resolved
URL plays it (`mov,mp4`, 113.6 s — the Odyssey trailer), and the
Range request answers 302 to the media host, which the app's
RangeConnection follows by hand. The player screen already shows a
playback failure on screen (error + "Press ○ to choose another
stream"), so a playback failure is not silent either.

### 4. The details-screen Trailer button was undiscoverable

The three buttons (Play / + My list / Trailer) are only reached with
Up from the top of the streams list, and the hints line never said
so. The hints now include "↑ Buttons" while the buttons are not
focused (`src/ui/details_screen.cpp`).

**Syntax check.** `g++ -std=c++17 -fsyntax-only -Wall` (host; official
Khronos GLES2/EGL headers in `/tmp/stubs`, real freetype/harfbuzz
headers): **all 3 changed translation units pass with zero errors
and zero warnings** — `src/core/tmdb.cpp`, `src/ui/details_screen.cpp`,
`src/ui/home_screen.cpp`. No source was modified to make a check pass.

**Not verified.** No real-PS4 runtime test — the panel staying open,
the TMDB-id resolution on Cinemeta titles, and the Innertube retries
still need the user's PS4 run to confirm. If the trailer still fails,
the toast now names the stage (no TMDB match / YouTube sign-in gate /
no playable format / transport error) — that text is what will
identify the remaining cause.

## v1.4.3 — Startup freeze, shaky home, working trailer, "…" opens the more-info panel (2026-11-30, PKG build pending)

The user reported with a screenshot of the Notflix expanded card (The
Odyssey): (1) the app freezes and closes everything at start-up;
(2) the home page shakes/trembles; (3) he wants the trailer option
working correctly; (4) the expanded more-info panel must open ONLY
when he clicks a new "…" icon in the corner of the card. He also asked
to fix ALL errors present in the touched paths. Torrent/stream-list
work stays out of scope for this round.

### 1. Startup freeze — root cause + fix

**What the code did before.** `main()` ran renderer → fonts → HTTP
init into one `ok` flag, and on ANY failure fell into an infinite
loop that only polled input and presented a black screen — no message,
no retry, no exit. Any start-up failure therefore looked exactly
like the report: frozen at start-up, and the only way out was closing
the app from the PS menu ("trava e fecha tudo"). Three concrete
failure points fed that loop:

- `http::init()` failed outright when the PS4's network was not up
  yet at a cold boot (`sceNetInit` / pool creation) or when a worker
  thread could not be created — and `backend_init()` was not
  retry-safe (a second `sceNetInit` / pool create could fail or leak).
- `init_gpu()` loaded the precompiled-shaders module but never
  checked its result: with that module missing the shader table is
  empty, the renderer init fails, and the app froze.
- The failing stage was never logged by name, so the freeze gave no
  clue (`/data/stremio_ps4.log` only said "startup failed").

**Fix (`src/main.cpp`, `src/net/http.cpp`, `src/net/http_ps4.cpp`,
`src/platform/platform_ps4.cpp`).** Start-up is now staged, one
named stage at a time: graphics → fonts → network. A graphics or
font failure logs the stage and exits cleanly (return 1 — no UI is
possible without them). A network failure is retried 5 times, one
second apart (a cold boot's network may simply not be up yet), and
if it still fails the app shows an error screen — "Couldn't start
the network / Check the PS4's internet connection, then press X to
retry or O to quit" — instead of a frozen black screen. `backend_init()`
is now idempotent (net/SSL/HTTP steps done once, results kept), and
`http::init()` starts as many workers as the system allows (one
worker still runs the app instead of a total failure). `init_gpu()`
now fails fast with a log line when the precompiled-shaders module
fails to load.

**Evidence / limits.** The exact failing stage on the user's PS4
cannot be reproduced on the host (no PS4, no Orbis runtime): the
fonts ARE in the packaged PKG (verified in `build_ps4/pkg/assets/fonts/`
— BebasNeue-Regular.ttf, Inter-*.ttf), and the start-up code paths
were verified by syntax check only. If the freeze persists on
v1.4.3, `/data/stremio_ps4.log` will now name the stage
("startup failed: graphics / fonts / network") instead of going
silent — that line is what will identify the remaining cause.

### 2. Shaky home page — root cause + fix

**Root cause: the wordmark font was resized every frame.**
`HomeScreen::draw()` set the shared `wordmark` font to S(24) for the
hero "STREMIO FILM/SERIES" label and back to S(56) for the top bar —
and `Font::set_size()` calls `clear_atlas()`, which empties the
1024×1024 glyph atlas. Every frame therefore cleared and re-uploaded
the whole atlas twice (2 × 4 MB of `glTexSubImage2D` per frame, plus
re-rasterising the glyphs), blowing the 16.6 ms frame budget on
Piglet and making the whole page judder — the "tremida" the user
saw. The profiles screen did the same (S(76) header ↔ S(32) KIDS).

**Fix.** The wordmark now has three separate `Font` objects, each
loaded once at its size (`src/ui/screen.h`, `src/main.cpp`):
`wordmark` (S(56), top bar), `wordmark_small` (S(24), hero label
and the KIDS circle — 24 instead of 32 there, same condensed face),
`wordmark_large` (S(76), profile-picker header). No `set_size()`
call remains on any draw path (the one left in `components.cpp`
`top_bar()` is a same-size no-op). Frame pacing otherwise stays as
it was: vsync stays off (`eglSwapInterval(0)` — with vsync on,
`eglSwapBuffers` blocks forever on Piglet, per the comment in
`platform_ps4.cpp`), with the manual 60 fps cap in `present()`;
tearing from the missing vsync remains a hardware constraint, but
the per-frame atlas thrash that caused the judder is gone.

### 3. Trailer — feasible, implemented and verified on host

**Verdict: in-app trailer playback IS feasible.** TMDB
`/movie/{id}/videos` (or `/tv/{id}/videos`) returns the YouTube key;
YouTube's player endpoint (Innertube, ANDROID client) returns
`streamingData.formats` with progressive mp4 renditions carrying a
plain `url`, and the app's FFmpeg player already plays any direct
HTTPS URL through its HTTP RangeReader — so no new player was
needed. A `youtube.com/watch` URL on its own is still not playable;
only the resolved direct URL is used.

**Verification on host (2026-11-30), real trailer.** The official
The Odyssey trailer (YouTube `Mzw2ttJD2qQ`, Universal Pictures):
youtubei v1/player answered `playability: OK` with 1 progressive
format (itag 18, 360p mp4, direct URL, no cipher) and 29 adaptive
formats; a Range request to the itag 18 URL answered **206
video/mp4**. An offline harness compiled against the app's real
`json.cpp` and fed the saved live response proves the selection
logic: official Trailer picked first, itag 18 URL chosen
(`TRAILER LOGIC OK`, `/tmp/trailer-test/`).

**Implementation (`src/core/tmdb.{h,cpp}`).**
`TmdbClient::fetch_trailer(type, tmdb_id, cb)`: TMDB `/videos`,
picks the official Trailer, then any Trailer, then a Teaser
(YouTube only), then resolves it via the player endpoint. Only
progressive mp4 formats with a plain `url` are accepted (itag 22
720p preferred, then 18 360p); adaptive formats are video-only or
audio-only and ciphered formats need signature deciphering, so
both are skipped. The direct URL is short-lived (~6 h): it is
resolved fresh on every press, never cached on disk. The Innertube
key in the code is YouTube's own public web-client key, not a user
secret. **Player wiring:** the trailer plays through the existing
`PlayerScreen` as a URL stream (`StreamItem::URL`, addon "YouTube").
`meta_id`/`video_id` are left empty and `has_meta` false, so the
trailer never resumes from — or writes back to — the feature's
saved position (that was a real trap: `player_time_changed` would
otherwise have overwritten the feature's library state with the
trailer's position). **Where:** a third "▶ Trailer" button on the
details screen (Play / + My list / Trailer; Left/Right cycle all
three — the old code advanced both directions, LEFT now goes back)
and a seventh circular button on the expanded card (see §4).
While resolving, the button reads "Loading trailer…"; on failure
the exact reason is shown as a toast ("Trailer: No trailer on
TMDB for this title", "… only ciphered streams", …). No trailer
exists for a title with no TMDB id or no TMDB key: the toast says
so instead of a dead button.

### 4. "…" opens the more-info panel — and nothing else does

**Change.** The expanded panel no longer opens on focus: navigating
onto a poster only focuses it. The focused poster now draws a "…"
chip in its top-right corner (`draw_poster`, `src/ui/card.cpp`).
Pressing X on the focused poster opens the panel; O closes it;
while open, Left/Right walk the seven action buttons (clamped at
the ends, never changing cards) and Up/Down are ignored. A row
rebuild closes the panel (it never sits on stale rows).

**Expanded card (screenshot).** Same panel as the screenshot:
backdrop on top (52%), dark panel below, circular buttons, the
focused action's label under its circle, genres, synopsis. Seven
buttons now: Play, Info, + My list, Watched, Hide, **Trailer**,
"…" (More → details screen). The six left buttons fit in the
S(560) card (6×48 + 5×12 + padding); "…" stays at the far right.

### Sweep: other defects fixed in the touched paths

- `DetailsScreen` button navigation: LEFT and RIGHT both advanced
  forward (`(button_ + 1) % 2`); LEFT now goes back and all three
  buttons (Play / My list / Trailer) cycle.
- Startup: the precompiled-shaders module load result is now
  checked (see §1); the network init is retry-safe (see §1).
- `HomeScreen::move()` no longer walks expanded-card actions when
  the panel is closed (the old code did, so Left/Right on a
  focused poster could silently move the action index).

### Verification

`g++ -std=c++17 -fsyntax-only -Wall` (host; official Khronos
GLES2/EGL headers fetched to `/tmp/stubs`, FreeType/HarfBuzz
headers from `/usr/include`): **all 12 changed host-checkable
translation units pass with zero errors and zero warnings** —
`src/main.cpp`, `src/core/tmdb.cpp`, `src/core/stremio.cpp`
(also `-DSTREMIO_DEV`), `src/net/http.cpp`,
`src/render/font.cpp`, `src/render/renderer.cpp`,
`src/ui/card.cpp`, `src/ui/home_screen.cpp`,
`src/ui/profiles_screen.cpp`, `src/ui/details_screen.cpp`,
`src/ui/components.cpp`, `src/ui/tab_bar.cpp`.
`src/net/http_ps4.cpp` and `src/platform/platform_ps4.cpp` cannot
be host-checked (they need OpenOrbis headers); their diffs were
reviewed by eye — only the init guards, retry safety and the
shaders-module check. Trailer selection logic verified by the
offline harness above (`TRAILER LOGIC OK`). **Not verified:** no
real-PS4 runtime test — the start-up freeze, the home shake and the
trailer playback still need the user's PS4 run to confirm.

## v1.4.2 — Torrent list still empty: full-path audit + on-screen diagnostics, Notflix fidelity round 3 (2026-11-27, PKG build pending)

The user tested v1.4.1 on his PS4 and reported the stream list is still
empty ("os links nao aparecem" — not a single link appears). He did not
say whether he tested v1.4.1 or v1.4.0, so the worst case is assumed:
the list is still empty on the latest build.

### Torrent: end-to-end audit (the list path, not playback)

The whole torrent path was audited end to end and reproduced offline
where possible:

- **Manifest load (startup).** Cinemeta + Torrentio manifests are
  fetched in `start_public_catalog()` via `fetch_json_retry()` (one
  retry, v1.4.1) and their status is recorded in `addon_statuses_`
  (shown in Settings). A failed Torrentio manifest no longer silently
  removes Torrentio — but the app had no way to recover from it short
  of a restart, and the user could not tell from the empty list that
  this was the cause.
- **Stream request (movie AND series, Cinemeta tt-ids AND TMDB
  titles).** `request_streams()` iterates `addons_` for add-ons whose
  `is_resource_supported("stream", …)` is true and whose
  `resource_url()` is non-empty; the countdown fires on every path
  (v1.4.1 fix) and `on_done` always runs. An offline harness compiled
  against the app's real `json.cpp`, `models.cpp`, `magnet.cpp`,
  `sha1.cpp` and fed the real live Torrentio JSON proves the list path
  on host: `Addon::from_json` → `is_resource_supported("stream", …)`
  = 1 for movie and series → correct `resource_url`
  (`https://torrentio.strem.fun/stream/movie/tt0111161.json`, series
  URL with `%3A`-encoded colons) → `Json::parse` →
  **500/500 movie and 500/500 series streams parse as playable**,
  magnets constructed correctly with infoHash + fileIdx + trackers.
  The live endpoints re-verified 2026-11-27: Torrentio manifest
  v0.0.15 (`idPrefixes: ["tt", "kitsu"]`, stream types
  movie/series/anime, no catalogs), movie stream `tt0111161`
  (256,939 bytes, HTTP 200), series stream `tt0944947:1:1`
  (300,100 bytes, HTTP 200). So the parse/filter path is **not** the
  bug; the failure is PS4-specific and was **not reproduced on the
  host**.
- **Autoplay ranking + fallback.** `autoplay_order()` ranks the
  parsed streams (language → quality → seeders, remembered stream
  first when fresh); the player retries the next ranked stream up to
  3 tries. A host ranking test passes. This only runs once streams
  exist, so it cannot cause an empty list.
- **Magnet → TorrentStream → FFmpeg.** The engine is a full custom
  BitTorrent client (`src/torrent/torrent_stream.cpp`, `dht.cpp`,
  `trackers.cpp`, `net.cpp`, `magnet.cpp`): poll loop, DHT bootstrap
  nodes (router.bittorrent.com, dht.transmissionbt.com,
  router.utorrent.com, dht.libtorrent.org), UDP + HTTP tracker
  announces, default trackers listed in `trackers.cpp` ("the ones
  that answered from the PS4 in the hardware probe"), 160 MiB
  in-memory cache, 90 s `OPEN_TIMEOUT`. It was code-reviewed but
  **cannot be exercised on the host** (no PS4 sandbox, no UDP/DHT
  probe here). Whether the Orbis sandbox blocks the UDP sockets /
  DHT the engine needs is still unproven — that is a playback-stage
  question, not a list-stage one, and the user's report is about the
  **list** being empty.
- **One real new bug found in the audit (series only).** For a series,
  `video_id_` is empty until the meta loads; if `request_meta`
  failed, the details screen sat on "Loading episodes…" forever and
  the streams were never requested. For movies this did not apply:
  `video_id_` is set from the meta id before the request and
  `load_streams()` runs regardless of the meta result. Fixed below.

### Torrent: fixes in v1.4.2

- `src/core/stremio.{h,cpp}` — `request_streams()` now counts what
  actually happened: `last_streams_received_` (streams received in
  total), `last_streams_playable_` (with a non-empty playable URL),
  `last_streams_answered_` (add-ons that answered), plus
  `stream_addon_loaded()` (any loaded add-on provides the stream
  resource at all). `run_torrent_test()` (Settings): stage A
  re-fetches the Torrentio manifest when it is missing and appends
  the add-on live (so the test can *fix* the state, not just report
  it), stage B requests streams for the known title `tt0111161` and
  records one line per stage in `torrent_test_lines_`
  ("Manifest: loaded / missing — fetching it now… / FAILED — …",
  "Torrentio: N streams, M playable", "Result: torrent OK — M
  playable streams" / "Result: FAILED — …" / "Result: Torrentio
  answered but returned 0 streams").
- `src/ui/details_screen.{h,cpp}` — a diagnostics line is always
  shown under the stream list once a request ran: "Torrentio: N
  streams received · M playable", or "Torrentio add-on not loaded —
  see Settings > Test torrent", or "Torrentio: loading streams…"
  while waiting. The exact fetch error still appears in
  `streams_status_` when the list is empty. Series meta failure no
  longer hangs on "Loading episodes…": the screen now shows
  "Couldn't load details: <error>".
- `src/ui/settings_screen.{h,cpp}` — new "Test torrent" item (runs
  the test above) and the full stage-by-stage result as display-only
  rows underneath it. The add-on status rows from v1.4.1 are
  unchanged.

### Torrent: honest verdict

The empty list on the PS4 is **still not reproduced on the host**:
every stage of the list path (manifest → stream request → parse →
playable filter → magnet) is proven correct with the real live data
on the host. The remaining candidates are all PS4-only and invisible
from here: the Torrentio manifest fetch failing on the console
(TLS / HTTP pool / first-byte slowness), the stream fetch failing
the same way, or the JSON parse failing on the PS4 worker threads.
The v1.4.2 diagnostics make whichever it is visible on the console
itself — the details screen shows the exact counts, Settings shows
the exact stage and error — so the next test on the real PS4 will
tell us the cause instead of showing a blank list. **If the test
reports the manifest/stream fetch failing on the PS4, the fallback
is the direct HTTP stream URLs Torrentio returns when the add-on
provides them (`behaviorHints` / `url` fields) — not yet implemented,
because no such URL has been observed in the live responses so far.**
The built-in torrent engine's ability to open UDP/DHT on the PS4
sandbox is a separate, still-unproven playback question.

### Torrent: verification

- Offline harness (real live Torrentio JSON through the app's real
  parser + models + magnet code): movie 500/500, series 500/500
  streams parse as playable; magnets correct.
- Live endpoints re-verified 2026-11-27 (see above).
- `g++ -std=c++17 -fsyntax-only -Wall` passes on
  `src/core/stremio.cpp`, `src/ui/details_screen.cpp`,
  `src/ui/settings_screen.cpp` (host, official Khronos GLES2 headers
  in `/tmp/stubs`, FreeType at `/usr/include/freetype2` — the VM
  still has no SDL2/GLES `-dev` packages; see v1.4.1 notes).
- Not runtime-verified on a real PS4 — the diagnostics are the point
  of this release, and they can only be read on the console.

### UI: Notflix fidelity round 3 (user's five screenshots re-read)

- **Poster size / row density** — poster rows 220×330 → 300×450
  (~345×517 px, gap 28): **~4.5 posters per row** (was ~7), matching
  Notflix. Landscape ("Continue watching") rows 520×292 → 300×194,
  same pitch. Library/Discover poster grid 8 → 5 columns. Top 10
  giant numbers S(240) → S(300) (Bebas digits measured at 0.4 em;
  the screenshot's numbers are ~355 px tall).
- **Search screen rebuilt** — top bar added (Search underlined);
  the query field box is gone (the "Search" heading *is* the query
  display: grey placeholder when empty, typed text + red blinking
  cursor when typing); mic + phone icons in dark circles right of
  the heading (drawn from rects — Inter has no U+260E/U+1F3A4
  glyphs); keyboard without the Clear key, Space spans 3 cols,
  Delete spans 3, focused key is white-filled with black text
  (was red-tinted), keys have a thin border; results are now a
  **4-column Explore poster grid** (2:3 posters, IMDb pills) instead
  of landscape card rows — empty query shows the board's posters
  flattened/deduped ("Explore"), typing switches to search results
  ("Results"); grid navigation (4-col, left edge back to keyboard,
  down off the last row to the tab bar); hidden/KIDS filtering
  matches Home.
- **Expanded card** — width S(410) → S(560) (~1.9× poster width,
  matches the screenshot ratio); backdrop 46% → 52% of height; the
  focused action's label now appears under its circle ("Play" under
  the first circle by default). **The rating/year/runtime + "Ends
  at" meta line was removed** — the screenshot's expanded card shows
  only buttons → "Play" → genres → synopsis; that metadata still
  lives on the details screen. (Flagged: say the word if "Ends at"
  should come back.)
- **Hero** — Play button was a fixed 264 px, now measured to its
  label (~158 px, matches the screenshot's narrow button); synopsis
  wrap S(900) → S(640) (3 shorter lines like the screenshot);
  segmented progress moved up to sit level with the buttons' centre.
- **Profile picker** — now the **6 fixed profiles** from the
  screenshot: Perfil 1 (blue, PRIMARY + star), Sam (KIDS, yellow),
  Ana (blue), Leo (green), Eva (purple), Max (gold). KIDS label is
  now "Sam" + small red "KIDS" (was "Kids"); a stored v1.4.0 "Kids"
  profile maps to Sam. KIDS still hides Horror/Terror via the
  unchanged `stremio` logic; profiles still stored in
  `profiles.txt` as name + kids flag.
- **WTW modal** — 1400×680 → 1320×595, title page_header → section
  font, picked poster 200×300 → 220×330. Chips, picked-title layout
  and red "Play now" already matched.
- **Shared top bar** — new `ui::top_bar()` (`src/ui/components.h/
  .cpp`, static Notflix bar: STREMIO wordmark, 6 menu items with red
  underline on the active one, profile name right; same geometry as
  Home's interactive bar), now on Search, Library (My list active),
  Discover (no active item) and Settings (Settings active), with
  their titles/grids shifted down to fit. Wordmark stays STREMIO
  everywhere; no trailer autoplay anywhere.

### UI: deliberately left unfixed

- Mic/phone icons are decorative — no voice-search or cast function
  exists in the app.
- Bottom tab bar kept: it is the app's L1/R1 tab navigation, not
  Stremio appearance.
- Expanded-card focused-action red ring kept as the focus affordance
  (the screenshot shows none, but D-pad navigation needs a visible
  focus).
- Downloads/Calendar menu items still open placeholder screens
  (pre-existing, not in the screenshots' scope).
- Settings list has no scrolling (pre-existing; the header shift
  moves items ~50 px lower, overflow with many add-on rows already
  existed).

### UI: verification

- `g++ -std=c++17 -fsyntax-only -Wall -Isrc -I/tmp/stubs
  -I/usr/include/freetype2` passes with zero errors and zero
  warnings on all 9 UI files changed in this round:
  `theme.cpp`, `components.cpp`, `card.cpp`, `home_screen.cpp`,
  `search_screen.cpp`, `profiles_screen.cpp`, `library_screen.cpp`,
  `discover_screen.cpp`, `settings_screen.cpp` (theme.h covered via
  inclusion). No source was modified to make a check pass. Not
  runtime-verified on a real PS4.

## v1.4.1 — Torrentio links fixed + Notflix audit round 2 (2026-11-27, PKG build pending)

The user tested the v1.4.0 PKG on his PS4: not a single stream link
appeared for the title he opened ("nem um link apareceu"), and the app
still differed from Notflix in several places. Both are fixed here.

### Torrentio: diagnosis (why no link appeared at all)

The services are fine — verified live from the VM on 2026-11-26/27:
`https://torrentio.strem.fun/stream/movie/tt0111161.json` returns HTTP
200 with 500 streams (~257 KB), the manifest is v0.0.15 with a stream
resource, `https://v3-cinemeta.strem.io/meta/movie/tt0111161.json`
returns 200, and the exact PS4 User-Agent (`StremioPS4/1.4.0
(PlayStation 4)`) gets the same 200 + 500 streams (Cloudflare does not
block it). An offline test feeding the real live JSON through the app's
own `Json` parser + `StreamItem::from_json` + `Addon::resource_url`
parses 500/500 streams as playable (magnets built, seeders parsed) and
builds the correct URL (`{transport}/stream/{type}/{id}.json`, series
ids percent-encoded, e.g. `tt0903747%3A1%3A1` → 283 streams). So the bug
is in the app's path on the PS4, not in the services — and the app hid
it completely: a failed manifest fetch, a failed stream fetch and a
stuck "Finding streams…" all looked the same (an empty list with a
generic message, or no message at all).

Root causes found in the code (any one of them alone empties the list
entirely):

1. **A failed Torrentio manifest at startup removed Torrentio from
   the app.** `start_public_catalog()` fetches the Cinemeta and
   Torrentio manifests once, no retry; on failure Torrentio never
   entered `addons_`, so `request_streams()` requested nothing and the
   details screen showed "No streams found" with no cause.
2. **A failed stream fetch was swallowed.** `fetch_json` dropped the
   transport error (`fetch_json`'s callback got `ok=false` and the
   details screen ignored the error string), so a timeout or a busy
   HTTP pool left the list empty with no explanation.
3. **`on_done` could never fire.** In `request_streams`, the fetch
   callback returned early when the session generation changed
   (`gen != gen_`) *without* decrementing the `remaining` countdown,
   so `on_done` never ran and the details screen could sit on
   "Finding streams…" forever — an empty list, no error.
4. **PS4-only resource pressure.** The Torrentio response is the app's
   biggest single JSON (~257 KB) and it competed with the concurrent
   poster/backdrop image fetches for a 2 MiB libSceHttp memory pool
   (4 workers) — exhaustion fails requests with "out of HTTP memory".
   Torrentio also scrapes its providers live, so the first byte can be
   slow, and the old 30 s receive timeout cut the request off.

### Torrentio: fixes

- `src/core/stremio.{h,cpp}` — `fetch_json_retry()`: every manifest,
  meta and stream fetch is retried once on failure. `request_streams`
  counts down `remaining` on *every* path (including the stale-session
  early return), so `on_done` always fires. Failures are recorded in
  `last_streams_error_` ("Torrentio: <reason>", one entry per failed
  add-on) and in `addon_statuses_` (one row per manifest: name when
  loaded, host + error when not). `sync_addons` records the same
  status for the account's add-ons. The smart-autoplay ranking and the
  manual stream list are untouched.
- `src/net/http_ps4.cpp` — libSceHttp memory pool 2 MiB → 8 MiB, net
  pool 256 KiB → 1 MiB; JSON receive timeout 30 s → 60 s (the range
  reader used for video keeps 30 s).
- `src/ui/details_screen.{h,cpp}` — the details screen shows the real
  failure when the list is empty ("Couldn't load streams: Torrentio:
  network error 0x…", or "No add-on in this catalog provides streams
  for this title" when Torrentio never loaded). The TMDB resolve path
  distinguishes a TMDB transport failure ("Couldn't reach TMDB: …")
  from a title that genuinely has no IMDb id. Settings shows one
  "Add-on: <name>" row per manifest ("Loaded" / "Failed: <reason>"),
  so the next test reports the exact cause instead of a blank list.

### Torrentio: verification

- Offline reproduction (real live JSON through the app's real parser):
  movie 500/500 playable, series 283/283 playable, big title
  (tt15398776) 394 streams — the parse/filter path is not the bug.
- Exact PS4 User-Agent against the live endpoints: HTTP 200, 500
  streams — the services do not block the app.
- `g++ -std=c++17 -fsyntax-only -Wall` passes on all changed files
  (see below). The PS4-only failure modes (manifest fetch, HTTP pool,
  30 s timeout, the `gen` countdown) cannot be reproduced on the host
  — they are fixed by the retry / countdown / pool / timeout changes
  and made visible by the error surfacing, and the next run on the
  real PS4 will show the exact error in Settings and on the details
  screen if any of them still fails.

### UI: what was fixed against the Notflix screenshots (round 2)

Re-read all five reference screenshots and audited the code against
them again:

- **Top bar** — no longer a solid black bar: transparent over the hero
  (the hero's top fade is the only thing behind it). Wordmark in
  Bebas Neue (the condensed face Notflix uses; `assets/fonts/
  BebasNeue-Regular.ttf`, SIL OFL, with `BebasNeue-LICENSE.txt`; Inter
  Bold fallback if the file is missing, so a packaging slip can't
  stop the app from starting). Menu items white (were muted grey),
  regular-weight card-title size, focused item gets a white rounded
  outline, active item keeps the red underline (Home shows both, like
  Notflix). "What to watch today?" has a white focus outline (was
  red) and grey text. **Profile: name only, no avatar circle**
  (Notflix shows just "Eva").
- **Hero** — taller: 520 → 620 px, so the rows start at ~68% of the
  screen like Notflix. Logo smaller (150 → 90 px) and the "STREMIO
  FILM / SERIES" label sits higher with the red word in Bebas Neue.
  The metadata line's "IMDb" is **white** in the hero (was yellow;
  yellow "IMDb" is only on the badge pills and the expanded card /
  details screen). The "More information" ⓘ icon is a white outline
  ring (was a muted-grey filled disc).
- **Poster rows** — posters have **no captions** below them anymore
  (Notflix shows none); row height tightened 500 → 430 px. Row titles
  in a regular-weight 28 px font (were 32 px semi-bold).
- **Expanded card** — white border (was a red focus ring, and the
  backdrop corners were painted red); ~1.8x wider (was ~2.3x) and the
  **same height as the poster** (was taller); six circular buttons —
  the "…" sixth action at the far right opens details (Left/Right
  walk all six, × activates) — the four dark buttons have a thin
  light ring, and the "i" button is an outline-circle "i" like the
  hero's.
- **Top 10** — the giant numbers use Bebas Neue (condensed, like
  Notflix's) at ~240 px, hollow (the black fill is gone — it was
  invisible on black anyway, and the poster covers the overlap).
- **"What to watch today?" modal** — the selected chip is now
  **white-filled with black text** (was red-filled); the modal title
  and the picked title are larger.
- **Profile picker** — wordmark in Bebas Neue, larger; "Who's
  watching?" in a huge regular-weight font (was bold); circles have a
  thin dark ring, the focused one a thin white ring (was a solid white
  disc behind it); "PRIMARY" in yellow under "Perfil 1" with a small
  yellow ★ badge at the circle's bottom-right; "KIDS" in condensed
  white capitals; the "Horror titles are hidden" note is gone
  (Notflix shows none — the KIDS filter still hides Horror/Terror).
- **Details screen** — restyled like Notflix's: full-bleed backdrop
  with fades, the title **logo** when available (Cinemeta `meta.logo`,
  else the TMDB logo via `fetch_details`), metadata line "IMDb 9.0
  2025 · 167 min" with yellow IMDb, genres, up to 3 synopsis lines,
  then white "▶ Play" and dark "+ My list" / "✓ In library" buttons
  side by side (Left/Right switch between them, × activates), with
  the Episodes / Streams lists below. The "In library" badge next to
  the title is gone (the button shows the state).

### UI: what was NOT fixed, and why

- **Poster size / row density.** Notflix's posters are ~1.7x wider
  than ours relative to the screen (~4.5 per row vs our ~7). Making
  the cards that big ripples through every row, the expanded card,
  search and library scrolling, and cannot be checked without a
  running build — so the density stays as it is; every element on the
  cards (pills, Top 10 numbers, expanded card) matches.
  *(Superseded in v1.4.2 above: rows are now 300×450, ~4.5 posters
  per row.)*
- **Downloads / Calendar** are still placeholder screens ("coming
  soon"): no download engine or episode calendar exists in this repo
  to wire them to, and no fake feature was invented.
- **Trailer autoplay**: the backdrop stands in for the trailer — the
  app has no YouTube trailer player.
- **Watched / hide glyphs** on the expanded card are still "✓" / "×"
  substitutes: Inter has no eye / eye-slash glyphs (U+1F441 is an
  emoji the PS4 font stack cannot draw).
- **Profiles**: still only the two fixed local profiles ("Perfil 1",
  "Kids") — Notflix shows six with add/manage; there is no profile
  management UI in this app, and none was built.
  *(Superseded in v1.4.2 above: the picker now shows the six fixed
  profiles from the screenshot; add/manage still does not exist.)*
- **The KIDS profile** still hides Horror/Terror titles only (the
  only age signal the catalog data carries).
- No run on a real PS4: the hero rotation, expanded card, modal,
  profile picker, details restyle and playback are still untested in
  runtime. The ▶ / ★ / ✓ glyphs' font coverage could not be checked
  without a running build.

## v1.4.0 — Notflix look, identical where this UI allows (2026-11-26, PKG build pending)

The user asked for the appearance to be identical to the Notflix app
(DaoeZ/notflix). The five reference screenshots (home / card / top10 /
what-to-watch / profiles) were studied first; the wordmark stays
STREMIO — this is the Stremio app, not a Notflix copy — everything else
follows Notflix as closely as this C++/SDL UI allows.

### What changed

- `src/ui/theme.h` — pure black canvas: `BASE_100 #000000` (was
  `#141414`), `BASE_200 #1A1A1A` (was `#1F1F1F`).
- `src/ui/home_screen.h/.cpp` — top bar: menu `Home / Search / My list /
  Downloads / Calendar / Settings` (Home active, red underline), "What to
  watch today?" button and the profile (name only, no avatar) on the
  right. Menu navigation: Home (board), Search and Settings open their
  tabs, My list opens the Library tab, Downloads and Calendar open a
  placeholder screen ("coming soon" — no fake feature), the profile
  opens the picker. Hero: ROTATING banner, one of the first 6 trending
  titles every 8 s, with segmented progress bars bottom-right; "STREMIO
  FILM / SERIES" label; the title shown as the TMDB logo image when
  available (TMDB `/images` logos, pt-BR preferred, else the text title
  in the large condensed font); metadata line "IMDb 8.4  2024 · 167 min"
  (IMDb rating from Cinemeta meta where available, TMDB vote_average as
  fallback labelled TMDB, never IMDb; runtime from TMDB details or
  Cinemeta meta, omitted when unknown); genres line; synopsis max 3
  lines; buttons white "▶ Play" (plays as soon as the first stream is
  found) and dark "ⓘ More information" (opens details). The old
  Séries/Filmes menu filter is gone with the old menu; the hero's
  "+ Minha Lista" button is gone too — adding to the library is now
  Details (△) and the expanded card's "+" button.
- `src/ui/card.h/.cpp` — every poster/landscape card shows an IMDb badge
  pill top-left: black pill, "IMDb" in yellow + white rating ("TMDB
  7.2" when the rating comes from TMDB); no pill when there is no
  rating. Expanded card on focus (poster rows): the focused card grows
  ~1.8x wider (same height as the poster), white border, backdrop on top, dark panel below with six circular
  action buttons (Play, info, + My list, watched eye, hide, "…" for more), the
  "IMDb 9.0  2025– · 53 min" line with "Ends at 8:25 AM" right-aligned
  (now + runtime, local time), genres and 2 synopsis lines. Left/Right
  walk the six buttons first, past the ends they move to the next card;
  × activates the selected button (Play starts playback, info opens
  details, "…" opens details). Top 10 rows: giant OUTLINED rank numbers left of each
  poster (white stroke, hollow, drawn with the Bebas Neue font at
  ~240 px); the old small `#1`–`#10` badges are gone. `Card` gains
  `rating`, `rating_source`, `genres`, `runtime_min`, `logo`, `year`.
- `src/ui/details_screen.h/.cpp` — `Target::auto_play`: the hero /
  expanded-card Play opens details and plays the first playable stream
  as soon as the streams land (guarded so it never fires before any
  stream request ran).
- "What to watch today?" modal (in `home_screen`): title, filter chips
  "Surprise me!", "Under 100 min", "Top rated (7.5+)", "Unwatched in My
  List", a picked title with poster, "2026 · 113 min · ★ 6.6", synopsis
  and buttons "Play now" (red), "More info", "Another pick". Picks come
  from the already-loaded Em alta / Populares / Bem avaliados rows;
  "Under 100 min" fetches the TMDB details for the pick when its runtime
  is unknown and re-picks if it is 100 min or longer (max 5 tries).
- `src/ui/profiles_screen.h/.cpp` (new) — "Who's watching?" with
  "Select a profile to continue", big coloured circles with initials:
  "Perfil 1" (blue) and "Kids" (yellow KIDS circle). Local profiles
  only, stored in `<data dir>/profiles.txt`; shown on first launch and
  when the top-bar profile is selected. No account sync. The KIDS
  profile hides Horror/Terror titles (the only age signal the catalog
  data carries); the picker says so under the Kids circle.
- `src/ui/placeholder_screen.h/.cpp` (new) — plain "coming soon" screen
  for Downloads and Calendar.
- `src/core/models.h/.cpp` — `MetaItem` gains `rating`, `rating_source`,
  `genres`, `runtime_min`, `logo`; `from_json` parses Cinemeta's
  `imdbRating` (number or string), `genres`, `runtime`, `logo`.
- `src/core/tmdb.h/.cpp` — `TmdbItem.genre_ids`; genre names cached
  (`set_genre_names` / `genre_name`, `fetch_genres` answers from the
  cache); `fetch_details(type, id)` chains `/{movie|tv}/{id}` (genres,
  runtime / episode runtime) and `/images` (title logo, pt-BR
  preferred). `to_meta()` now sets the TMDB rating (source "TMDB") and
  the genres from the cached names. **The TMDB key was not touched.**
- `src/core/stremio.h/.cpp` — `BoardRow.top10`; TMDB rows are now
  "Top 10 Filmes no Brasil Hoje" and "Top 10 Séries no Brasil Hoje"
  (region BR) plus the same list rows as v1.3.0; the genre names are
  fetched before the list rows so `to_meta()` can resolve genres; the
  `#n` badges are gone (the rank is the giant number now). Local
  watched / hidden sets (`watched.txt` / `hidden.txt`, one id per line)
  with `toggle_watched()` / `hide_title()`; profiles
  (`profile_name()`, `is_kids_profile()`, `needs_profile_pick()`,
  `set_profile()`, `profile_color_hex()`).
- `src/main.cpp` — first launch shows the profile picker as the root
  screen instead of Home.
- `CMakeLists.txt`, `Makefile.ps4` — `profiles_screen.cpp` and
  `placeholder_screen.cpp` added to the app and PS4 source lists.
- `VERSION` — `1.3.0` → `1.4.0` (tag `v1.4.0`).

### What was verified (v1.4.0)

- `g++ -std=c++17 -fsyntax-only -Wall` (host, with the minimal GLES2 /
  FreeType stubs in `/tmp/gles-stub`) passes with no errors or warnings
  for all 10 new/changed translation units, in both the release path
  and `-DSTREMIO_DEV`. One real bug was caught and fixed this way:
  `card_meta_line` was defined inside an anonymous namespace while
  `card.h` declared it at global scope (ambiguous overload).
- The final `stremio-ps4-1.4.0.pkg` is NOT built here — another agent
  owns the build and was already holding the re-downloaded toolchain.

### Honest limits of the Notflix look

- No trailer autoplay on the focused card: this app has no YouTube
  trailer player, so the backdrop image stands in for the trailer.
- Downloads and Calendar are placeholder screens ("coming soon") — no
  download code exists in this repo to wire them to, and no fake
  downloads were invented.
- The KIDS profile hides Horror/Terror titles only: no age-rating /
  certification data exists in the Cinemeta or TMDB list responses, so
  there is nothing else to filter on.
- The "Ends at" time uses the device's local time; on a PS4 that may
  be UTC if no timezone is set.
- The ▶ / ★ / ✓ glyphs come from the Inter / Noto fallback fonts;
  glyph coverage could not be checked without a running build.
- Menu and modal labels are in English, exactly as in the Notflix
  screenshots; the catalog row titles stay pt-BR as in v1.3.0.
- No run on a real PS4, no runtime test of the hero rotation, the
  expanded card, the modal, the profile picker or playback.

### Smart autoplay with Torrentio (v1.4.0)

Play (hero, expanded card, details Play button) no longer takes the
first playable stream: it ranks the Torrentio streams and picks the
best one, Notflix-style.

- Ranking (default "Language first"): (a) audio — dubbed pt-BR first,
  then dual audio, then legendado (pt-BR subtitles), then original /
  untagged; (b) quality — 1080p first, then 720p, then 2160p (the PS4
  build uses FFmpeg software decode, so 1080p is the safe sweet spot
  and outranks 2160p), then 480p; (c) seeders — 15+ first, then 5+,
  then 1+, then 0, then streams that report no seeders. Ties keep
  add-on order. "Quality first" swaps (a) and (b).
- Language detection reads the tags in the stream title
  ("DUBLADO", "PT-BR", "Português", the 🇧🇷 flag, "LEGENDADO",
  "DUAL"), accent-insensitively. A stream mislabelled by the add-on
  can be picked wrongly — the manual stream list on the details
  screen is the override, and picking a stream there plays it with
  no autoplay fallbacks.
- Last working link: the first time a stream actually reaches PLAYING,
  its infoHash/fileIdx (or direct URL) is saved per title in
  `last_streams.txt` with a timestamp. The next Play reuses it when
  it is still in the fresh Torrentio results and younger than 7 days.
- If a picked stream fails before PLAYING, the player retries the
  next ranked stream automatically — at most 3 attempts (the pick +
  2 fallbacks) — then shows the failure screen, where ○ goes back to
  the stream list. The add-on subtitles requested for the first
  stream are kept across a fallback retry.
- Settings → Autoplay: "Autoplay priority" (Language first /
  Quality first), "Preferred quality" (1080p / 720p / Best available),
  "Preferred audio" (Portuguese / Original). Saved in `autoplay.txt`.

### What was verified (v1.4.0 autoplay)

- `g++ -std=c++17 -fsyntax-only -Wall` (host, minimal GLES2 /
  FreeType stubs) passes with no errors for all 8 new/changed
  translation units, in the host path and `-DSTREMIO_DEV` for
  stremio.cpp. One real bug was caught and fixed: `has()` took
  `const char *` while the quality check passed a `std::string`.
- A standalone ranking test (compiled against the real autoplay.cpp
  + models.cpp) passes: dubbed 1080p beats dubbed 720p/2160p and
  legendado under "Language first"; quality-first ranks quality
  before audio; original-audio preference puts legendado first;
  streams without seeder info rank below ones with it; unplayable
  streams are excluded.
- The final `stremio-ps4-1.4.0.pkg` is NOT built here — the build
  agent owns the final build.

## v1.3.0 — TMDB rows, Notflix-style (2026-11-26, PKG build pending the user's key)

Notflix is only a presentation layer: it hosts no content. Movies come
from (1) Stremio add-ons — catalog + streams, which this app already does
via Cinemeta + Torrentio — and (2) the TMDB API for metadata/artwork and
ready-made rows. This version adds (2). No Android/Kotlin code was copied
and no API key was invented: `DEFAULT_TMDB_API_KEY` in
`src/core/tmdb.cpp` is empty until the user sends his own key.

### The TMDB key — how it works

- The user creates a free key at themoviedb.org → Settings → API
  ("API Key (v3 auth)").
- That key is embedded as the default (`DEFAULT_TMDB_API_KEY`) when he
  sends it, and the v1.3.0 PKG is built with it inside.
- The key is still editable on the PS4: Settings → "TMDB API key"
  opens an on-screen keyboard (a–z, 0–9, Delete / Clear / Done). Saving
  stores it in `<data dir>/tmdb_key.txt` and reloads the board at once;
  saving an empty field clears the custom key and falls back to the
  embedded default. The key is never shown on screen (the Settings item
  only reads "Set" / "Not set").
- Without any key (default empty and nothing typed), the TMDB rows are
  hidden and Home shows a hint row ("Add your free TMDB API key in
  Settings…"); the Cinemeta rows keep working exactly as in v1.2.0.

### What changed

- `src/core/tmdb.h/.cpp` (new) — `TmdbClient`: base
  `https://api.themoviedb.org/3`, `language=pt-BR`, `region=BR`, image
  base `https://image.tmdb.org/t/p/w500` (posters) and `/w1280`
  (backdrops), reusing the existing `http::get` + JSON layers.
  Endpoints: `trending/movie/day`, `trending/tv/day`, `movie/popular`,
  `movie/top_rated`, `movie/now_playing`, `genre/movie/list`,
  `discover/movie?with_genres=`, `movie/{id}/external_ids` and
  `tv/{id}/external_ids`. `to_meta()` maps a result to `MetaItem`
  (id `tmdb:<id>`, type movie/series, TMDB poster/backdrop, year +
  rating as release info, `badge` for the Top 10 rank).
- `src/core/stremio.h/.cpp` — `tmdb_has_key()`, `tmdb_key()`,
  `set_tmdb_key()` (loads the stored key in `init()`, defaulting to
  `DEFAULT_TMDB_API_KEY`). `load_board()` now also appends TMDB rows
  (placeholders filled by their own fetch; `fetch_rows` skips rows with
  an empty url) and Cinemeta genre rows. TMDB rows: Em alta, Top 10 no
  Brasil (first 10, badges `#1`–`#10`), Populares, Bem avaliados,
  Lançamentos, Séries em alta, plus genre rows from `genre/movie/list`
  (Ação, Comédia, Drama, Terror, Ficção científica, Romance, Animação,
  Suspense via `discover/movie?with_genres=`). Stale answers are dropped
  with `tmdb_gen_`. Cinemeta genre rows (no key needed — the live
  manifest 3.0.14 gives the `top` catalogs a `genre` extra): Ação,
  Comédia, Drama, Terror, Ficção científica, Romance, Animação,
  Suspense as "… — Filmes" rows via `resource_url("catalog", "movie",
  "top", {{"genre", ...}})`.
- `src/core/models.h` — `MetaItem::badge` (Top 10 rank, "" = none).
- `src/ui/card.h/.cpp` — `Card::tmdb_id` (parsed from `tmdb:<id>`) and
  `badge` copied in `from_meta()`; `open_details()` passes the card's
  description and `tmdb_id` to the details screen.
- `src/ui/details_screen.h/.cpp` — for a TMDB title the meta comes from
  the card; `resolve_tmdb()` calls `external_ids` to get the IMDb tt-id,
  then `request_meta()` (episodes for series) and the existing
  `request_streams()` with that tt-id. Torrentio playback is unchanged.
  If TMDB returns no IMDb id (or no add-on meta for a series), the
  details screen shows "Sem torrent disponível para este título."
  instead of crashing.
- `src/ui/settings_screen.h/.cpp` — new "TMDB API key" item + on-screen
  keyboard editor overlay (same key grid as the search screen).
- `src/ui/home_screen.cpp` — hint row when no TMDB key is set.
- `CMakeLists.txt`, `Makefile.ps4` — `src/core/tmdb.cpp` added to the
  app, unit-test and PS4 source lists.
- `VERSION` — `1.2.0` → `1.3.0` (tag `v1.3.0`).

### What was verified (v1.3.0, before the key arrives)

- Update 2026-11-26: the user's key arrived, was embedded as the
  default and validated (movie/popular returned 20 results, pt-BR);
  the intermediate `stremio-ps4-1.3.0.pkg` was built (38 MB) but NOT
  delivered — it is superseded by v1.4.0 above.
- Live Cinemeta manifest check (2026-11-26): v3.0.14, `movie/top` and
  `series/top` (and both `imdbRating` catalogs) carry a `genre` extra
  with the genre list used above — the no-key genre rows are real.
- `g++ -std=c++17 -fsyntax-only -Wall` (host, with minimal GLES2 /
  FreeType stubs, as in v1.2.0) passes with no errors or warnings for
  all 8 new/changed translation units. Two real bugs were caught and
  fixed this way: `SettingsScreen::press_key` declared against the
  wrong `Key` type, and `resolve_tmdb()` passing `"tv"` to a
  `fetch_imdb_id()` that expects `"series"`. Note: the OpenOrbis
  toolchain that built v1.2.0 (`/opt/OpenOrbis/PS4Toolchain`) is no
  longer present in this VM, so no PS4-target compile was possible
  this time; the full build happens when the key arrives.
- TMDB reachability check (2026-11-26): the trending endpoint answers
  with the expected `{"status_code": 7, "Invalid API key"}` for a dummy
  key — the host is reachable; real responses can't be verified until
  the user's key is in.
- The final `stremio-ps4-1.3.0.pkg` is NOT built yet — it is built
  after the user's key is embedded as the default. The old
  `build_ps4/stremio-ps4-1.2.0.pkg` is still on disk, kept aside; it
  will be replaced by the v1.3.0 rebuild.

## What changed (v1.2.0)

- `src/ui/theme.h` — Netflix palette, role names unchanged (daisyUI):
  `BASE_100 #141414`, `BASE_200 #1F1F1F`, `BASE_300 #2A2A2A`,
  `BASE_CONTENT #FFFFFF`, `BASE_CONTENT_MUTED #B3B3B3`,
  `PRIMARY #E50914`, `PRIMARY_CONTENT #FFFFFF`, `SECONDARY #FFFFFF`,
  `ACCENT #E50914`, `WARNING #F2C14E` (unchanged), `ERROR #FF8A80`
  (unchanged), new `SUCCESS #46D369` for the seeder traffic light only
  (green = 15+ seeders, since `PRIMARY`/`ACCENT` are red now).
  `FOCUS_SCALE` 1.10 → 1.08.
- `docs/DESIGN.md` — colour table updated; new "Netflix-style Home
  (v1.2.0)" section.
- `src/ui/home_screen.cpp/.h` — top bar with the red `STREMIO` wordmark,
  menu `Início / Séries / Filmes / Minha Lista`, account on the right;
  hero with the featured title's backdrop, vertical fade, title, synopsis
  and `[ Assistir ]` / `[ + Minha Lista ]` buttons; `Continue watching`
  stays 16:9 landscape with progress, catalog rows are 2:3 posters.
  Focus zones: -3 menu, -2 hero, -1 tab bar, >= 0 rows. Menu filter:
  Séries/Filmes keep only rows and cards of that type; Minha Lista opens
  the Library tab. D-pad / × / ○ / L1 / R1 unchanged.
- `src/ui/card.h/.cpp` — `Card` gains `description` and `poster_images`
  (from `MetaItem`); `draw_poster` uses portrait artwork;
  `CardRow::Kind { LANDSCAPE, POSTER }` and `draw_row` dispatches on it
  (posters ~220×330). Search rows keep the default `LANDSCAPE` kind.
- `src/ui/details_screen.cpp/.h` — header backdrop full-bleed with a
  vertical fade into the canvas (replaces the uniform 0.78 overlay);
  white `Play` button above the lists, first in focus order (Up from the
  top of the lists); it plays the first playable stream, or shows
  "Finding streams…" while loading. Seeder badge green is now `SUCCESS`.
  Episode / stream lists and the add-on filter are unchanged.
- `src/core/stremio.h/.cpp` — public catalog mode:
  `start_public_catalog()`, `public_mode()`, flag `public_`. Loads the
  built-in Cinemeta + Torrentio manifests with the existing
  `add_extra_addons` manifest loop (now available in all builds; the
  `STREMIO_PS4_DEMO_ADDONS` env list stays dev-only). No auth key, no
  Stremio API calls, nothing written to an account. After loading, the
  existing `after_sync()` → `load_board()` builds the board. `logout()`
  clears the flag. Library changes in this mode stay in the session only
  (`push_library_item` already returns early when not logged in).
- `src/main.cpp` — when signed out, the root screen is now Home in
  public-catalog mode (calls `start_public_catalog()` once) instead of
  the sign-in screen.
- `src/ui/settings_screen.cpp/.h` — new `SIGN_IN` item ("Sign in (QR
  code)") when signed out; it pushes `LoginScreen`. Sign-out item only
  appears when signed in. Other items unchanged.
- `VERSION` — `1.1.0` → `1.2.0` (plain semver; the release workflow
  rejects any tag outside `vMAJOR.MINOR.PATCH`, so the tag is `v1.2.0`,
  never `v1.2.0-netflix`).

Nothing in `src/torrent/`, `src/net/byte_source.*`, the players or the
add-on handling changed. No new provider was added.

## Exact APIs used (all already consumed by the existing code paths)

- Manifests (built in):
  `GET https://v3-cinemeta.strem.io/manifest.json` — Cinemeta 3.0.14,
  resources catalog/meta, types movie/series.
  `GET https://torrentio.strem.fun/manifest.json` — Torrentio 0.0.15,
  resource stream, types movie/series/anime.
- Catalog (via the existing `Addon::resource_url` + `load_board()`):
  `GET https://v3-cinemeta.strem.io/catalog/{movie|series}/{top|imdbRating}.json`
  → `{"metas":[{id, type, name, poster, background, releaseInfo,
  description, ...}]}`. Note: this endpoint currently answers HTTP 307
  to `https://cinemeta-catalogs.strem.io/top/catalog/movie/top.json`;
  the app's existing HTTP layer follows the redirect, exactly as the
  logged-in board already does today.
- Meta: `GET https://v3-cinemeta.strem.io/meta/{type}/{id}.json`
  (existing `request_meta`).
- Streams: `GET https://torrentio.strem.fun/stream/{type}/{video_id}.json`
  → `{"streams":[{name, title, infoHash, fileIdx, sources,
  behaviorHints}]}` (existing `request_streams`).
- Playback: `StreamItem::playable_url()` → magnet → `ByteSource::create`
  → `TorrentStream` (built-in engine). No server.

## What was verified

- Full read of the touched files and their callers before editing.
- Live checks (2026-11-26): both manifests return as above; the
  Torrentio stream endpoint returns streams with `infoHash`/`fileIdx`
  for `tt0111161`; the Cinemeta catalog endpoint answers 307 to the
  `cinemeta-catalogs.strem.io` host (redirect followed by the app's HTTP
  layer).
- `g++ -std=c++17 -fsyntax-only` (with a minimal local GLES2 stub, since
  this VM has no SDL2/GLES dev headers) passes with no errors or
  warnings for all 15 UI/core translation units, in both the release
  path and `-DSTREMIO_DEV`. One real bug was caught and fixed this way:
  `home_screen.cpp` used `images::first` without including
  `../net/images.h`.
- `git diff --stat`: 14 files changed, no TorrServer files, no changes
  under `src/torrent/` or `src/net/`.

## What was NOT verified

- `./build.sh test` — CMake configure fails in this VM: the required
  pkg-config packages `sdl2`, `glesv2`, `libcurl`, `libavformat`,
  `libavcodec`, `libswscale`, `libswresample`, `libavutil` are not
  installed (only runtime libraries, no `-dev` headers). No system
  packages were installed.
- `./build.sh desktop` — same missing dependencies.
- `./build.sh ps4` — this VM has no Docker/Podman and no OpenOrbis
  toolchain, so the PS4 package cannot be built here.
- No run on a real PS4, no runtime test of the hero, menu filter,
  public board, or playback. The GitHub Actions desktop job is the
  first real compile check; the PS4 job is the first real package.

## Building the PKG

Preferred (no local toolchain needed):

```sh
git add -A && git commit -m "Netflix UI + public Popcorn catalog (v1.2.0)"
git tag v1.2.0
git push origin main v1.2.0
```

`.github/workflows/build.yml` ("Version from the tag") validates the tag
as `vMAJOR.MINOR.PATCH`, builds `./build.sh ps4` and attaches
`build_ps4/stremio-ps4-1.2.0.pkg` to the release. The desktop job in
the same workflow runs the unit tests.

Local, on a Linux x86-64 machine with Docker or Podman:

```sh
./build.sh ps4   # ~10 min the first time (builds FFmpeg); output build_ps4/stremio-ps4-1.2.0.pkg
```

Without Docker: set `OO_PS4_TOOLCHAIN` to the OpenOrbis v0.5.4
`PS4Toolchain` folder and run `./build.sh ps4 --local` (see
`BUILDING.md`).

Install on the PS4: copy the `.pkg` to `/data/pkg/` via GoldHEN's FTP
server and install with GoldHEN's Package Installer, as in v1.1.0.

## Known limitations

- "Minha Lista" in public (signed-out) mode lives only in the session:
  it is lost when the app closes. Sign in (Settings → Sign in, QR
  code) to persist the library on the Stremio account.
- The default Torrentio manifest is not filtered to pt-BR; most
  returned sources are not Brazilian. A Torrentio manifest configured
  with pt-BR providers is a future option, not implemented here.
- Streams come from the add-ons the signed-in account already has,
  plus the built-in Torrentio in public mode. The public board shows
  the 4 Cinemeta rows that need no extra (`movie/top`, `series/top`,
  `movie/imdbRating`, `series/imdbRating`).
- The hero shows the first board card with artwork; before the catalog
  loads it shows "Loading catalog…".
