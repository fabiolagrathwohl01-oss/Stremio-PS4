#include "card.h"

#include "../core/stremio.h"
#include "../net/images.h"
#include "../platform/platform.h"
#include "components.h"
#include "details_screen.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>

using theme::S;

Card Card::from_meta(const MetaItem &m) {
	Card c;
	c.title = m.name;
	c.subtitle = m.release_info;
	c.images = m.landscape_images();
	c.poster_images = m.poster_images();
	c.description = m.description;
	c.meta_id = m.id;
	c.type = m.type;
	c.badge = m.badge;
	if (m.id.rfind("tmdb:", 0) == 0) c.tmdb_id = atoi(m.id.c_str() + 5);
	c.poster = m.poster;
	c.release_info = m.release_info;
	c.rating = m.rating;
	c.rating_source = m.rating_source;
	c.genres = m.genres;
	c.runtime_min = m.runtime_min;
	c.logo = m.logo;
	if (m.release_info.size() >= 4 && std::isdigit((unsigned char)m.release_info[0]) &&
			std::isdigit((unsigned char)m.release_info[1]) && std::isdigit((unsigned char)m.release_info[2]) &&
			std::isdigit((unsigned char)m.release_info[3])) {
		c.year = atoi(m.release_info.c_str());
	}
	return c;
}

std::string type_label(const std::string &type) {
	if (type == "movie") return "Movies";
	if (type == "series") return "Series";
	if (type == "channel") return "Channels";
	if (type == "tv") return "TV";
	std::string label = type;
	if (!label.empty()) label[0] = (char)toupper((unsigned char)label[0]);
	return label;
}

namespace {
// Artwork (or the title's initial) in a rounded w x h box.
void draw_artwork(Renderer &r, Fonts &fonts, const Card &c, float x, float y, float w, float h,
		const std::vector<std::string> &images) {
	r.rounded_rect(x, y, w, h, theme::radius_field(), theme::BASE_200);
	const Texture &art = images::first(images);
	if (art.valid()) {
		r.image_cover(art, x, y, w, h);
	} else {
		size_t first = 0; // whole UTF-8 character (e.g. "Ж", "千")
		if (!c.title.empty()) next_codepoint(c.title, first);
		const std::string initial = c.title.substr(0, first);
		const float iw = fonts.page_header.measure(initial);
		r.text(fonts.page_header, initial, x + (w - iw) / 2, y + h / 2 + S(16), theme::BASE_CONTENT_MUTED);
	}
}

// The artwork is square-cornered: cap its corners in the colour behind it
// (the focus ring while it shows).
void round_artwork(Renderer &r, const Card &c, float x, float y, float w, float h, const Color &ring) {
	r.round_corners(x, y, w, h, theme::radius_field(),
			c.focus > 0.02f ? mix(theme::BASE_100, ring, c.focus) : theme::BASE_100);
}

void draw_badge(Renderer &r, Fonts &fonts, const Card &c, float x, float y, float w) {
	if (c.badge.empty()) return;
	const float bw = ui::badge_width(fonts.body, c.badge);
	ui::badge(r, fonts.body, c.badge, x + w - S(16) - bw, y + S(16), theme::ACCENT, theme::ACCENT_CONTENT);
}

// Notflix rating pill, top-left: black pill, the source ("IMDb" / "TMDB")
// in yellow, the rating in white. Nothing when there is no rating.
void draw_rating_pill(Renderer &r, Fonts &fonts, const Card &c, float x, float y) {
	if (c.rating <= 0 || c.rating_source.empty()) return;
	char buf[16];
	snprintf(buf, sizeof(buf), "%.1f", c.rating);
	const float pad = fonts.small.size() * 0.6f;
	const float w = fonts.small.measure(c.rating_source + " " + buf) + 2 * pad;
	const float h = ui::badge_height(fonts.small);
	r.rounded_rect(x, y, w, h, theme::radius_selector(), rgb(0x000000));
	const float baseline = y + h / 2 + fonts.small.size() * 0.36f;
	float tx = x + pad;
	tx += r.text(fonts.small, c.rating_source, tx, baseline, theme::WARNING);
	r.text(fonts.small, " " + std::string(buf), tx, baseline, theme::BASE_CONTENT);
}

// Rotten Tomatoes pills (v1.4.6), stacked top-left under the rating
// pill: "RT 92%" (Tomatometer, red "RT" — the tomato glyph U+1F345 is
// not in the UI fonts, so plain text), "Popcorn 95%" (Popcornmeter),
// and a gold "Certified Fresh" pill when RT marks the title Certified
// Fresh. A pill is drawn only when the live RT response carried that
// score — no score, no pill, never a placeholder.
void draw_rt_pills(Renderer &r, Fonts &fonts, const Card &c, float x, float y) {
	if (c.rt_critics < 0 && c.rt_audience < 0 && !c.rt_certified) return;
	const float pad = fonts.small.size() * 0.6f;
	const float h = ui::badge_height(fonts.small);
	float py = y;
	auto pill = [&](const std::string &label, const std::string &value, const Color &label_color) {
		const std::string text = value.empty() ? label : label + " " + value;
		const float w = fonts.small.measure(text) + 2 * pad;
		r.rounded_rect(x, py, w, h, theme::radius_selector(), rgb(0x000000));
		const float baseline = py + h / 2 + fonts.small.size() * 0.36f;
		float tx = x + pad;
		tx += r.text(fonts.small, label, tx, baseline, label_color);
		if (!value.empty()) r.text(fonts.small, " " + value, tx, baseline, theme::BASE_CONTENT);
		py += h + S(8);
	};
	if (c.rt_critics >= 0) pill("RT", std::to_string(c.rt_critics) + "%", theme::PRIMARY);
	if (c.rt_audience >= 0) pill("Popcorn", std::to_string(c.rt_audience) + "%", theme::BASE_CONTENT_MUTED);
	if (c.rt_certified) pill("Certified Fresh", "", theme::WARNING);
}

} // namespace

