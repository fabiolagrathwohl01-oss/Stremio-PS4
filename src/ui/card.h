// Title cards (landscape artwork, title, subtitle, progress, badge) and the
// rows of them used by Home and Search, plus opening a card's details.
#pragma once

#include "../core/models.h"
#include "screen.h"
#include "theme.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

struct BoardRow;

struct Card {
	std::string title, subtitle, badge;
	float progress = 0;              // 0..1, 0 = no bar
	std::vector<std::string> images; // artwork URLs, best first (landscape)
	std::vector<std::string> poster_images; // portrait artwork URLs, best first
	std::string description;         // synopsis, for the Home hero
	std::string meta_id, type;       // what the card opens
	int tmdb_id = 0;                 // TMDB id when meta_id is "tmdb:<id>", else 0
	std::string poster, release_info;
	// Notflix-style metadata (v1.4.0): display rating + source, genres,
	// runtime in minutes (-1 = unknown), title logo URL, release year.
	double rating = -1;
	std::string rating_source, genres, logo;
	int runtime_min = -1, year = 0;
	// "Serviços" tile (v1.4.6): a solid brand-colour tile with the service
	// name, no poster — drawn by draw_poster instead of artwork. The tile
	// opens its service page, never the expanded panel.
	bool service_tile = false;
	uint32_t service_color = 0; // 0xRRGGBB
	// Rotten Tomatoes scores (v1.4.6): Tomatometer / Popcornmeter % from
	// the live RT browse response, -1 = the response carried no score
	// (shown as nothing, never invented); Certified Fresh flag.
	int rt_critics = -1, rt_audience = -1;
	bool rt_certified = false;
	float focus = 0;                 // animated 0..1

	static Card from_meta(const MetaItem &m);
};

// Draws `c` at (x, y), w x h, scaled up and ringed by its focus.
void draw_card(Renderer &r, Fonts &fonts, const Card &c, float x, float y, float w, float h);

// Poster card (Library): portrait artwork with the progress bar and badge on
// it, and the title and subtitle in poster_caption_h() below it (over the
// artwork they'd clash with the title printed on most posters).
// `white_ring` draws the focus ring in white instead of PRIMARY — for
// posters on a brand-coloured page, where a red ring would vanish.
inline float poster_caption_h() { return theme::S(84); }
void draw_poster(Renderer &r, Fonts &fonts, const Card &c, float x, float y, float w, float h, bool white_ring = false);

// The poster grid of Library and Discover, between the screen margins: 5
// columns at 100% UI scale (Notflix's ~4.5-large-posters density), fewer
// and bigger posters at larger scales.
namespace poster_grid {
inline int columns() { return std::clamp((int)std::lround(5 * 100.0 / theme::ui_scale_percent()), 5, 10); }
inline float gap() { return theme::S(28); }
inline float row_gap() { return theme::S(20); }
inline float card_w() { return (1920 - 2 * 120 - (columns() - 1) * gap()) / columns(); }
inline float card_h() { return card_w() * 1.5f; } // posters are 2:3
inline float cell_h() { return card_h() + poster_caption_h(); }
inline float pitch() { return cell_h() + row_gap(); }
} // namespace poster_grid

// Pushes the details screen for `c`. `auto_play` starts playback as soon
// as the first playable stream is found (the hero / expanded-card Play).
void open_details(const Card &c, Fonts &fonts, Navigator &nav, bool auto_play = false);

// "IMDb 9.0  2025– · 53 min": rating (source in yellow), year, runtime.
std::string card_meta_line(const Card &c, int runtime_min);

// The expanded card (Notflix's signature interaction): the focused poster
// card grows wider and shows its backdrop on top and a dark panel below
// with circular action buttons. `expanded` carries the selected action
// (0 Play, 1 Info, 2 + My list, 3 Watched, 4 Hide, 5 Trailer, 6 More "…"
// = details, 7 Curtir, 8 Não curtir) and the state the panel shows; "" /
// -1 fields fall back to the card's own data.
struct ExpandedCard {
	int action = 0;
	bool watched = false, in_library = false;
	bool liked = false, disliked = false; // v1.4.6: Curtir / Não curtir state
	std::string ends_at; // "8:25 AM", "" = runtime unknown
	std::string genres;  // "" = the card's own genres
	int runtime_min = -1; // -1 = the card's own runtime
};

// A content type as a filter label: "movie" -> "Movies", "anime" -> "Anime".
std::string type_label(const std::string &type);

// A titled, horizontally scrolling row of cards; without cards it shows a
// status line instead (loading, error).
struct CardRow {
	enum Kind { LANDSCAPE, POSTER }; // LANDSCAPE: 16:9 cards; POSTER: 2:3 posters
	Kind kind = LANDSCAPE;
	std::string title, status;
	bool status_is_error = false;
	bool top10 = false; // giant outlined rank numbers left of each poster
	std::vector<Card> cards;
	int selected = 0;
	float scroll = 0; // animated x offset

	// Row for an add-on catalog. False if there's nothing to show.
	static bool from_board(const BoardRow &b, const std::string &loading, const std::string &error_prefix, CardRow &out);
};

// Geometry of a row of cards.
struct CardRowLayout {
	float card_w, card_h, gap;
	float cards_offset; // title top -> cards top
	float height;       // with cards
	float status_height; // without cards
};

// Index of the next row with cards after `from` in direction `step`, or -1.
int next_row_with_cards(const std::vector<CardRow> &rows, int from, int step);
// Keeps the selection, scroll and focus animation of rows (by title) that
// existed before a rebuild.
void carry_over(std::vector<CardRow> &rows, const std::vector<CardRow> &old);
float row_height(const CardRow &row, const CardRowLayout &l);
// Animates card focus (`focused` = this row has the focus) and the scroll
// that keeps the selected card in a `view` px wide window.
void update_row(CardRow &row, bool focused, const CardRowLayout &l, float view, double dt);
// Title and cards (or the status line) at (x, y), `view` px wide; the focused
// card is drawn last so it overlaps its neighbours. POSTER rows draw posters.
// `expanded` (Home only): the focused poster card is drawn as the wide
// Notflix expanded card instead of a plain poster.
void draw_row(Renderer &r, Fonts &fonts, const CardRow &row, const CardRowLayout &l, float x, float y, float view,
		const ExpandedCard *expanded = nullptr);
