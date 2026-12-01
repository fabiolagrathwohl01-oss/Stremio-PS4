#include "search_screen.h"

#include "../core/stremio.h"
#include "../platform/platform.h"
#include "components.h"
#include "theme.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>

namespace {

using theme::S;

const float W = 1920;
const float MARGIN_X = 120;
// The "Search" / "Explore" headings sit below the top bar.
float heading_baseline() { return S(150); }
float grid_top() { return S(190); }
const int KEY_COLS = 6, KEY_ROWS = 7; // a-z and 0-9, then Space / Delete
float key_gap() { return S(10); }
float keys_top() { return S(215); }
// Smaller at large UI scales, so the keyboard fits above the tab bar.
float key() {
	const float fit = (tabs::content_bottom() - S(50) - keys_top() - (KEY_ROWS - 1) * key_gap()) / KEY_ROWS;
	return std::min(S(64), fit);
}
float kb_w() { return KEY_COLS * key() + (KEY_COLS - 1) * key_gap(); }
// Explore grid: 4 poster columns in the space right of the keyboard.
const int GRID_COLS = 4;
float grid_gap() { return S(22); }
float grid_x() { return MARGIN_X + kb_w() + S(48); }
float grid_w() { return W - MARGIN_X - grid_x(); }
float grid_card_w() { return (grid_w() - (GRID_COLS - 1) * grid_gap()) / GRID_COLS; }
float grid_card_h() { return grid_card_w() * 1.5f; } // posters are 2:3
float grid_pitch() { return grid_card_h() + grid_gap(); }
float grid_view_h() { return tabs::content_bottom() - grid_top(); }
const float SEARCH_DELAY = 0.6f;

std::string lowercased(std::string s) {
	for (char &ch : s) ch = (char)tolower((unsigned char)ch);
	return s;
}

// Mic and phone glyphs (Inter has neither: U+260E / U+1F3A4 are absent),
// drawn from rects inside the dark circles next to the "Search" heading.
// Decorative: there is no voice search or cast target behind them.
void draw_mic(Renderer &r, float cx, float cy) {
	const Color white = theme::BASE_CONTENT;
	r.rounded_rect(cx - S(5), cy - S(16), S(10), S(22), S(5), white); // capsule
	r.rect(cx - S(1.5f), cy + S(8), S(3), S(10), white);             // stem
	r.rect(cx - S(10), cy + S(18), S(20), S(3), white);              // base
}

void draw_phone(Renderer &r, float cx, float cy) {
	const Color white = theme::BASE_CONTENT;
	r.rounded_rect(cx - S(9), cy - S(16), S(18), S(32), S(4), white); // handset body
	r.rounded_rect(cx - S(6), cy - S(11), S(12), S(19), S(2), theme::BASE_200); // screen
}

} // namespace

SearchScreen::SearchScreen(Fonts &fonts, Navigator &nav) : fonts_(fonts), navigator_(nav) {
	build_keys();
	// Come back to the last search (e.g. after opening a result).
	query_ = stremio().search_query();
	rebuild_rows();
}

void SearchScreen::build_keys() {
	const std::string chars = "abcdefghijklmnopqrstuvwxyz0123456789";
	for (int i = 0; i < (int)chars.size(); i++) {
		const std::string c(1, chars[i]);
		keys_.push_back({ c, c, i % KEY_COLS, i / KEY_COLS, 1 });
	}
	const int last = (int)chars.size() / KEY_COLS;
	keys_.push_back({ "Space", " ", 0, last, 3 });
	keys_.push_back({ "Delete", "", 3, last, 3 });
}

int SearchScreen::key_at(int col, int row) const {
	for (int i = 0; i < (int)keys_.size(); i++) {
		const Key &k = keys_[i];
		if (k.row == row && col >= k.col && col < k.col + k.span) return i;
	}
	return -1;
}

void SearchScreen::press_key(const Key &k) {
	if (k.label == "Delete") {
		if (!query_.empty()) query_.pop_back();
	} else if (query_.size() < 60) {
		query_ += k.text;
	}
	cursor_time_ = 0;
	search_delay_ = SEARCH_DELAY;
}

void SearchScreen::move_keyboard(int dx, int dy) {
	const Key &k = keys_[key_];
	if (dx != 0) {
		const int col = dx > 0 ? k.col + k.span : k.col - 1;
		if (col >= KEY_COLS) { // off the right edge: into the results
			if (!cards_.empty()) area_ = RESULTS;
			return;
		}
		const int i = key_at(col, k.row);
		if (i >= 0) key_ = i;
		return;
	}
	const int row = k.row + dy;
	if (row >= KEY_ROWS) {
		area_ = BAR;
		return;
	}
	if (row < 0) return;
	const int i = key_at(k.col, row);
	if (i >= 0) key_ = i;
}