// "IMDb 9.0  2025– · 53 min": rating (source in yellow), year, runtime.
std::string card_meta_line(const Card &c, int runtime_min) {
	std::string line;
	if (c.rating > 0 && !c.rating_source.empty()) {
		char buf[16];
		snprintf(buf, sizeof(buf), "%.1f", c.rating);
		line = c.rating_source + " " + buf;
	}
	std::string rest;
	if (c.year > 0) rest = std::to_string(c.year) + (c.type == "series" ? "\xE2\x80\x93" : "");
	if (runtime_min > 0) {
		if (!rest.empty()) rest += " \xC2\xB7 ";
		rest += std::to_string(runtime_min) + " min";
	}
	if (!rest.empty()) line += (line.empty() ? "" : "  ") + rest;
	return line;
}

// The expanded poster card (Notflix): the focused poster grows wider
// (same height as the poster), white border, backdrop on top, dark panel
// below with nine circular action buttons (Play, info, + My list, watched,
// hide, Trailer, "…" for more, Curtir, Não curtir), the focused action's
// label under its circle, then genres and two lines of synopsis. No trailer
// autoplay: this app has no YouTube trailer player, so the backdrop image
// stands in for the trailer.
void draw_expanded_poster(Renderer &r, Fonts &fonts, const Card &c, float x, float y, float w, float h,
		const ExpandedCard &exp) {
	const float R = theme::radius_field();
	// White border (Notflix): the focus ring in white, not red.
	ui::begin_focus(r, x, y, w, h, R, c.focus, 1.0f, theme::BASE_CONTENT);
	r.rounded_rect(x, y, w, h, R, theme::BASE_200);
	const float art_h = h * 0.52f;
	const Texture &art = images::first(c.images);
	if (art.valid()) {
		r.image_cover(art, x, y, w, art_h);
	} else {
		r.rounded_rect(x, y, w, art_h, R, theme::BASE_300);
	}
	round_artwork(r, c, x, y, w, art_h, theme::BASE_CONTENT); // white border

	const float pad = S(20);
	const float py = y + art_h;
	// Circular action buttons: white Play, the rest dark with a thin light
	// ring (Notflix); Trailer plays the TMDB/YouTube trailer, and the
	// ninth, "…", sits at the far right and opens the details screen.
	// Curtir / Não curtir (v1.4.6) are the 8th/9th buttons: ▲/▼ glyphs —
	// the ▶ triangle already renders in these fonts, while the 👍/👎
	// emoji do not — with their labels under the circle.
	static const char *GLYPHS[9] = { "\xE2\x96\xB6", "i", "+", "\xE2\x9C\x93", "\xC3\x97", "\xE2\x96\xB6",
		"\xE2\x80\xA6", "\xE2\x96\xB2", "\xE2\x96\xBC" };
	static const char *LABELS[9] = { "Play", "Info", "My list", "Watched", "Hide", "Trailer", "More",
		"Curtir", "Não curtir" };
	const float d = S(44), gap = S(8), by = py + S(14);
	for (int i = 0; i < 9; i++) {
		// "…" (6) stays at the far right; Curtir / Não curtir (7/8) sit
		// left-aligned after Trailer, before it.
		const float bx = i == 6 ? x + w - pad - d : x + pad + i * (d + gap);
		if (i == exp.action) {
			r.rounded_rect(bx - S(4), by - S(4), d + S(8), d + S(8), (d + S(8)) / 2, theme::PRIMARY);
		}
		const bool play = i == 0;
		// A set like/dislike shows as a red-filled button.
		const bool active_vote = (i == 7 && exp.liked) || (i == 8 && exp.disliked);
		if (!play && !active_vote) {
			// Thin light ring around the dark button.
			r.rounded_rect(bx - S(2), by - S(2), d + S(4), d + S(4), (d + S(4)) / 2, theme::BASE_CONTENT_MUTED);
		}
		r.rounded_rect(bx, by, d, d, d / 2, play ? theme::BASE_CONTENT : active_vote ? theme::PRIMARY : theme::BASE_300);
		if (i == 1) {
			// Outline-circle "i", like the hero's "More information" button.
			const float id = S(26), ix = bx + (d - id) / 2, iy = by + (d - id) / 2;
			r.rounded_rect(ix, iy, id, id, id / 2, theme::BASE_CONTENT);
			r.rounded_rect(ix + S(2), iy + S(2), id - S(4), id - S(4), (id - S(4)) / 2, theme::BASE_300);
			r.text(fonts.card_title, "i", ix + (id - fonts.card_title.measure("i")) / 2,
					iy + id / 2 + fonts.card_title.size() * 0.36f, theme::BASE_CONTENT);
			continue;
		}
		const std::string g = GLYPHS[i];
		const float gw = fonts.card_title.measure(g);
		r.text(fonts.card_title, g, bx + (d - gw) / 2, by + d / 2 + fonts.card_title.size() * 0.36f,
				play ? theme::BASE_100 : theme::BASE_CONTENT);
	}
	// The focused action's label under its circle ("Play" under the first
	// one, like Notflix), then genres and two lines of synopsis. (No
	// rating/year/runtime line here: Notflix's expanded card doesn't show
	// one — that metadata lives on the details screen.)
	float my = by + d + S(26);
	{
		const int a = std::clamp(exp.action, 0, 8);
		const float bx = a == 6 ? x + w - pad - d : x + pad + a * (d + gap);
		std::string label = LABELS[a];
		if (a == 7 && exp.liked) label = "Curtiu";
		if (a == 8 && exp.disliked) label = "Não curti";
		r.text(fonts.body, label, bx + (d - fonts.body.measure(label)) / 2, my, theme::BASE_CONTENT);
	}
	my += S(30);
	const std::string genres = !exp.genres.empty() ? exp.genres : c.genres;
	if (!genres.empty()) {
		r.text(fonts.body, fonts.body.ellipsize(genres, w - 2 * pad), x + pad, my, theme::BASE_CONTENT_MUTED);
		my += S(26);
	}
	for (const std::string &ln : fonts.body.wrap(c.description, w - 2 * pad, 2)) {
		r.text(fonts.body, ln, x + pad, my, theme::BASE_CONTENT);
		my += S(24);
	}
	ui::end_focus(r, x, y, w, h, R, c.focus);
}

