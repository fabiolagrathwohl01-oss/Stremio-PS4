#include "calendar_screen.h"

#include "../core/stremio.h"
#include "../platform/platform.h"
#include "components.h"
#include "theme.h"

#include <algorithm>
#include <map>

namespace {

using theme::S;

const float W = 1920, H = 1080;
const float MARGIN_X = 120;
float row_w() { return S(1680); }
float row_h() { return S(96); }
float row_gap() { return S(12); }
float list_top() { return S(215); }

// Truncates `text` to one line that fits `max_w` (with an ellipsis).
std::string truncate_line(Font &font, const std::string &text, float max_w) {
	if (font.measure(text) <= max_w) return text;
	std::string out = text;
	while (!out.empty() && font.measure(out + "\xE2\x80\xA6") > max_w) out.pop_back();
	return out + "\xE2\x80\xA6";
}

} // namespace

CalendarScreen::CalendarScreen(Fonts &fonts, Navigator &nav) : fonts_(fonts), nav_(nav) {
	if (!tmdb().has_key()) {
		loading_ = false;
		error_ = "Add your TMDB API key in Settings to see the calendar.";
		return;
	}
	const int gen = ++gen_;
	std::weak_ptr<int> alive = alive_;
	tmdb().fetch_list("tv/airing_today", "", [this, alive, gen](bool ok, const std::vector<TmdbItem> &items, const std::string &error) {
		if (alive.expired() || gen != gen_) return;
		on_list("airing_today", ok, items, error);
	});
	tmdb().fetch_list("tv/on_the_air", "", [this, alive, gen](bool ok, const std::vector<TmdbItem> &items, const std::string &error) {
		if (alive.expired() || gen != gen_) return;
		on_list("on_the_air", ok, items, error);
	});
}

void CalendarScreen::on_list(const std::string &which, bool ok, const std::vector<TmdbItem> &items, const std::string &error) {
	if (which == "airing_today") {
		airing_done_ = true;
		if (ok) airing_ = items;
	} else {
		on_air_done_ = true;
		if (ok) on_air_ = items;
	}
	if (!ok && error_.empty()) error_ = error;
	if (airing_done_ && on_air_done_) {
		loading_ = false;
		rebuild();
	}
}

void CalendarScreen::rebuild() {
	// Merge, dedupe by TMDB id (airing_today wins), sort by air date
	// ascending; titles with no date go last.
	std::map<int, TmdbItem> by_id;
	for (const TmdbItem &item : on_air_) by_id[item.id] = item;
	for (const TmdbItem &item : airing_) by_id[item.id] = item;
	std::vector<TmdbItem> merged;
	for (const auto &kv : by_id) merged.push_back(kv.second);
	std::sort(merged.begin(), merged.end(), [](const TmdbItem &a, const TmdbItem &b) {
		if (a.release_date.empty() != b.release_date.empty()) return !a.release_date.empty();
		return a.release_date < b.release_date;
	});
	std::vector<Row> rows;
	for (const TmdbItem &item : merged) {
		Row row;
		row.id = item.id;
		row.title = item.title;
		row.date = item.release_date;
		row.overview = item.overview;
		row.reminder = stremio().has_reminder("tmdb:" + std::to_string(item.id));
		rows.push_back(row);
	}
	for (size_t i = 0; i < rows.size() && i < rows_.size(); i++) rows[i].focus = rows_[i].focus;
	rows_.swap(rows);
	if (selected_ >= (int)rows_.size()) selected_ = std::max(0, (int)rows_.size() - 1);
}

void CalendarScreen::update(double dt, uint32_t pressed) {
	if (pressed & platform::BUTTON_BACK) {
		nav_.pop();
		return;
	}
	if (!rows_.empty()) {
		if (pressed & platform::BUTTON_UP) selected_ = std::max(0, selected_ - 1);
		if (pressed & platform::BUTTON_DOWN) selected_ = std::min((int)rows_.size() - 1, selected_ + 1);
		if (pressed & platform::BUTTON_ACCEPT) {
			Row &row = rows_[selected_];
			const std::string meta_id = "tmdb:" + std::to_string(row.id);
			stremio().toggle_reminder(meta_id, row.title, row.date);
			row.reminder = stremio().has_reminder(meta_id);
		}
		// Keep the focused row inside the visible window.
		const float view = H - list_top() - S(80);
		scroll_ = ui::follow(scroll_, selected_ * (row_h() + row_gap()), row_h(), view, dt);
	}
	for (int i = 0; i < (int)rows_.size(); i++) {
		rows_[i].focus = ui::approach(rows_[i].focus, i == selected_ ? 1.0f : 0.0f, dt);
	}
}

void CalendarScreen::draw(Renderer &r) {
	r.rect(0, 0, W, S(126), theme::BASE_100);
	ui::top_bar(r, fonts_, 4, stremio().profile_name()); // Calendar active
	r.text(fonts_.page_header, "Calendar", MARGIN_X, S(150), theme::BASE_CONTENT);

	if (loading_) {
		r.text(fonts_.body, "Loading upcoming episodes…", MARGIN_X, list_top(), theme::BASE_CONTENT_MUTED);
		return;
	}
	if (rows_.empty()) {
		const std::string msg = !error_.empty() ? error_ : "No upcoming episodes this week.";
		r.text(fonts_.body, msg, MARGIN_X, list_top(), theme::BASE_CONTENT_MUTED);
		return;
	}
	const float R = theme::radius_field();
	for (int i = 0; i < (int)rows_.size(); i++) {
		const Row &row = rows_[i];
		const float y = list_top() + i * (row_h() + row_gap()) - scroll_;
		if (y + row_h() < list_top() || y > H - S(60)) continue; // off-screen
		ui::begin_focus(r, MARGIN_X, y, row_w(), row_h(), R, row.focus, 1.03f, theme::PRIMARY);
		r.rounded_rect(MARGIN_X, y, row_w(), row_h(), R, theme::BASE_200);
		r.text(fonts_.card_title, row.title, MARGIN_X + S(28), y + S(38), theme::BASE_CONTENT);
		const std::string date = row.date.empty() ? "Date unknown" : row.date;
		const float dw = fonts_.body.measure(date);
		r.text(fonts_.body, date, MARGIN_X + row_w() - S(28) - dw, y + S(38), theme::BASE_CONTENT_MUTED);
		// Reminder state, right-aligned under the date; the overview is
		// truncated so it never runs underneath it.
		const std::string rem = row.reminder ? "\xE2\x9C\x93 Reminder set" : "\xE2\x97\x8B Remind me";
		const float rw = fonts_.small.measure(rem);
		const std::string overview = truncate_line(fonts_.body, row.overview, row_w() - S(56) - rw - S(24));
		r.text(fonts_.body, overview, MARGIN_X + S(28), y + S(72), theme::BASE_CONTENT_MUTED);
		r.text(fonts_.small, rem, MARGIN_X + row_w() - S(28) - rw, y + S(70),
				row.reminder ? theme::PRIMARY : theme::BASE_CONTENT_MUTED);
		ui::end_focus(r, MARGIN_X, y, row_w(), row_h(), R, row.focus);
	}
	ui::hints(r, fonts_.small,
			{ { "\xE2\x86\x91\xE2\x86\x93", "Move" }, { "\xC3\x97", "Remind me" }, { "\xE2\x97\x8B", "Back" } },
			MARGIN_X, H - S(40));
}