void SearchScreen::move_results(int dx, int dy) {
	const int count = (int)cards_.size();
	if (count == 0) {
		area_ = KEYBOARD;
		return;
	}
	const int row = selected_ / GRID_COLS, last_row = (count - 1) / GRID_COLS;
	if (dx != 0) {
		if (dx < 0 && selected_ % GRID_COLS == 0) {
			area_ = KEYBOARD; // off the left edge: back to the keyboard
			return;
		}
		const int target = selected_ + dx;
		if (target >= 0 && target < count && target / GRID_COLS == row) selected_ = target;
		return;
	}
	if (dy < 0) {
		if (row > 0) selected_ -= GRID_COLS;
		else area_ = KEYBOARD;
	} else if (dy > 0) {
		if (row < last_row) selected_ = std::min(selected_ + GRID_COLS, count - 1);
		else area_ = BAR;
	}
}

void SearchScreen::rebuild_rows() {
	Stremio &s = stremio();
	seen_search_rev_ = s.search_rev;
	seen_board_rev_ = s.board_rev;
	explore_ = query_.empty();
	std::vector<Card> cards;
	// Hidden titles and the KIDS profile (Horror/Terror genres) are
	// filtered out, like on Home.
	auto keep = [&](const Card &c) {
		if (s.is_hidden(c.meta_id)) return false;
		if (s.is_kids_profile()) {
			const std::string g = lowercased(c.genres);
			if (g.find("terror") != std::string::npos || g.find("horror") != std::string::npos) return false;
		}
		return true;
	};
	if (explore_) {
		// Explore: the board's poster rows, flattened into one grid
		// (deduped: a title can appear in several rows).
		std::vector<std::string> seen;
		for (const BoardRow &b : s.board()) {
			CardRow row;
			if (!CardRow::from_board(b, "", "", row)) continue;
			for (const Card &c : row.cards) {
				if (!keep(c)) continue;
				if (std::find(seen.begin(), seen.end(), c.meta_id) != seen.end()) continue;
				seen.push_back(c.meta_id);
				cards.push_back(c);
			}
		}
	} else {
		for (const BoardRow &b : s.search_results()) {
			CardRow row;
			if (!CardRow::from_board(b, "Searching\xE2\x80\xA6", "Couldn't search this catalog: ", row)) continue;
			for (const Card &c : row.cards) {
				if (keep(c)) cards.push_back(c);
			}
		}
	}
	// Keep the selection (by title) across rebuilds.
	const std::string selected_id = selected_ < (int)cards_.size() ? cards_[selected_].meta_id : "";
	std::map<std::string, float> focus;
	for (const Card &c : cards_) focus[c.meta_id] = c.focus;
	cards_.swap(cards);
	selected_ = 0;
	for (size_t i = 0; i < cards_.size(); i++) {
		auto f = focus.find(cards_[i].meta_id);
		if (f != focus.end()) cards_[i].focus = f->second;
		if (cards_[i].meta_id == selected_id) selected_ = (int)i;
	}
}

void SearchScreen::update(double dt, uint32_t pressed) {
	Stremio &s = stremio();
	const bool explore_now = query_.empty();
	if (explore_now != explore_ || (explore_now ? s.board_rev != seen_board_rev_ : s.search_rev != seen_search_rev_)) {
		rebuild_rows();
	}
	if (bar_.handle_shoulders(pressed, fonts_, navigator_)) return;

	if (area_ == BAR) {
		if (bar_.handle_focused(pressed, fonts_, navigator_)) return;
		if (pressed & platform::BUTTON_UP) area_ = KEYBOARD;
	} else if (area_ == KEYBOARD) {
		if (pressed & platform::BUTTON_LEFT) move_keyboard(-1, 0);
		if (pressed & platform::BUTTON_RIGHT) move_keyboard(1, 0);
		if (pressed & platform::BUTTON_UP) move_keyboard(0, -1);
		if (pressed & platform::BUTTON_DOWN) move_keyboard(0, 1);
		if (pressed & platform::BUTTON_ACCEPT) press_key(keys_[key_]);
		// ○ deletes while typing, like a backspace; on an empty query it does nothing.
		if ((pressed & platform::BUTTON_BACK) && !query_.empty()) {
			query_.pop_back();
			search_delay_ = SEARCH_DELAY;
		}
	} else {
		if (pressed & platform::BUTTON_LEFT) move_results(-1, 0);
		if (pressed & platform::BUTTON_RIGHT) move_results(1, 0);
		if (pressed & platform::BUTTON_UP) move_results(0, -1);
		if (pressed & platform::BUTTON_DOWN) move_results(0, 1);
		if (pressed & platform::BUTTON_BACK) area_ = KEYBOARD;
		if ((pressed & platform::BUTTON_ACCEPT) && !cards_.empty()) {
			open_details(cards_[selected_], fonts_, navigator_);
		}
	}

	if (search_delay_ > 0) {
		search_delay_ -= (float)dt;
		if (search_delay_ <= 0 && query_ != stremio().search_query()) stremio().search(query_);
	}
	cursor_time_ += (float)dt;

	for (int i = 0; i < (int)keys_.size(); i++) {
		keys_[i].focus = ui::approach(keys_[i].focus, (area_ == KEYBOARD && i == key_) ? 1.0f : 0.0f, dt);
	}
	for (int i = 0; i < (int)cards_.size(); i++) {
		cards_[i].focus = ui::approach(cards_[i].focus, (area_ == RESULTS && i == selected_) ? 1.0f : 0.0f, dt);
	}
	if (area_ == RESULTS) {
		content_scroll_ = ui::follow(content_scroll_, (selected_ / GRID_COLS) * grid_pitch(), grid_card_h(),
				grid_view_h(), dt);
	}
	bar_.update(dt, area_ == BAR);
}

