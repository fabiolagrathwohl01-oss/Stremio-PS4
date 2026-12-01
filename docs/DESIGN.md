# Design

Stremio PS4 is designed for a 1920×1080 canvas viewed from across the room.
The values below live in `src/ui/theme.h`. Every size there is the base value
below × 1.15 (`BASE_SCALE`), which reads better on a TV, times the UI scale
chosen in Settings (80–130%). Video subtitles keep their size at any UI
scale.

## Typography

Font: Inter (`assets/fonts`), with Noto fallbacks for other scripts (Arabic, Hebrew, Indic, Thai, CJK...).
The wordmark and the Top 10 rank numbers use Bebas Neue (`assets/fonts/BebasNeue-Regular.ttf`, SIL OFL) —
the condensed face Notflix uses — with Inter Bold as the fallback if the file is missing.

| Role | Base size | Weight |
|---|---|---|
| Page header / title | 48 px | Bold |
| Section / category header | 32 px | Semi-Bold |
| Card title / menu item | 24 px | Medium |
| Description / muted metadata | 20 px | Regular |
| Subtitles | 42 px | Semi-Bold |
| Wordmark (top bar) | 56 px | Bebas Neue |
| Wordmark (profile picker) | 76 px | Bebas Neue |
| Display ("Who's watching?") | 72 px | Regular |
| Row title | 28 px | Regular |

## Colours

The colour tokens use [daisyUI](https://daisyui.com)'s semantic theme roles,
so a screen asks for a role ("a surface", "the focus colour") and never a raw
colour. The values are the brand palette.

| Token | Value | Use |
|---|---|---|
| `BASE_100` | `#000000` | Backdrop canvas (pure black, Notflix v1.4.0) |
| `BASE_200` | `#1A1A1A` | Cards, list rows, keys, fields, the tab box |
| `BASE_300` | `#2A2A2A` | Elevated parts on `BASE_200`: key caps, avatar |
| `BASE_CONTENT` | `#FFFFFF` | Text (muted: `#B3B3B3`) |
| `PRIMARY` | `#E50914` | Focus rings, active tab, progress (Netflix red) |
| `SECONDARY` | `#FFFFFF` | Focus ring on an already-active item |
| `ACCENT` | `#E50914` | Badges, "in use" dots, toasts (Netflix red) |
| `SUCCESS` | `#46D369` | Torrents with 15+ seeders (green traffic light; `PRIMARY`/`ACCENT` are red now) |
| `WARNING` | `#F2C14E` | Torrents with 5–14 seeders |
| `ERROR` | `#FF8A80` | Errors, the sign-out confirmation, torrents with under 5 seeders |

As in daisyUI, `PRIMARY` is kept for what has the focus or is selected;
headings use `BASE_CONTENT`.

## Shape

| Token | Base value | Use |
|---|---|---|
| `RADIUS_FIELD` | 12 px | Cards, buttons, keys, list rows |
| `RADIUS_BOX` | 24 px | Large panels |
| `RADIUS_SELECTOR` | pill | Tabs, filter chips, badges |

## Components

`src/ui/components.h` has the shared pieces, each modelled on a daisyUI
component:

| Component | daisyUI | Where |
|---|---|---|
| Focus chrome (`begin_focus` / `end_focus`) | btn, card | Every focusable element |
| `chip` | btn, filter | Tabs, the Library's type and sort filters, the details page's add-on filter |
| `badge` | badge | "3 new episodes" on cards, "In library", a torrent's seeders (green 15+, amber 5–14, red under 5) |
| `progress` | progress | Watch progress, the player's timeline |
| `status` | status | The playing track, the current episode |
| `avatar` | avatar | The signed-in account on Home |
| `hints`, `kbd` | kbd | Controller hints (× Select, ○ Back, L1 / R1) |
| `Toast` | toast + alert | Short confirmations and errors |
| Tab bar (`tab_bar.h`) | tabs-box | The four main tabs |
| Add-on filter (`DetailsScreen::draw_filter`) | tabs-box, smaller | All / one add-on above the streams; L1 / R1 or Up from the first stream |
| Card rows (`card.h`) | carousel | Home and Search |
| Poster cards (`draw_poster`) | card | The Library grid: artwork, caption below |

## Focus

- Focused cards, buttons and list items animate in about 150 ms. They scale
  to 1.08× (lists 1.03×) and become fully opaque, with a 4 px ring.

## Netflix-style Home (v1.2.0)

- Top bar: red `STREMIO` wordmark on the left, menu `Início / Séries /
  Filmes / Minha Lista` in the middle, account on the right.
- Hero: the featured title's backdrop full-width with a vertical fade into
  the canvas, big title, synopsis and `[ Assistir ]` / `[ + Minha Lista ]`
  buttons. The hero is a focus zone above the rows.
- `Continue watching` stays as 16:9 landscape cards with a progress bar;
  the catalog rows below it are 2:3 portrait posters (`CardRow::POSTER`).
- Public catalog (Popcorn style): without a sign-in the app shows the
  public Cinemeta catalogs (`movie/top`, `series/top`, `movie/imdbRating`,
  `series/imdbRating`) with Torrentio streams, played by the built-in
  torrent engine. No server is involved; "Minha Lista" in this mode lives
  only in the session. Signing in (Settings → Sign in, QR code) restores
  the library, Continue watching and the account's add-ons.
- Unfocused items return to 1.0× and dim to 60% opacity.