void draw_card(Renderer &r, Fonts &fonts, const Card &c, float x, float y, float w, float h) {
	const float R = theme::radius_field();
	ui::begin_focus(r, x, y, w, h, R, c.focus);
	draw_artwork(r, fonts, c, x, y, w, h, c.images);
	r.vertical_fade(x, y + h * 0.35f, w, h * 0.65f, theme::BASE_100, 0.0f, 0.95f);
	round_artwork(r, c, x, y, w, h, theme::PRIMARY);

	const float pad = S(24);
	float baseline = y + h - S(22);
	if (c.progress > 0) {
		const float bar_h = S(6), bar_y = y + h - S(20) - bar_h;
		ui::progress(r, x + pad, bar_y, w - 2 * pad, bar_h, c.progress);
		baseline = bar_y - S(14);
	}
	if (!c.subtitle.empty()) {
		r.text(fonts.body, fonts.body.ellipsize(c.subtitle, w - 2 * pad), x + pad, baseline, theme::BASE_CONTENT_MUTED);
		baseline -= S(32);
	}
	r.text(fonts.card_title, fonts.card_title.ellipsize(c.title, w - 2 * pad), x + pad, baseline, theme::BASE_CONTENT);
	draw_badge(r, fonts, c, x, y, w);
	draw_rating_pill(r, fonts, c, x + S(10), y + S(10));
	ui::end_focus(r, x, y, w, h, R, c.focus);
}

