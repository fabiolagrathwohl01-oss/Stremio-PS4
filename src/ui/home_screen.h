// Home screen, Notflix style (v1.4.0): pure black canvas, top bar with
// the red wordmark and the Home / Search / My list / Downloads / Calendar /
// Settings menu plus "What to watch today?" and the profile, a rotating
// hero with the title logo, "Continue watching" (16:9) and then one poster
// row per catalog (Top 10 rows with giant outlined numbers, focused poster
// cards expanding like Notflix). Bottom navigation and D-pad focus as before.
// Focus zones (focus_row_): -3 top menu, -2 hero, -1 tab bar, >= 0 a row.
#pragma once

#include "../core/rotten.h"
#include "../core/tmdb.h"
#include "card.h"
#include "screen.h"
#include "tab_bar.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

class HomeScreen : public Screen {
public:
	HomeScreen(Fonts &fonts, Navigator &nav);
	void update(double dt, uint32_t pressed) override;
	void draw(Renderer &r) override;

private:
	// "Because you watched" / "Escolhido para você" fetch round, shared
	// across its async steps (resolve tt-ids, then fetch
	// recommendations): a rebuild bumps details_gen_, which drops the
	// whole round at any step.
	struct BecauseFetch {
		int gen = 0;
		std::map<int, std::pair<std::string, int>> resolved; // candidate index -> ("movie"/"tv", tmdb id)
		int pending_resolve = 0;
		int pending_recs = 0;
		std::vector<Card> cards;
	};

	void rebuild_rows();
	void fetch_week_row(); // "Esta semana": tv/airing_today, once per rebuild
	void fetch_because_row(); // "Porque você assistiu": recommendations for library titles
	void fetch_rotten_rows(); // "Rotten Tomatoes: Populares" + "Certified Fresh" (RT + TMDB match)
	void fetch_because_recs(const std::shared_ptr<BecauseFetch> &state);
	void fetch_chosen_row(); // "Escolhido para você": recommendations for liked titles
	void fetch_chosen_recs(const std::shared_ptr<BecauseFetch> &state);
	// Insert (or replace, when a row with the same title is already there)
	// an async row after `anchor`; `first_if_no_anchor` puts it first
	// instead of last when the anchor is gone. Keeps the focus on the
	// same row when the insert lands above it.
	void insert_async_row(const CardRow &row, const std::string &anchor, bool first_if_no_anchor);
	void move(int dx, int dy);
	float rows_top() const; // top bar + hero + today's reminders line
	float row_top(int index) const;
	CardRowLayout layout_for(const CardRow &row) const;
	void apply_menu(int index);
	void toggle_card_library(const Card &c);
	void activate_expanded_action();
	void fetch_hero_details();
	void fetch_focused_details();
	std::string ends_at(int runtime_min) const; // "8:25 AM", "" = unknown
	ExpandedCard expanded_info() const;

	// "What to watch today?" modal: pick a title from the loaded rows.
	void open_wtw();
	void pick_wtw();
	void pick_wtw_from(const std::vector<Card> &pool);
	bool wtw_matches(const Card &c) const;
	bool wtw_kids_ok(const Card &c) const;  // KIDS age filter, for every chip
	bool wtw_genre_ok(const Card &c) const; // Animation / Bedtime genre rule

	Fonts &fonts_;
	Navigator &navigator_;
	std::shared_ptr<int> alive_ = std::make_shared<int>(0); // guards async TMDB callbacks
	std::vector<CardRow> rows_;
	tabs::TabBar bar_{ tabs::HOME };
	int focus_row_ = -1; // -3 menu, -2 hero, -1 tab bar, >= 0 index into rows_
	bool user_moved_ = false;
	float content_scroll_ = 0;
	int seen_library_rev_ = -1, seen_board_rev_ = -1, seen_notifications_rev_ = -1, seen_likes_rev_ = -1;

	// Top menu: Home, Search, My list, Downloads, Calendar, Settings,
	// "What to watch today?", profile. 0..5 are menu items, 6 is the
	// What-to-watch button, 7 is the profile.
	int menu_index_ = 0;

	// Hero: up to 6 trending titles, rotating every 8 s, with segmented
	// progress bars. hero_ is heroes_[hero_index_].
	std::vector<Card> heroes_;
	int hero_index_ = 0;
	bool hero_has_ = false;
	double hero_timer_ = 0;
	int hero_button_ = 0; // 0 Play, 1 More information
	float hero_focus_[2] = {};
	// TMDB details (genres / runtime / logo) fetched on demand per title
	// id, shared by the hero and the expanded card.
	std::map<int, TmdbDetails> details_cache_;
	std::map<int, bool> details_pending_;
	int details_gen_ = 0; // bumped on rebuild: stale answers are dropped

	// Expanded poster card: the selected action (0 Play, 1 Info,
	// 2 + My list, 3 Watched, 4 Hide, 5 Trailer, 6 More "…", 7 Curtir,
	// 8 Não curtir) of the focused poster card. The panel opens ONLY
	// when the user presses X on the focused poster (its "…" corner
	// button) — never on focus alone — and closes with O.
	int expanded_action_ = 0;
	bool expanded_open_ = false;

	// Trailer (TMDB/YouTube, resolved fresh on every press): the direct
	// mp4 URL for the current card, "" until resolved.
	bool trailer_loading_ = false;
	std::string trailer_url_, trailer_name_;
	void play_card_trailer(const Card &c);

	// "What to watch today?" modal state.
	bool wtw_open_ = false;
	int wtw_chip_ = 0;   // 0 Surprise me, 1 Under 100 min, 2 Top rated, 3 Unwatched in My List, 4 Animation, 5 Bedtime
	int wtw_zone_ = 0;   // 0 chips, 1 buttons
	int wtw_button_ = 0; // 0 Play now, 1 More info, 2 Another pick
	Card wtw_pick_;
	bool wtw_has_pick_ = false;
	std::string wtw_status_;
	int wtw_tries_ = 0;
	bool wtw_fetching_ = false;

	// Reminders due today (v1.4.5): one thin line above the rows, drawn
	// from the cached text/height refreshed in update().
	std::string reminders_text_;
	float reminders_h_ = 0;

	// Card open delay (v1.4.5): X on a focused poster starts a pending
	// open instead of opening the panel at once; a move or O cancels it.
	bool pending_open_ = false;
	double pending_open_ms_ = 0;
	std::string pending_open_meta_;

#if defined(STREMIO_DEV)
	double fps_time_ = 0;
	int fps_frames_ = 0, fps_ = 0;
#endif
};