void SearchScreen::draw(Renderer &r) {
	// Results grid (drawn first: the header band covers the overflow).
	if (cards_.empty()) {
		const bool searching = search_delay_ > 0 || query_ != stremio().search_query();
		std::string hint;
		if (explore_) {
			hint = "Loading titles\xE2\x80\xA6";
		} else if (!query_.empty()) {
			hint = searching ? "" : "No results for \"" + query_ + "\"";
		}
		if (!hint.empty()) {
			r.text(fonts_.body, fonts_.body.ellipsize(hint, grid_w()), grid_x(), grid_top() + S(40),
					theme::BASE_CONTENT_MUTED);
		}
	}
	// The focused card last, so it overlaps its neighbours.
	for (int pass = 0; pass < 2; pass++) {
		for (int i = 0; i < (int)cards_.size(); i++) {
			if ((pass == 0) == (cards_[i].focus > 0.5f)) continue;
			const float x = grid_x() + (i % GRID_COLS) * (grid_card_w() + grid_gap());
			const float y = grid_top() + (i / GRID_COLS) * grid_pitch() - content_scroll_;
			if (y > tabs::content_bottom() || y + grid_card_h() < 0) continue; // off screen: don't load its art
			draw_poster(r, fonts_, cards_[i], x, y, grid_card_w(), grid_card_h());
		}
	}

	// Header band (covers cards scrolled under it): the top bar, the
	// headings and the keyboard.
	r.rect(0, 0, W, grid_top() - S(8), theme::BASE_100);
	ui::top_bar(r, fonts_, 1, stremio().profile_name());

	// The heading is the query: grey "Search" while empty, the typed text
	// (with a cursor) once typing. Mic + phone circles to its right.
	const float qx = MARGIN_X;
	if (query_.empty()) {
		r.text(fonts_.page_header, "Search", qx, heading_baseline(), theme::BASE_CONTENT_MUTED);
	} else {
		const std::string shown = query_.size() > 26 ? "\xE2\x80\xA6" + query_.substr(query_.size() - 25) : query_;
		r.text(fonts_.page_header, shown, qx, heading_baseline(), theme::BASE_CONTENT);
		if (std::fmod(cursor_time_, 1.0f) < 0.6f) {
			r.rect(qx + fonts_.page_header.measure(shown) + S(3), heading_baseline() - S(40), S(3), S(44),
					theme::PRIMARY);
		}
	}
	// Mic + phone circles to its right (only while the heading is the
	// short "Search" placeholder: a long query would run under them).
	if (query_.empty()) {
		const float d = S(58), cy = heading_baseline() - S(20);
		float ix = MARGIN_X + fonts_.page_header.measure("Search") + S(48);
		r.rounded_rect(ix, cy - d / 2, d, d, d / 2, theme::BASE_200);
		draw_mic(r, ix + d / 2, cy);
		ix += d + S(16);
		r.rounded_rect(ix, cy - d / 2, d, d, d / 2, theme::BASE_200);
		draw_phone(r, ix + d / 2, cy);
	}
	r.text(fonts_.row_title, explore_ ? "Explore" : "Results", grid_x(), heading_baseline(), theme::BASE_CONTENT);

	// Keyboard: dark keys with a thin border; the focused key is
	// white-filled with black text, like Notflix's.
	for (const Key &k : keys_) {
		const float x = MARGIN_X + k.col * (key() + key_gap());
		const float ky = keys_top() + k.row * (key() + key_gap());
		const float w = k.span * key() + (k.span - 1) * key_gap();
		const float f = k.focus;
		ui::begin_focus(r, x, ky, w, key(), theme::radius_field(), f, 1.0f, theme::BASE_CONTENT);
		r.rounded_rect(x - S(1.5f), ky - S(1.5f), w + S(3), key() + S(3), theme::radius_field() + S(1.5f),
				theme::BASE_300);
		r.rounded_rect(x, ky, w, key(), theme::radius_field(), f > 0.5f ? theme::BASE_CONTENT : theme::BASE_200);
		Font &font = k.span > 1 ? fonts_.body : fonts_.card_title;
		r.text(font, k.label, x + (w - font.measure(k.label)) / 2, ky + key() / 2 + font.size() * 0.36f,
				f > 0.5f ? theme::BASE_100 : theme::BASE_CONTENT);
		r.pop(); // keys stay bright: the whole keyboard is one control
	}
	const float hint_y = keys_top() + KEY_ROWS * (key() + key_gap()) + S(30);
	ui::hints(r, fonts_.small, { { "\xE2\x97\x8B", "Delete" }, { "\xE2\x96\xB6", "Results" } }, MARGIN_X, hint_y);

	bar_.draw(r, fonts_);
}