void draw_poster(Renderer &r, Fonts &fonts, const Card &c, float x, float y, float w, float h, bool white_ring) {
	const float R = theme::radius_field();
	const Color ring = white_ring ? theme::BASE_CONTENT : theme::PRIMARY;
	ui::begin_focus(r, x, y, w, h, R, c.focus, theme::FOCUS_SCALE, ring);
	if (c.service_tile) {
		// "Serviços" tile: a solid brand-colour tile with the service name
		// centred on it (white, up to two lines), no poster artwork.
		r.rounded_rect(x, y, w, h, R, rgb(c.service_color ? c.service_color : 0x2A2A2A));
		const std::vector<std::string> lines = fonts.card_title.wrap(c.title, w - S(24), 2);
		float ty = y + h / 2 - (float)(lines.size() - 1) * S(16) + fonts.card_title.size() * 0.36f;
		for (const std::string &ln : lines) {
			r.text(fonts.card_title, ln, x + (w - fonts.card_title.measure(ln)) / 2, ty, theme::BASE_CONTENT);
			ty += S(32);
		}
	} else {
		// Portrait artwork first; fall back to the landscape images.
		draw_artwork(r, fonts, c, x, y, w, h, c.poster_images.empty() ? c.images : c.poster_images);
	}
	if (c.progress > 0) {
		const float pad = S(14), bar_h = S(6);
		r.vertical_fade(x, y + h * 0.75f, w, h * 0.25f, theme::BASE_100, 0.0f, 0.85f);
		ui::progress(r, x + pad, y + h - pad - bar_h, w - 2 * pad, bar_h, c.progress);
	}
	round_artwork(r, c, x, y, w, h, ring);
	draw_badge(r, fonts, c, x, y, w);
	draw_rating_pill(r, fonts, c, x + S(10), y + S(10));
	// Rotten Tomatoes pills under the rating pill (or at the top when
	// there is no TMDB rating to sit under).
	float rt_y = y + S(10);
	if (c.rating > 0 && !c.rating_source.empty()) rt_y += ui::badge_height(fonts.small) + S(8);
	draw_rt_pills(r, fonts, c, x + S(10), rt_y);
	// The "…" button (top-right corner, only on the focused poster): the
	// only way the expanded more-info panel opens — it never opens on
	// focus alone any more. Press X on the focused poster to open it.
	// Service tiles never show it: X on a tile opens its service page.
	if (c.focus > 0.5f && !c.service_tile) {
		const float d = S(44), bx = x + w - S(12) - d, by = y + S(12);
		r.rounded_rect(bx - S(2), by - S(2), d + S(4), d + S(4), (d + S(4)) / 2, theme::BASE_CONTENT_MUTED);
		r.rounded_rect(bx, by, d, d, d / 2, theme::BASE_300);
		const std::string dots = "\xE2\x80\xA6";
		r.text(fonts.card_title, dots, bx + (d - fonts.card_title.measure(dots)) / 2,
				by + d / 2 + fonts.card_title.size() * 0.36f, theme::BASE_CONTENT);
	}
	ui::end_focus(r, x, y, w, h, R, c.focus);
	// No caption below the poster (Notflix's posters carry no title):
	// the rating pill is the only overlay.
}

void open_details(const Card &c, Fonts &fonts, Navigator &nav, bool auto_play) {
	DetailsScreen::Target t;
	t.meta_id = c.meta_id;
	t.type = c.type;
	t.name = c.title;
	t.poster = c.poster;
	t.release_info = c.release_info;
	t.images = c.images;
	t.description = c.description;
	t.tmdb_id = c.tmdb_id;
	t.auto_play = auto_play;
	nav.push(std::unique_ptr<Screen>(new DetailsScreen(fonts, nav, t)));
}

// --- rows -------------------------------------------------------------------------

bool CardRow::from_board(const BoardRow &b, const std::string &loading, const std::string &error_prefix, CardRow &out) {
	out = CardRow();
	out.title = b.title;
	out.top10 = b.top10;
	if (b.loading) {
		out.status = loading;
	} else if (!b.error.empty()) {
		out.status = error_prefix + b.error;
		out.status_is_error = true;
	} else if (b.items.empty()) {
		return false;
	}
	for (const MetaItem &m : b.items) out.cards.push_back(Card::from_meta(m));
	return true;
}

int next_row_with_cards(const std::vector<CardRow> &rows, int from, int step) {
	for (int i = from + step; i >= 0 && i < (int)rows.size(); i += step) {
		if (!rows[i].cards.empty()) return i;
	}
	return -1;
}

void carry_over(std::vector<CardRow> &rows, const std::vector<CardRow> &old) {
	std::map<std::string, const CardRow *> by_title;
	for (const CardRow &r : old) by_title[r.title] = &r;
	for (CardRow &r : rows) {
		auto it = by_title.find(r.title);
		if (it == by_title.end()) continue;
		const CardRow &o = *it->second;
		r.scroll = o.scroll;
		r.selected = std::min(o.selected, std::max(0, (int)r.cards.size() - 1));
		for (size_t i = 0; i < r.cards.size() && i < o.cards.size(); i++) r.cards[i].focus = o.cards[i].focus;
	}
}

float row_height(const CardRow &row, const CardRowLayout &l) {
	return row.cards.empty() ? l.status_height : l.height;
}

namespace {
// The giant Top 10 number font (Bebas Neue, the condensed face Notflix
// uses for its rank numbers; Inter Bold when the file is missing).
Font &giant_font() {
	static Font f;
	static bool loaded = false;
	if (!loaded) {
		loaded = f.load(platform::asset_path("fonts/BebasNeue-Regular.ttf"), (int)theme::S(300)) ||
				f.load(platform::asset_path("fonts/Inter-Bold.ttf"), (int)theme::S(300));
	} else {
		f.set_size((int)theme::S(300));
	}
	return f;
}

// Width of the number slot in a Top 10 row: the widest rank ("10") plus a gap.
float top10_slot_w() {
	Font &f = giant_font();
	if (f.size() <= 0) return S(150);
	return f.measure("10") + S(24);
}

// Card pitch in a row (a Top 10 row adds the number slot).
float row_pitch(const CardRow &row, const CardRowLayout &l) {
	return l.card_w + l.gap + (row.top10 ? top10_slot_w() : 0);
}

// A giant outlined rank number: white strokes (the digit drawn shifted in
// eight directions), hollow like Notflix's Top 10 numbers. No fill: the
// number is drawn before the poster, so the poster covers the overlap
// either way, and on the black canvas a fill would be invisible.
void draw_top10_number(Renderer &r, Font &font, const std::string &num, float right, float baseline) {
	if (font.size() <= 0) return;
	const float w = font.measure(num);
	const float x = right - w;
	const float o = theme::S(4);
	static const float OFF[8][2] = { { -o, 0 }, { o, 0 }, { 0, -o }, { 0, o }, { -o, -o }, { o, -o }, { -o, o }, { o, o } };
	for (const auto &d : OFF) r.text(font, num, x + d[0], baseline + d[1], theme::BASE_CONTENT);
}
} // namespace

void update_row(CardRow &row, bool focused, const CardRowLayout &l, float view, double dt) {
	for (int i = 0; i < (int)row.cards.size(); i++) {
		row.cards[i].focus = ui::approach(row.cards[i].focus, (focused && i == row.selected) ? 1.0f : 0.0f, dt);
	}
	const float pitch = row_pitch(row, l);
	const float size = l.card_w + (row.top10 ? top10_slot_w() : 0);
	row.scroll = ui::follow(row.scroll, row.selected * pitch, size, view, dt);
}

void draw_row(Renderer &r, Fonts &fonts, const CardRow &row, const CardRowLayout &l, float x, float y, float view,
		const ExpandedCard *expanded) {
	r.text(fonts.row_title, fonts.row_title.ellipsize(row.title, view), x, y + S(34), theme::BASE_CONTENT);
	if (row.cards.empty()) {
		r.text(fonts.body, fonts.body.ellipsize(row.status, view), x, y + S(80),
				row.status_is_error ? theme::ERROR : theme::BASE_CONTENT_MUTED);
		return;
	}
	const float screen_w = 1920, margin = S(40); // the focused card grows past its bounds
	const float pitch = row_pitch(row, l);
	const float slot = row.top10 ? top10_slot_w() : 0;
	Font &giant = giant_font();
	for (int pass = 0; pass < 2; pass++) {
		for (int i = 0; i < (int)row.cards.size(); i++) {
			const float cx = x + i * pitch - row.scroll + slot;
			if (cx > screen_w + margin || cx + l.card_w < -margin) continue; // off screen: don't load its art
			if (row.top10 && pass == 0) {
				// Giant outlined rank left of the poster, its right edge
				// tucked under the poster's left edge.
				const float baseline = y + l.cards_offset + l.card_h * 0.5f + (float)giant.size() * 0.36f;
				draw_top10_number(r, giant, std::to_string(i + 1), cx + S(24), baseline);
			}
			if ((pass == 0) == (row.cards[i].focus > 0.5f)) continue;
			if (row.kind == CardRow::POSTER) {
				if (expanded && row.cards[i].focus > 0.5f) {
					// The Notflix expanded card: ~1.9x wider, same height
					// as the poster, centred on the poster (clamped to the
					// margin).
					const float ew = S(560);
					const float ex = std::max(x - S(10), cx - (ew - l.card_w) / 2);
					draw_expanded_poster(r, fonts, row.cards[i], ex, y + l.cards_offset, ew, l.card_h, *expanded);
				} else {
					draw_poster(r, fonts, row.cards[i], cx, y + l.cards_offset, l.card_w, l.card_h);
				}
			} else {
				draw_card(r, fonts, row.cards[i], cx, y + l.cards_offset, l.card_w, l.card_h);
			}
		}
	}
}
