#include "home_screen.h"

#include "../core/stremio.h"
#include "../net/images.h"
#include "../platform/platform.h"
#include "calendar_screen.h"
#include "components.h"
#include "downloads_screen.h"
#include "player_screen.h"
#include "profiles_screen.h"
#include "service_screen.h"
#include "theme.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>

namespace {

using theme::S;

const float W = 1920;
const float MARGIN_X = 120;
const float VIEW_W = W - 2 * MARGIN_X;
// Top bar + hero: rows start below them.
float top_bar_h() { return S(110); }
float hero_h() { return S(620); }
// Hero rotation: one title every 8 s (Notflix's banner cadence).
const double HERO_SECONDS = 8.0;
const char *MENU_LABELS[6] = { "Home", "Search", "My list", "Downloads", "Calendar", "Settings" };

CardRowLayout landscape_layout() { return { S(300), S(194), S(28), S(62), S(300), S(110) }; }
CardRowLayout poster_layout() { return { S(300), S(450), S(28), S(62), S(560), S(110) }; }

// White rounded outline (Notflix's focused menu item / profile): a white
// rounded rect whose inside is painted over in translucent black, so the
// hero backdrop still shows through it.
void outline(Renderer &r, float x, float y, float w, float h) {
	const float t = theme::focus_ring();
	const float rad = theme::radius_selector();
	r.rounded_rect(x - t, y - t, w + 2 * t, h + 2 * t, rad + t, theme::BASE_CONTENT);
	r.rounded_rect(x, y, w, h, rad, theme::BASE_100.with_alpha(0.55f));
}

std::string lowercased(std::string s) {
	for (char &ch : s) ch = (char)tolower((unsigned char)ch);
	return s;
}

} // namespace

// Top bar + hero + today's reminders line: rows start below them.
float HomeScreen::rows_top() const { return top_bar_h() + hero_h() + reminders_h_; }

HomeScreen::HomeScreen(Fonts &fonts, Navigator &nav) : fonts_(fonts), navigator_(nav) {	std::srand((unsigned)platform::unix_time());
	rebuild_rows();
}

CardRowLayout HomeScreen::layout_for(const CardRow &row) const {
	if (row.kind != CardRow::POSTER) return landscape_layout();
	// Card size (Settings): poster rows scale, landscape / Continue
	// Watching rows keep their size.
	CardRowLayout l = poster_layout();
	float f = 1.0f;
	switch (stremio().card_size()) {
		case 0: f = 0.85f; break; // compact
		case 2: f = 1.18f; break; // large
		default: break;          // normal
	}
	l.card_w *= f;
	l.card_h *= f;
	l.gap *= f;
	l.cards_offset *= f;
	l.height *= f;
	return l;
}

// --- data -> rows -----------------------------------------------------------------

void HomeScreen::rebuild_rows() {
	Stremio &s = stremio();
	seen_library_rev_ = s.library_rev;
	seen_board_rev_ = s.board_rev;
	seen_notifications_rev_ = s.notifications_rev;
	seen_likes_rev_ = s.likes_rev;
	const std::string focused_title = focus_row_ >= 0 && focus_row_ < (int)rows_.size() ? rows_[focus_row_].title : "";
	const int keep_zone = focus_row_; // -3 menu, -2 hero, -1 tab bar, >= 0 a row
	// The expanded panel must survive a rebuild when its card is still
	// there: every board row that lands bumps board_rev, which used to
	// close the panel mid-use — the user walked to Trailer, the panel
	// vanished on its own, and X only re-opened it ("nothing happens").
	const bool was_expanded = expanded_open_;
	const int saved_action = expanded_action_;
	const std::string expanded_meta = (expanded_open_ && focus_row_ >= 0 && focus_row_ < (int)rows_.size() &&
			!rows_[focus_row_].cards.empty())
			? rows_[focus_row_].cards[rows_[focus_row_].selected].meta_id
			: "";

	std::vector<CardRow> rows;
	CardRow cw;
	cw.kind = CardRow::LANDSCAPE;
	cw.title = "Continue watching";
	if (!s.library_loaded()) {
		cw.status = "Loading your library\xE2\x80\xA6";
	} else if (!s.library_error().empty()) {
		cw.status = "Couldn't load your library: " + s.library_error();
		cw.status_is_error = true;
	} else {
		for (const LibraryItem *item : s.continue_watching()) {
			Card c;
			c.title = item->name;
			c.subtitle = item->episode_label();
			const int left = item->minutes_left();
			if (left > 0 && item->progress() > 0) {
				c.subtitle += (c.subtitle.empty() ? "" : "  \xC2\xB7  ") + std::to_string(left) + " min left";
			}
			c.progress = item->progress();
			const int n = s.notification_count(item->id);
			if (n > 0) c.badge = n == 1 ? "1 new episode" : std::to_string(n) + " new episodes";
			c.images = item->landscape_images();
			c.meta_id = item->id;
			c.type = item->type;
			c.poster = item->poster;
			cw.cards.push_back(c);
		}
		if (cw.cards.empty()) cw.status = "Nothing to continue yet. Start something in Stremio and it will show up here.";
	}
	rows.push_back(cw);

	// "Serviços" (v1.4.6): one tile per streaming service. The row itself
	// is static, so it never waits on the network; each service's TMDB
	// provider id is resolved at runtime when its page opens. Only with
	// a TMDB key, like the other TMDB rows.
	if (s.tmdb_has_key()) {
		CardRow services;
		services.kind = CardRow::POSTER;
		services.title = "Serviços";
		for (const ServiceDef &def : kServices) {
			Card c;
			c.title = def.name;
			c.meta_id = std::string("service:") + def.slug;
			c.service_tile = true;
			c.service_color = def.color_hex;
			services.cards.push_back(c);
		}
		rows.push_back(services);
	}

	if (!s.addons_error().empty()) {
		CardRow err;
		err.title = "Add-ons";
		err.status = "Couldn't load your add-ons: " + s.addons_error();
		err.status_is_error = true;
		rows.push_back(err);
	}
	for (const BoardRow &b : s.board()) {
		CardRow row;
		if (CardRow::from_board(b, "Loading\xE2\x80\xA6", "Couldn't load this catalog: ", row)) {
			row.kind = CardRow::POSTER;
			rows.push_back(row);
		}
	}

	// No TMDB key: the TMDB rows stay hidden, with a hint where to get them.
	if (!s.tmdb_has_key()) {
		CardRow hint;
		hint.title = "TMDB";
		hint.status = "Add your free TMDB API key in Settings to unlock trending, Top 10 and genre rows.";
		rows.push_back(hint);
	}

	// Hidden titles (expanded card) and the KIDS profile (Horror/Terror
	// genres) are filtered out of every row.
	for (CardRow &row : rows) {
		row.cards.erase(std::remove_if(row.cards.begin(), row.cards.end(), [&](const Card &c) {
			if (s.is_hidden(c.meta_id)) return true;
			if (s.is_kids_profile()) {
				const std::string g = lowercased(c.genres);
				if (g.find("terror") != std::string::npos || g.find("horror") != std::string::npos) return true;
			}
			return false;
		}), row.cards.end());
	}
	rows.erase(std::remove_if(rows.begin(), rows.end(),
			[](const CardRow &row) { return row.cards.empty() && row.status.empty(); }),
			rows.end());

	// Hero: up to 6 trending titles with artwork, rotating like Notflix.
	// Prefer the "Em alta" row, else the first poster row.
	std::vector<Card> heroes;
	for (const CardRow &row : rows) {
		if (row.kind != CardRow::POSTER || row.title != "Em alta") continue;
		for (const Card &c : row.cards) {
			if (!c.images.empty() && heroes.size() < 6) heroes.push_back(c);
		}
		break;
	}
	if (heroes.empty()) {
		for (const CardRow &row : rows) {
			if (row.kind != CardRow::POSTER) continue;
			for (const Card &c : row.cards) {
				if (!c.images.empty() && heroes.size() < 6) heroes.push_back(c);
			}
			if (!heroes.empty()) break;
		}
	}
	bool same_heroes = heroes.size() == heroes_.size();
	if (same_heroes) {
		for (size_t i = 0; i < heroes.size(); i++) {
			if (heroes[i].meta_id != heroes_[i].meta_id) same_heroes = false;
		}
	}
	heroes_.swap(heroes);
	hero_has_ = !heroes_.empty();
	if (!same_heroes) {
		hero_index_ = 0;
		hero_timer_ = 0;
	} else if (hero_index_ >= (int)heroes_.size()) {
		hero_index_ = 0;
	}
	details_gen_++; // stale TMDB detail answers are dropped
	expanded_action_ = 0;
	fetch_hero_details();
	// v1.4.5 rows, fetched once per rebuild (their callbacks drop stale
	// answers with the same details_gen_ guard as the details above).
	fetch_week_row();
	fetch_because_row();
	fetch_rotten_rows(); // v1.4.6: Rotten Tomatoes rows (same guard)
	fetch_chosen_row();

	carry_over(rows, rows_);
	rows_.swap(rows);

	// Restore the focus zone: menu / hero / tab bar stay put; a row follows
	// its title, or the focus goes to the hero (before the user has moved)
	// or the first row with cards.
	focus_row_ = -1;
	if (keep_zone == -3 || keep_zone == -2) {
		focus_row_ = keep_zone;
	} else if (user_moved_) {
		for (int i = 0; i < (int)rows_.size(); i++) {
			if (rows_[i].title == focused_title && !rows_[i].cards.empty()) focus_row_ = i;
		}
		if (focus_row_ < 0 && keep_zone < 0) focus_row_ = -1; // was on the tab bar
	}
	if (focus_row_ < 0 && !user_moved_) {
		focus_row_ = hero_has_ ? -2 : next_row_with_cards(rows_, -1, 1); // -1 (tab bar) if nothing yet
	} else if (focus_row_ < 0 && user_moved_ && keep_zone >= 0) {
		focus_row_ = next_row_with_cards(rows_, -1, 1);
	}
	// Restore the expanded panel when its card survived the rebuild
	// (carry_over kept the row's selection, so the focused card is the
	// same one). It only closes when the card is gone — e.g. hidden.
	if (was_expanded && !expanded_meta.empty() && focus_row_ >= 0 && focus_row_ < (int)rows_.size() &&
			!rows_[focus_row_].cards.empty() &&
			rows_[focus_row_].cards[rows_[focus_row_].selected].meta_id == expanded_meta) {
		expanded_open_ = true;
		expanded_action_ = saved_action;
	} else {
		expanded_open_ = false;
	}
}

// --- layout -------------------------------------------------------------------------

float HomeScreen::row_top(int index) const {
	float y = 0;
	for (int i = 0; i < index; i++) y += row_height(rows_[i], layout_for(rows_[i]));
	return y;
}

// --- TMDB details (hero + expanded card) --------------------------------------------

void HomeScreen::fetch_hero_details() {
	if (!hero_has_) return;
	const Card &h = heroes_[hero_index_];
	if (h.tmdb_id <= 0 || details_cache_.count(h.tmdb_id) || details_pending_[h.tmdb_id]) return;
	details_pending_[h.tmdb_id] = true;
	const int gen = details_gen_, id = h.tmdb_id;
	const std::string type = h.type;
	std::weak_ptr<int> alive = alive_;
	tmdb().fetch_details(type, id, [this, alive, id, gen](bool ok, const TmdbDetails &d, const std::string &) {
		details_pending_[id] = false;
		if (alive.expired() || !ok || gen != details_gen_) return;
		details_cache_[id] = d;
	});
}

void HomeScreen::fetch_focused_details() {
	if (focus_row_ < 0 || focus_row_ >= (int)rows_.size()) return;
	const CardRow &row = rows_[focus_row_];
	if (row.kind != CardRow::POSTER || row.cards.empty()) return;
	const Card &c = row.cards[row.selected];
	if (c.tmdb_id <= 0 || details_cache_.count(c.tmdb_id) || details_pending_[c.tmdb_id]) return;
	details_pending_[c.tmdb_id] = true;
	const int gen = details_gen_, id = c.tmdb_id;
	const std::string type = c.type;
	std::weak_ptr<int> alive = alive_;
	tmdb().fetch_details(type, id, [this, alive, id, gen](bool ok, const TmdbDetails &d, const std::string &) {
		details_pending_[id] = false;
		if (alive.expired() || !ok || gen != details_gen_) return;
		details_cache_[id] = d;
	});
}

// --- v1.4.5 async rows ----------------------------------------------------------

// "Esta semana": series airing today (TMDB tv/airing_today), first 10, as
// a poster row right after Continue Watching (or first when there is
// none). No key or a failed fetch: no row, no error row.
void HomeScreen::fetch_week_row() {
	if (!stremio().tmdb_has_key()) return;
	const int gen = details_gen_;
	std::weak_ptr<int> alive = alive_;
	tmdb().fetch_list("tv/airing_today", "", [this, alive, gen](bool ok, const std::vector<TmdbItem> &items,
			const std::string &) {
		if (alive.expired() || !ok || gen != details_gen_) return;
		CardRow row;
		row.kind = CardRow::POSTER;
		row.title = "Esta semana";
		for (const TmdbItem &it : items) {
			if (row.cards.size() >= 10) break;
			TmdbItem item = it;
			if (item.type.empty()) item.type = "series";
			Card c = Card::from_meta(tmdb().to_meta(item));
			if (stremio().is_hidden(c.meta_id)) continue;
			if (stremio().is_kids_profile()) {
				const std::string g = lowercased(c.genres);
				if (g.find("terror") != std::string::npos || g.find("horror") != std::string::npos) continue;
			}
			row.cards.push_back(c);
		}
		if (row.cards.empty()) return;
		insert_async_row(row, "Continue watching", true);
	});
}

// "Porque você assistiu": recommendations for up to 3 library titles that
// have a TMDB id (direct "tmdb:<id>", else resolved from the tt-id), up to
// 6 per title, merged and deduped. Nothing resolves: no row.
void HomeScreen::fetch_because_row() {
	if (!stremio().tmdb_has_key()) return;
	// Candidates: watched library titles first, then the rest, newest first.
	std::vector<const LibraryItem *> cands;
	const std::vector<const LibraryItem *> all = stremio().library("", Stremio::LibrarySort::LAST_WATCHED);
	for (const LibraryItem *it : all) {
		if (stremio().is_watched(it->id)) cands.push_back(it);
	}
	for (const LibraryItem *it : all) {
		if (!stremio().is_watched(it->id)) cands.push_back(it);
	}
	if (cands.empty()) return;
	const int gen = details_gen_;
	auto state = std::make_shared<BecauseFetch>();
	state->gen = gen;
	std::weak_ptr<int> alive = alive_;
	// First pass: direct TMDB ids, and count the tt-ids to resolve — the
	// count is set before any fetch fires, so a synchronous answer can't
	// start the recommendations with only part of the round resolved.
	const size_t try_n = std::min<size_t>(cands.size(), 6);
	for (size_t i = 0; i < try_n; i++) {
		const LibraryItem *item = cands[i];
		const std::string norm_type = item->type == "tv" ? "series" : item->type;
		const std::string tmdb_type = norm_type == "series" ? "tv" : "movie";
		if (item->id.rfind("tmdb:", 0) == 0) {
			const int tmdb_id = atoi(item->id.c_str() + 5);
			if (tmdb_id > 0) state->resolved[(int)i] = { tmdb_type, tmdb_id };
		} else if (item->id.rfind("tt", 0) == 0) {
			state->pending_resolve++;
		}
	}
	// Second pass: resolve the tt-ids.
	for (size_t i = 0; i < try_n; i++) {
		const LibraryItem *item = cands[i];
		if (item->id.rfind("tmdb:", 0) == 0 || item->id.rfind("tt", 0) != 0) continue;
		const std::string norm_type = item->type == "tv" ? "series" : item->type;
		const std::string tmdb_type = norm_type == "series" ? "tv" : "movie";
		const std::string imdb = item->id;
		tmdb().fetch_tmdb_id(norm_type, imdb, [this, alive, state, i, tmdb_type](bool ok, int tmdb_id,
				const std::string &) {
			if (alive.expired() || state->gen != details_gen_) return;
			if (ok && tmdb_id > 0) state->resolved[(int)i] = { tmdb_type, tmdb_id };
			if (--state->pending_resolve == 0) fetch_because_recs(state);
		});
	}
	if (state->pending_resolve == 0) fetch_because_recs(state);
}

void HomeScreen::fetch_because_recs(const std::shared_ptr<BecauseFetch> &state) {
	if (state->gen != details_gen_) return;
	// First 3 resolved titles, in library order.
	std::vector<std::pair<std::string, int>> targets;
	for (const auto &kv : state->resolved) {
		if (targets.size() >= 3) break;
		targets.push_back(kv.second);
	}
	if (targets.empty()) return; // nothing resolved: no row
	std::weak_ptr<int> alive = alive_;
	state->pending_recs = (int)targets.size();
	for (const auto &t : targets) {
		const std::string path = t.first + "/" + std::to_string(t.second) + "/recommendations";
		tmdb().fetch_list(path, "", [this, alive, state, t](bool ok, const std::vector<TmdbItem> &items,
				const std::string &) {
			if (alive.expired() || state->gen != details_gen_) return;
			if (ok) {
				int added = 0;
				for (const TmdbItem &it : items) {
					if (added >= 6) break;
					TmdbItem item = it;
					if (item.type.empty()) item.type = t.first == "tv" ? "series" : "movie";
					Card c = Card::from_meta(tmdb().to_meta(item));
					if (stremio().is_hidden(c.meta_id)) continue;
					if (stremio().is_kids_profile()) {
						const std::string g = lowercased(c.genres);
						if (g.find("terror") != std::string::npos || g.find("horror") != std::string::npos) continue;
					}
					bool dup = false;
					for (const Card &d : state->cards) {
						if (d.meta_id == c.meta_id) {
							dup = true;
							break;
						}
					}
					if (dup) continue;
					state->cards.push_back(c);
					added++;
				}
			}
			if (--state->pending_recs > 0) return;
			if (state->cards.empty()) return;
			CardRow row;
			row.kind = CardRow::POSTER;
			row.title = "Porque você assistiu";
			row.cards = state->cards;
			insert_async_row(row, "Esta semana", false);
		});
	}
}

// "Escolhido para você": TMDB recommendations for the titles the user
// liked with the expanded card's Curtir button (up to 6 liked titles,
// first 3 resolved, up to 6 recommendations each, merged and deduped).
// The recommendations are TMDB's own genre/similarity picks for those
// titles — no invented picks. Disliked and hidden titles are excluded,
// as are the liked titles themselves. No liked titles (or nothing
// resolves): no row, no placeholder.
void HomeScreen::fetch_chosen_row() {
	if (!stremio().tmdb_has_key()) return;
	const std::vector<std::pair<std::string, std::string>> liked = stremio().liked_titles();
	if (liked.empty()) return;
	const int gen = details_gen_;
	auto state = std::make_shared<BecauseFetch>();
	state->gen = gen;
	std::weak_ptr<int> alive = alive_;
	// First pass: direct TMDB ids, and count the tt-ids to resolve — the
	// count is set before any fetch fires, so a synchronous answer can't
	// start the recommendations with only part of the round resolved.
	const size_t try_n = std::min<size_t>(liked.size(), 6);
	for (size_t i = 0; i < try_n; i++) {
		const std::string &id = liked[i].first;
		const std::string norm_type = liked[i].second == "tv" ? "series" : liked[i].second;
		const std::string tmdb_type = norm_type == "series" ? "tv" : "movie";
		if (id.rfind("tmdb:", 0) == 0) {
			const int tmdb_id = atoi(id.c_str() + 5);
			if (tmdb_id > 0) state->resolved[(int)i] = { tmdb_type, tmdb_id };
		} else if (id.rfind("tt", 0) == 0) {
			state->pending_resolve++;
		}
	}
	// Second pass: resolve the tt-ids.
	for (size_t i = 0; i < try_n; i++) {
		const std::string &id = liked[i].first;
		if (id.rfind("tmdb:", 0) == 0 || id.rfind("tt", 0) != 0) continue;
		const std::string norm_type = liked[i].second == "tv" ? "series" : liked[i].second;
		const std::string tmdb_type = norm_type == "series" ? "tv" : "movie";
		tmdb().fetch_tmdb_id(norm_type, id, [this, alive, state, i, tmdb_type](bool ok, int tmdb_id,
				const std::string &) {
			if (alive.expired() || state->gen != details_gen_) return;
			if (ok && tmdb_id > 0) state->resolved[(int)i] = { tmdb_type, tmdb_id };
			if (--state->pending_resolve == 0) fetch_chosen_recs(state);
		});
	}
	if (state->pending_resolve == 0) fetch_chosen_recs(state);
}

void HomeScreen::fetch_chosen_recs(const std::shared_ptr<BecauseFetch> &state) {
	if (state->gen != details_gen_) return;
	// First 3 resolved liked titles, in liked order.
	std::vector<std::pair<std::string, int>> targets;
	for (const auto &kv : state->resolved) {
		if (targets.size() >= 3) break;
		targets.push_back(kv.second);
	}
	if (targets.empty()) return; // nothing resolved: no row
	std::weak_ptr<int> alive = alive_;
	state->pending_recs = (int)targets.size();
	for (const auto &t : targets) {
		const std::string path = t.first + "/" + std::to_string(t.second) + "/recommendations";
		tmdb().fetch_list(path, "", [this, alive, state, t](bool ok, const std::vector<TmdbItem> &items,
				const std::string &) {
			if (alive.expired() || state->gen != details_gen_) return;
			if (ok) {
				int added = 0;
				for (const TmdbItem &it : items) {
					if (added >= 6) break;
					TmdbItem item = it;
					if (item.type.empty()) item.type = t.first == "tv" ? "series" : "movie";
					Card c = Card::from_meta(tmdb().to_meta(item));
					if (stremio().is_hidden(c.meta_id)) continue;
					if (stremio().is_disliked(c.meta_id)) continue;
					if (stremio().is_liked(c.meta_id)) continue; // the liked title itself
					if (stremio().is_kids_profile()) {
						const std::string g = lowercased(c.genres);
						if (g.find("terror") != std::string::npos || g.find("horror") != std::string::npos) continue;
					}
					bool dup = false;
					for (const Card &d : state->cards) {
						if (d.meta_id == c.meta_id) {
							dup = true;
							break;
						}
					}
					if (dup) continue;
					state->cards.push_back(c);
					added++;
				}
			}
			if (--state->pending_recs > 0) return;
			if (state->cards.empty()) return;
			CardRow row;
			row.kind = CardRow::POSTER;
			row.title = "Escolhido para você";
			row.cards = state->cards;
			insert_async_row(row, "Porque você assistiu", false);
		});
	}
}

// "Rotten Tomatoes: Populares" + "Certified Fresh" (v1.4.6): the RT
// browse lists matched to TMDB titles, so the posters open exactly
// like the other TMDB rows. The scores ride on the cards (rt_critics /
// rt_audience / rt_certified) and are drawn as pills on the posters; a
// title the RT response scored nothing for shows no pill. No TMDB key
// or a failed fetch: no rows, no error row.
void HomeScreen::fetch_rotten_rows() {
	if (!stremio().tmdb_has_key()) return;
	const int gen = details_gen_;
	std::weak_ptr<int> alive = alive_;
	rotten().fetch_rows([this, alive, gen](bool ok, const std::vector<RottenTitle> &popular,
			const std::vector<RottenTitle> &certified, const std::string &) {
		if (alive.expired() || !ok || gen != details_gen_) return;
		auto build = [this](const std::vector<RottenTitle> &titles) {
			CardRow row;
			row.kind = CardRow::POSTER;
			for (const RottenTitle &t : titles) {
				Card c = Card::from_meta(tmdb().to_meta(t.tmdb));
				c.rt_critics = t.scores.critics;
				c.rt_audience = t.scores.audience;
				c.rt_certified = t.scores.certified;
				if (stremio().is_hidden(c.meta_id)) continue;
				if (stremio().is_kids_profile()) {
					const std::string g = lowercased(c.genres);
					if (g.find("terror") != std::string::npos || g.find("horror") != std::string::npos) continue;
				}
				row.cards.push_back(c);
			}
			return row;
		};
		CardRow pop = build(popular);
		if (!pop.cards.empty()) {
			pop.title = "Rotten Tomatoes: Populares";
			insert_async_row(pop, "Porque você assistiu", false);
		}
		CardRow cf = build(certified);
		if (!cf.cards.empty()) {
			cf.title = "Certified Fresh";
			insert_async_row(cf, "Rotten Tomatoes: Populares", false);
		}
	});
}

void HomeScreen::insert_async_row(const CardRow &row, const std::string &anchor, bool first_if_no_anchor) {
	for (size_t i = 0; i < rows_.size(); i++) {
		if (rows_[i].title == row.title) {
			// A fresh answer for a row that is already there: swap the
			// cards in place, keeping its selection and scroll.
			const int sel = rows_[i].selected;
			const float sc = rows_[i].scroll;
			rows_[i] = row;
			rows_[i].selected = std::min(sel, std::max(0, (int)rows_[i].cards.size() - 1));
			rows_[i].scroll = sc;
			return;
		}
	}
	int at = -1;
	for (size_t i = 0; i < rows_.size(); i++) {
		if (rows_[i].title == anchor) {
			at = (int)i + 1;
			break;
		}
	}
	if (at < 0) at = first_if_no_anchor ? 0 : (int)rows_.size();
	rows_.insert(rows_.begin() + at, row);
	if (focus_row_ >= at) focus_row_++; // the focus stays on the same row
}

// "8:25 AM": now + runtime, in local time. "" when the runtime is unknown.
std::string HomeScreen::ends_at(int runtime_min) const {
	if (runtime_min <= 0) return "";
	const std::time_t end = (std::time_t)platform::unix_time() + runtime_min * 60;
	const std::tm *tp = std::localtime(&end);
	if (!tp) return "";
	char buf[32];
	std::strftime(buf, sizeof(buf), "%I:%M %p", tp);
	std::string s = buf;
	if (!s.empty() && s[0] == '0') s.erase(0, 1);
	return s;
}

ExpandedCard HomeScreen::expanded_info() const {
	ExpandedCard e;
	e.action = expanded_action_;
	const Card &c = rows_[focus_row_].cards[rows_[focus_row_].selected];
	e.watched = stremio().is_watched(c.meta_id);
	e.in_library = stremio().in_library(c.meta_id);
	e.liked = stremio().is_liked(c.meta_id);
	e.disliked = stremio().is_disliked(c.meta_id);
	const auto it = details_cache_.find(c.tmdb_id);
	if (it != details_cache_.end()) {
		e.genres = it->second.genres;
		e.runtime_min = it->second.runtime_min;
	}
	e.ends_at = ends_at(e.runtime_min >= 0 ? e.runtime_min : c.runtime_min);
	return e;
}

// --- input --------------------------------------------------------------------------

void HomeScreen::apply_menu(int index) {
	menu_index_ = index;
	switch (index) {
		case 0: break; // Home: already here
		case 1: tabs::open(tabs::SEARCH, fonts_, navigator_); break;
		case 2: tabs::open(tabs::LIBRARY, fonts_, navigator_); break;
		case 3: // Downloads
			navigator_.push(std::unique_ptr<Screen>(new DownloadsScreen(fonts_, navigator_)));
			break;
		case 4: // Calendar
			navigator_.push(std::unique_ptr<Screen>(new CalendarScreen(fonts_, navigator_)));
			break;
		case 5: tabs::open(tabs::SETTINGS, fonts_, navigator_); break;
		case 6: open_wtw(); break;
		case 7: navigator_.push(std::unique_ptr<Screen>(new ProfilesScreen(fonts_, navigator_))); break;
		default: break;
	}
}

void HomeScreen::toggle_card_library(const Card &c) {
	Stremio &s = stremio();
	if (s.in_library(c.meta_id)) {
		s.remove_from_library(c.meta_id);
		bar_.show_toast("Removed from your library");
		return;
	}
	MetaItem meta;
	meta.id = c.meta_id;
	meta.type = c.type;
	meta.name = c.title;
	meta.poster = c.poster;
	s.add_to_library(meta);
	bar_.show_toast("Added to your library");
}

void HomeScreen::activate_expanded_action() {
	if (focus_row_ < 0 || focus_row_ >= (int)rows_.size()) return;
	const CardRow &row = rows_[focus_row_];
	if (row.cards.empty()) return;
	const Card c = row.cards[row.selected]; // copy: Hide rebuilds the rows
	Stremio &s = stremio();
	switch (expanded_action_) {
		case 0: open_details(c, fonts_, navigator_, true); break; // Play
		case 1: open_details(c, fonts_, navigator_); break;       // Info
		case 2: toggle_card_library(c); break;                    // + My list
		case 3: {                                                 // Watched
			s.toggle_watched(c.meta_id);
			bar_.show_toast(s.is_watched(c.meta_id) ? "Marked as watched" : "Marked as unwatched");
			break;
		}
		case 4: // Hide: the title leaves the rows until the app data is cleared
			s.hide_title(c.meta_id);
			bar_.show_toast("Hidden");
			rebuild_rows();
			break;
		case 5: play_card_trailer(c); break; // Trailer (TMDB/YouTube)
		case 6: open_details(c, fonts_, navigator_); break; // "…" More
		case 7: { // Curtir: toggles the like (clears a dislike); the
			// "Escolhido para você" row appears on the next rebuild
			// (likes_rev), with the panel kept open on this card.
			s.toggle_like(c.meta_id, c.type);
			bar_.show_toast(s.is_liked(c.meta_id) ? "Curtido" : "Curtida removida");
			break;
		}
		case 8: { // Não curtir: toggles the dislike (clears a like);
			// disliked titles never appear in "Escolhido para você".
			s.toggle_dislike(c.meta_id, c.type);
			bar_.show_toast(s.is_disliked(c.meta_id) ? "Não curti" : "Avaliação removida");
			break;
		}
		default: break;
	}
}

// Trailer for the card: TMDB /videos -> YouTube key -> direct mp4 URL,
// played by the existing player. Resolved fresh on every press (the URL
// is short-lived). meta_id/video_id stay empty and has_meta false, so the
// trailer never touches the feature's saved position or library state.
void HomeScreen::play_card_trailer(const Card &c) {
	if (trailer_loading_) {
		bar_.show_toast("Loading trailer…");
		return;
	}
	if (c.tmdb_id <= 0) {
		// Cinemeta title (tt-id only): the trailer needs a TMDB id, so
		// resolve it from the IMDb id first — without this the button
		// could never work on any title opened from a Cinemeta row.
		if (c.meta_id.rfind("tt", 0) != 0) {
			bar_.show_toast("No trailer for this title");
			return;
		}
		if (!stremio().tmdb_has_key()) {
			bar_.show_toast("Add a TMDB key in Settings to watch trailers");
			return;
		}
		trailer_loading_ = true;
		bar_.show_toast("Loading trailer…");
		const std::string type = c.type, imdb = c.meta_id;
		std::weak_ptr<int> alive = alive_;
		tmdb().fetch_tmdb_id(type, imdb, [this, alive, c](bool ok, int id, const std::string &error) {
			trailer_loading_ = false;
			if (alive.expired()) return;
			if (!ok) {
				bar_.show_toast("Trailer: " + error);
				return;
			}
			if (id <= 0) {
				bar_.show_toast("No trailer for this title");
				return;
			}
			Card resolved = c;
			resolved.tmdb_id = id;
			play_card_trailer(resolved);
		});
		return;
	}
	if (!stremio().tmdb_has_key()) {
		bar_.show_toast("Add a TMDB key in Settings to watch trailers");
		return;
	}
	trailer_loading_ = true;
	bar_.show_toast("Loading trailer…");
	const int id = c.tmdb_id;
	const std::string type = c.type, title = c.title;
	std::weak_ptr<int> alive = alive_;
	tmdb().fetch_trailer(type, id, [this, alive, type, title](bool ok, const std::string &url, const std::string &name,
			const std::string &error) {
		trailer_loading_ = false;
		if (alive.expired()) return;
		if (!ok) {
			bar_.show_toast("Trailer: " + error);
			return;
		}
		StreamItem stream;
		stream.source = StreamItem::URL;
		stream.url = url;
		stream.name = name.empty() ? title + " — Trailer" : name;
		stream.addon_name = "YouTube";
		PlayerScreen::Args args;
		args.stream = stream;
		args.type = type;
		args.title = title;
		navigator_.push(std::unique_ptr<Screen>(new PlayerScreen(fonts_, navigator_, args)));
	});
}

void HomeScreen::move(int dx, int dy) {
	pending_open_ = false; // moving focus cancels a pending card open
	if (focus_row_ == -3) { // top menu: 8 items (6 menu + What to watch + profile)
		if (dx != 0) {
			menu_index_ = (menu_index_ + dx + 8) % 8;
			return;
		}
		if (dy > 0) focus_row_ = hero_has_ ? -2 : next_row_with_cards(rows_, -1, 1);
		return;
	}
	if (focus_row_ == -2) { // hero
		if (dx != 0) {
			hero_button_ = (hero_button_ + dx + 2) % 2;
			return;
		}
		if (dy < 0) {
			focus_row_ = -3;
			return;
		}
		if (dy > 0) focus_row_ = next_row_with_cards(rows_, -1, 1);
		return;
	}
	if (focus_row_ < 0) { // tab bar (left/right handled by the bar)
		if (dy < 0) {
			const int last = next_row_with_cards(rows_, (int)rows_.size(), -1);
			if (last >= 0) focus_row_ = last;
		}
		return;
	}
	CardRow &row = rows_[focus_row_];
	if (dx != 0) {
		if (expanded_open_) {
			// The panel owns Left/Right: walk its nine action buttons,
			// clamped at the ends (never changes cards while open).
			expanded_action_ = std::clamp(expanded_action_ + dx, 0, 8);
			return;
		}
		row.selected = std::clamp(row.selected + dx, 0, (int)row.cards.size() - 1);
		expanded_action_ = 0;
		fetch_focused_details();
		return;
	}
	if (expanded_open_) return; // Up/Down don't move rows while the panel is open
	expanded_action_ = 0;
	if (dy < 0) {
		// Up from the first row: the hero, then the top menu.
		const int target = next_row_with_cards(rows_, focus_row_, dy);
		focus_row_ = target >= 0 ? target : (hero_has_ ? -2 : -3);
		return;
	}
	// Each row keeps its own position (like Stremio): moving up/down doesn't
	// carry the column over.
	const int target = next_row_with_cards(rows_, focus_row_, dy);
	if (target >= 0) {
		focus_row_ = target;
	} else if (dy > 0) {
		focus_row_ = -1; // down from the last row: nav bar
	}
	if (dy != 0) fetch_focused_details();
}

// --- "What to watch today?" ---------------------------------------------------------

void HomeScreen::open_wtw() {
	wtw_open_ = true;
	wtw_chip_ = 0;
	wtw_zone_ = 0;
	wtw_button_ = 0;
	wtw_tries_ = 0;
	wtw_fetching_ = false;
	pick_wtw();
}

// KIDS profile: only age-appropriate titles, for every chip. Horror /
// Terror is always excluded; with the age limit at 7 or under, action,
// crime and suspense/thriller go too. Genre strings are pt-BR ("Ação")
// or English ("Action") depending on the row, so both are checked.
bool HomeScreen::wtw_kids_ok(const Card &c) const {
	if (!stremio().is_kids_profile()) return true;
	const std::string g = lowercased(c.genres);
	if (g.find("terror") != std::string::npos || g.find("horror") != std::string::npos) return false;
	if (stremio().kids_age_limit() <= 7) {
		if (g.find("a\xC3\xA7\xC3\xA3o") != std::string::npos || // "ação"
				g.find("action") != std::string::npos || g.find("crime") != std::string::npos ||
				g.find("suspense") != std::string::npos || g.find("thriller") != std::string::npos) return false;
	}
	return true;
}

// Animation (chip 4): genres containing "Anima" ("Animação" /
// "Animation"). Bedtime (chip 5): the same, or family / comedy.
bool HomeScreen::wtw_genre_ok(const Card &c) const {
	if (wtw_chip_ != 4 && wtw_chip_ != 5) return true;
	const std::string g = lowercased(c.genres);
	if (g.find("anima") != std::string::npos) return true;
	if (wtw_chip_ == 5) {
		if (g.find("fam\xC3\xADlia") != std::string::npos || // "família"
				g.find("familia") != std::string::npos || g.find("family") != std::string::npos ||
				g.find("com\xC3\xA9" "dia") != std::string::npos || // "comédia"
				g.find("comedia") != std::string::npos || g.find("comedy") != std::string::npos) return true;
	}
	return false;
}

bool HomeScreen::wtw_matches(const Card &c) const {
	if (!wtw_kids_ok(c) || !wtw_genre_ok(c)) return false;
	if (wtw_chip_ == 1) return c.runtime_min < 0 || c.runtime_min < 100;
	if (wtw_chip_ == 5) return c.runtime_min < 0 || c.runtime_min <= 100; // bedtime: <= 100 min
	return true;
}

void HomeScreen::pick_wtw() {
	wtw_has_pick_ = false;
	wtw_status_.clear();
	wtw_fetching_ = false;
	std::vector<Card> pool;
	if (wtw_chip_ == 3) { // Unwatched in My List
		for (const LibraryItem *item : stremio().library("", Stremio::LibrarySort::LAST_WATCHED)) {
			if (stremio().is_watched(item->id)) continue;
			Card c;
			c.title = item->name;
			c.meta_id = item->id;
			c.type = item->type;
			c.poster = item->poster;
			c.poster_images = item->poster_images();
			c.images = item->landscape_images();
			pool.push_back(c);
		}
		if (pool.empty()) {
			wtw_status_ = "Nothing unwatched in your list yet.";
			return;
		}
		pick_wtw_from(pool);
		return;
	}
	for (const CardRow &row : rows_) {
		if (row.title != "Em alta" && row.title != "Populares" && row.title != "Bem avaliados") continue;
		for (const Card &c : row.cards) pool.push_back(c);
	}
	if (pool.empty()) {
		wtw_status_ = "Loading titles\xE2\x80\xA6";
		return;
	}
	if (wtw_chip_ == 2) { // Top rated (7.5+)
		std::vector<Card> rated;
		for (const Card &c : pool) {
			if (c.rating >= 7.5) rated.push_back(c);
		}
		if (rated.empty()) {
			wtw_status_ = "No title rated 7.5+ in the loaded rows yet.";
			return;
		}
		pool.swap(rated);
	}
	if (wtw_chip_ == 4 || wtw_chip_ == 5) { // Animation / Bedtime: genre (+ KIDS) pre-filter
		std::vector<Card> genre_pool;
		for (const Card &c : pool) {
			if (wtw_kids_ok(c) && wtw_genre_ok(c)) genre_pool.push_back(c);
		}
		if (genre_pool.empty()) {
			wtw_status_ = wtw_chip_ == 4 ? "No animation titles in the loaded rows yet."
					: "No family titles in the loaded rows yet.";
			return;
		}
		pool.swap(genre_pool);
	}
	pick_wtw_from(pool);
}

void HomeScreen::pick_wtw_from(const std::vector<Card> &pool) {
	if (pool.empty()) return;
	for (int t = 0; t < 6; t++) {
		const Card &c = pool[rand() % pool.size()];
		if (!wtw_matches(c)) continue;
		wtw_pick_ = c;
		wtw_has_pick_ = true;
		break;
	}
	if (!wtw_has_pick_) {
		wtw_status_ = wtw_chip_ == 4 ? "No animation title found in the loaded rows."
				: "No title under 100 min found in the loaded rows.";
		return;
	}
	// "Under 100 min" / Bedtime with an unknown runtime: fetch the TMDB
	// details and re-pick if the title turns out too long (up to 5 tries).
	if ((wtw_chip_ == 1 || wtw_chip_ == 5) && wtw_pick_.runtime_min < 0 && wtw_pick_.tmdb_id > 0) {
		wtw_fetching_ = true;
		const int gen = details_gen_, id = wtw_pick_.tmdb_id;
		const std::string type = wtw_pick_.type;
		std::weak_ptr<int> alive = alive_;
		tmdb().fetch_details(type, id, [this, alive, id, gen](bool ok, const TmdbDetails &d, const std::string &) {
			wtw_fetching_ = false;
			if (alive.expired() || !ok || gen != details_gen_ || !wtw_open_ || (wtw_chip_ != 1 && wtw_chip_ != 5)) return;
			details_cache_[id] = d;
			if (wtw_pick_.tmdb_id != id) return;
			wtw_pick_.runtime_min = d.runtime_min;
			wtw_pick_.genres = d.genres;
			const bool too_long = wtw_chip_ == 1 ? d.runtime_min >= 100 : d.runtime_min > 100;
			if (too_long && wtw_tries_ < 5) {
				wtw_tries_++;
				pick_wtw();
			}
		});
	}
}

// --- update -------------------------------------------------------------------------

void HomeScreen::update(double dt, uint32_t pressed) {
	Stremio &s = stremio();
	if (s.library_rev != seen_library_rev_ || s.board_rev != seen_board_rev_ || s.notifications_rev != seen_notifications_rev_ ||
			s.likes_rev != seen_likes_rev_) {
		rebuild_rows();
	}

	// Reminders due today: one thin line above the rows (display only).
	{
		std::string line;
		for (const Reminder &rem : s.reminders_today()) {
			if (!line.empty()) line += ", ";
			line += rem.title;
		}
		reminders_text_ = line.empty() ? "" : "Lembrete: " + line;
		reminders_h_ = line.empty() ? 0 : S(44);
	}

	if (wtw_open_) { // the modal owns all input while it is open
		if (pressed & platform::BUTTON_BACK) {
			wtw_open_ = false;
			return;
		}
		if (pressed & platform::BUTTON_LEFT) {
			if (wtw_zone_ == 0) {
				wtw_chip_ = (wtw_chip_ + 5) % 6;
				wtw_tries_ = 0;
				pick_wtw();
			} else {
				wtw_button_ = std::max(0, wtw_button_ - 1);
			}
		}
		if (pressed & platform::BUTTON_RIGHT) {
			if (wtw_zone_ == 0) {
				wtw_chip_ = (wtw_chip_ + 1) % 6;
				wtw_tries_ = 0;
				pick_wtw();
			} else {
				wtw_button_ = std::min(2, wtw_button_ + 1);
			}
		}
		if (pressed & platform::BUTTON_UP) wtw_zone_ = 0;
		if (pressed & platform::BUTTON_DOWN) wtw_zone_ = 1;
		if (pressed & platform::BUTTON_ACCEPT) {
			if (wtw_zone_ == 0) {
				wtw_tries_ = 0;
				pick_wtw();
			} else if (wtw_has_pick_) {
				const Card pick = wtw_pick_;
				if (wtw_button_ == 0) {
					wtw_open_ = false;
					open_details(pick, fonts_, navigator_, true);
				} else if (wtw_button_ == 1) {
					wtw_open_ = false;
					open_details(pick, fonts_, navigator_);
				} else {
					wtw_tries_ = 0;
					pick_wtw();
				}
			}
		}
		return;
	}

	if (bar_.handle_shoulders(pressed, fonts_, navigator_)) return;
	if (focus_row_ < 0 && focus_row_ != -3 && focus_row_ != -2 && bar_.handle_focused(pressed, fonts_, navigator_)) return;

	// Card open delay: the pending open fires once its time is up, but
	// only if the same poster is still focused.
	if (pending_open_) {
		pending_open_ms_ -= dt * 1000.0;
		if (pending_open_ms_ <= 0) {
			pending_open_ = false;
			if (focus_row_ >= 0 && focus_row_ < (int)rows_.size() && !rows_[focus_row_].cards.empty() &&
					rows_[focus_row_].kind == CardRow::POSTER && !expanded_open_ &&
					rows_[focus_row_].cards[rows_[focus_row_].selected].meta_id == pending_open_meta_) {
				expanded_open_ = true;
				expanded_action_ = 0;
				fetch_focused_details();
			}
		}
	}

	if (focus_row_ == -3) {
		if (pressed & platform::BUTTON_LEFT) move(-1, 0);
		if (pressed & platform::BUTTON_RIGHT) move(1, 0);
		if (pressed & platform::BUTTON_UP) move(0, -1);
		if (pressed & platform::BUTTON_DOWN) move(0, 1);
		if (pressed & platform::BUTTON_ACCEPT) apply_menu(menu_index_);
	} else if (focus_row_ == -2) {
		if (pressed & platform::BUTTON_LEFT) move(-1, 0);
		if (pressed & platform::BUTTON_RIGHT) move(1, 0);
		if (pressed & platform::BUTTON_UP) move(0, -1);
		if (pressed & platform::BUTTON_DOWN) move(0, 1);
		if ((pressed & platform::BUTTON_ACCEPT) && hero_has_) {
			const Card hero = heroes_[hero_index_];
			open_details(hero, fonts_, navigator_, hero_button_ == 0);
		}
	} else {
		// O closes the expanded panel when it is open (and cancels a
		// pending open); otherwise it does nothing on Home (there is
		// nowhere to go back to).
		if (pressed & platform::BUTTON_BACK) {
			pending_open_ = false;
			if (expanded_open_) {
				expanded_open_ = false;
				expanded_action_ = 0;
			}
		} else {
			if (focus_row_ >= 0 && (pressed & platform::BUTTON_LEFT)) move(-1, 0);
			if (focus_row_ >= 0 && (pressed & platform::BUTTON_RIGHT)) move(1, 0);
			if (pressed & platform::BUTTON_UP) move(0, -1);
			if (pressed & platform::BUTTON_DOWN) move(0, 1);
			if ((pressed & platform::BUTTON_ACCEPT) && focus_row_ >= 0) {
				const CardRow &row = rows_[focus_row_];
				if (!row.cards.empty()) {
					if (row.kind == CardRow::POSTER) {
						if (row.title == "Serviços") {
							// A service tile opens its service page —
							// never the expanded panel (the panel is
							// only for title posters).
							const Card svc = row.cards[row.selected];
							const std::string slug = svc.meta_id.rfind("service:", 0) == 0
									? svc.meta_id.substr(8)
									: "";
							navigator_.push(std::unique_ptr<Screen>(new ServiceScreen(fonts_, navigator_, slug)));
						} else if (!expanded_open_) {
							// Open the panel: only X on the focused poster
							// (its "…" corner button) opens it — focus
							// alone never does. With a card open delay
							// set, the open waits that long instead.
							const int delay = stremio().card_open_delay_ms();
							if (delay > 0) {
								pending_open_ = true;
								pending_open_ms_ = delay;
								pending_open_meta_ = row.cards[row.selected].meta_id;
							} else {
								expanded_open_ = true;
								expanded_action_ = 0;
								fetch_focused_details();
							}
						} else {
							activate_expanded_action();
						}
					} else {
						open_details(row.cards[row.selected], fonts_, navigator_);
					}
				}
			}
		}
	}
	if (pressed & platform::DIRECTIONS) user_moved_ = true;

	// Hero rotation: one title every 8 s.
	if (heroes_.size() > 1) {
		hero_timer_ += dt;
		if (hero_timer_ >= HERO_SECONDS) {
			hero_timer_ = 0;
			hero_index_ = (hero_index_ + 1) % (int)heroes_.size();
			fetch_hero_details();
		}
	}

	for (int r = 0; r < (int)rows_.size(); r++) update_row(rows_[r], r == focus_row_, layout_for(rows_[r]), VIEW_W, dt);
	for (int b = 0; b < 2; b++) {
		hero_focus_[b] = ui::approach(hero_focus_[b], (focus_row_ == -2 && hero_button_ == b) ? 1.0f : 0.0f, dt);
	}
	bar_.update(dt, focus_row_ < 0 && focus_row_ != -3 && focus_row_ != -2);
	if (focus_row_ >= 0) {
		// Row top in content coordinates, minus the fixed top bar, so the
		// focused row lands just below the bar when the hero has scrolled off.
		content_scroll_ = ui::follow(content_scroll_, rows_top() + row_top(focus_row_) - top_bar_h(),
				row_height(rows_[focus_row_], layout_for(rows_[focus_row_])), tabs::content_bottom(), dt);
	} else if (focus_row_ == -2 || focus_row_ == -3) {
		content_scroll_ = ui::follow(content_scroll_, 0, 0, tabs::content_bottom(), dt);
	}

#if defined(STREMIO_DEV)
	fps_frames_++;
	fps_time_ += dt;
	if (fps_time_ >= 1.0) {
		fps_ = fps_frames_;
		fps_frames_ = 0;
		fps_time_ = 0;
	}
#endif
}

// --- drawing --------------------------------------------------------------------------

void HomeScreen::draw(Renderer &r) {
	// Reminders due today: one thin line under the top bar, above the
	// rows; it scrolls with the content. Plain "Lembrete:" text (the
	// clock glyph is not in the UI fonts).
	if (!reminders_text_.empty()) {
		const float ry = top_bar_h() + hero_h() - content_scroll_;
		if (ry + reminders_h_ > 0 && ry < tabs::content_bottom()) {
			r.text(fonts_.body, fonts_.body.ellipsize(reminders_text_, VIEW_W), MARGIN_X, ry + S(30),
					theme::BASE_CONTENT);
		}
	}

	// Rows (scroll with the hero above them). The focused poster row gets
	// the expanded-card info for its selected card.
	float y = rows_top() - content_scroll_;
	for (int ri = 0; ri < (int)rows_.size(); ri++) {
		const CardRow &row = rows_[ri];
		const CardRowLayout l = layout_for(row);
		const float h = row_height(row, l);
		if (y < tabs::content_bottom() && y + h > 0) {
			if (ri == focus_row_ && row.kind == CardRow::POSTER && !row.cards.empty() && expanded_open_) {
				ExpandedCard exp = expanded_info();
				draw_row(r, fonts_, row, l, MARGIN_X, y, VIEW_W, &exp);
			} else {
				draw_row(r, fonts_, row, l, MARGIN_X, y, VIEW_W);
			}
		}
		y += h;
	}

	// Hero: rotating backdrop with a fade into the canvas, the "STREMIO
	// FILM / SERIES" label, the title logo (or the text title), the
	// metadata line, genres, synopsis and the two buttons. Scrolls away
	// with the rows.
	const float hy = -content_scroll_;
	if (hero_has_) {
		const Card &hero = heroes_[hero_index_];
		const Texture &art = images::first(hero.images);
		if (art.valid()) {
			r.image_cover(art, 0, hy, W, hero_h());
		} else {
			r.rect(0, hy, W, hero_h(), theme::BASE_200);
		}
		r.vertical_fade(0, hy + hero_h() * 0.4f, W, hero_h() * 0.6f, theme::BASE_100, 0.0f, 1.0f);
		r.vertical_fade(0, hy, W, hero_h() * 0.35f, theme::BASE_100, 0.85f, 0.0f);

		// TMDB details for this hero (genres / runtime / logo), when fetched.
		const TmdbDetails *hd = nullptr;
		auto hit = details_cache_.find(hero.tmdb_id);
		if (hit != details_cache_.end()) hd = &hit->second;
		const int runtime = hd && hd->runtime_min > 0 ? hd->runtime_min : hero.runtime_min;
		const std::string genres = hd && !hd->genres.empty() ? hd->genres : hero.genres;
		std::string logo_url;
		if (hd && !hd->logo_path.empty()) logo_url = tmdb().poster_url(hd->logo_path);
		else if (!hero.logo.empty()) logo_url = hero.logo;
		Texture no_logo;
		const Texture &logo = logo_url.empty() ? no_logo : images::get(logo_url);
		const bool has_logo = logo.valid();

		// Layout from the buttons up: buttons sit S(96) above the hero's
		// bottom edge; everything else stacks above them.
		const float by = hy + hero_h() - S(96);
		const float syn_last = by - S(18);
		const float genres_base = syn_last - 3 * S(28) - S(8);
		const float meta_base = genres_base - S(28) - S(6);
		const float logo_h = S(90);
		const float logo_top = meta_base - S(12) - logo_h;

		// "STREMIO FILM" / "STREMIO SERIES" label: the red wordmark in the
		// condensed wordmark font, "FILM"/"SERIES" in white. The small
		// size is its own Font (wordmark_small) — resizing the shared
		// wordmark here and back in the top bar cleared its glyph atlas
		// twice a frame and made the whole home page judder.
		float tx = MARGIN_X;
		tx += r.text(fonts_.wordmark_small, "STREMIO", tx, logo_top - S(40), theme::PRIMARY);
		r.text(fonts_.body, hero.type == "series" ? " SERIES" : " FILM", tx, logo_top - S(40), theme::BASE_CONTENT);
		if (has_logo) {
			const float aspect = (float)logo.picture_width() / (float)std::max(1, logo.height);
			float lw = logo_h * aspect, lh = logo_h;
			if (lw > S(680)) {
				lw = S(680);
				lh = lw / aspect;
			}
			r.image_stretch(logo, MARGIN_X, logo_top + (logo_h - lh), lw, lh);
		} else {
			r.text(fonts_.page_header, fonts_.page_header.ellipsize(hero.title, S(1100)), MARGIN_X,
					logo_top + S(44), theme::BASE_CONTENT);
		}
		// Metadata line: "IMDb 8.4  2024 · 167 min". In the hero the source
		// is white (Notflix); yellow "IMDb" is only on the badge pills and
		// the expanded card / details screen.
		const std::string line = card_meta_line(hero, runtime);
		if (!line.empty()) {
			const size_t split = line.find("  ");
			float lx = MARGIN_X;
			if (split != std::string::npos) {
				const std::string head = line.substr(0, split), tail = line.substr(split + 2);
				const size_t sp = head.find(' ');
				if (sp != std::string::npos) {
					lx += r.text(fonts_.body, head.substr(0, sp), lx, meta_base, theme::BASE_CONTENT);
					lx += r.text(fonts_.body, head.substr(sp), lx, meta_base, theme::BASE_CONTENT);
				} else {
					lx += r.text(fonts_.body, head, lx, meta_base, theme::BASE_CONTENT);
				}
				r.text(fonts_.body, "  " + tail, lx, meta_base, theme::BASE_CONTENT);
			} else {
				r.text(fonts_.body, line, lx, meta_base, theme::BASE_CONTENT);
			}
		}
		if (!genres.empty()) {
			r.text(fonts_.body, fonts_.body.ellipsize(genres, S(900)), MARGIN_X, genres_base, theme::BASE_CONTENT_MUTED);
		}
		const std::vector<std::string> syn = fonts_.body.wrap(hero.description, S(640), 3);
		for (size_t i = 0; i < syn.size(); i++) {
			r.text(fonts_.body, syn[i], MARGIN_X, syn_last - (syn.size() - 1 - i) * S(28), theme::BASE_CONTENT);
		}
		// Buttons: white "▶ Play" (sized to its label, like Notflix's
		// narrow Play button), dark "ⓘ More information".
		const float play_label_w = fonts_.card_title.measure("\xE2\x96\xB6 Play");
		const float play_w = play_label_w + S(72);
		const float info_label_w = fonts_.card_title.measure("More information");
		const float info_w = S(18) + S(30) + S(10) + info_label_w + S(24);
		for (int b = 0; b < 2; b++) {
			const float bw = b == 0 ? play_w : info_w;
			const float bx = MARGIN_X + (b == 0 ? 0 : play_w + S(20));
			const float f = hero_focus_[b];
			ui::begin_focus(r, bx, by, bw, S(64), theme::radius_field(), f, 1.03f,
					b == 0 ? theme::PRIMARY : theme::SECONDARY);
			r.rounded_rect(bx, by, bw, S(64), theme::radius_field(), b == 0 ? theme::BASE_CONTENT : theme::BASE_300);
			if (b == 0) {
				const std::string label = "\xE2\x96\xB6 Play";
				r.text(fonts_.card_title, label, bx + (bw - fonts_.card_title.measure(label)) / 2,
						by + S(64) / 2 + S(9), theme::BASE_100);
			} else {
				// Circled "i" icon (white outline ring) + the label.
				const float d = S(30), ix = bx + S(18), iy = by + (S(64) - d) / 2;
				r.rounded_rect(ix, iy, d, d, d / 2, theme::BASE_CONTENT);
				r.rounded_rect(ix + S(2), iy + S(2), d - S(4), d - S(4), (d - S(4)) / 2, theme::BASE_300);
				r.text(fonts_.card_title, "i", ix + (d - fonts_.card_title.measure("i")) / 2,
						iy + d / 2 + fonts_.card_title.size() * 0.36f, theme::BASE_CONTENT);
				r.text(fonts_.card_title, "More information", ix + d + S(10), by + S(64) / 2 + S(9), theme::BASE_CONTENT);
			}
			ui::end_focus(r, bx, by, bw, S(64), theme::radius_field(), f);
		}
		// Segmented progress, bottom-right: one segment per hero title.
		if (heroes_.size() > 1) {
			const float seg_w = S(56), seg_gap = S(10), seg_h = S(6);
			const float total = heroes_.size() * seg_w + (heroes_.size() - 1) * seg_gap;
			float sx = W - MARGIN_X - total;
			const float sy = by + S(28); // level with the buttons' centre
			const float frac = (float)(hero_timer_ / HERO_SECONDS);
			for (size_t i = 0; i < heroes_.size(); i++) {
				r.rounded_rect(sx, sy, seg_w, seg_h, seg_h / 2, theme::BASE_CONTENT.with_alpha(0.25f));
				float fill = 0;
				if ((int)i < hero_index_) fill = 1;
				else if ((int)i == hero_index_) fill = frac;
				if (fill > 0) r.rounded_rect(sx, sy, std::max(seg_h, seg_w * fill), seg_h, seg_h / 2, theme::BASE_CONTENT);
				sx += seg_w + seg_gap;
			}
		}
	} else {
		r.rect(0, hy, W, hero_h(), theme::BASE_200);
		r.text(fonts_.body, "Loading catalog\xE2\x80\xA6", MARGIN_X, hy + hero_h() / 2, theme::BASE_CONTENT_MUTED);
	}

	// Top bar (fixed, transparent like Notflix's: the hero's top fade is
	// the only thing behind it, and the rows' canvas is black anyway):
	// red wordmark, menu, "What to watch today?" and the profile name on
	// the right. No avatar circle — Notflix shows just the name.
	// (The wordmark stays at its loaded size: no set_size() here — see
	// the hero label note above.)
	r.text(fonts_.wordmark, "STREMIO", MARGIN_X, S(78), theme::PRIMARY);
	float mx = MARGIN_X + fonts_.wordmark.measure("STREMIO") + S(48);
	for (int i = 0; i < 6; i++) {
		const bool active = i == 0; // Home is the current screen
		const bool focused = focus_row_ == -3 && menu_index_ == i;
		const float w = fonts_.card_title.measure(MENU_LABELS[i]);
		if (focused) outline(r, mx - S(12), S(40), w + S(24), S(44));
		r.text(fonts_.card_title, MENU_LABELS[i], mx, S(72), theme::BASE_CONTENT);
		if (active) r.rect(mx, S(84), w, S(4), theme::PRIMARY);
		mx += w + S(36);
	}
	// Profile (right): just the name, grey like Notflix's "Eva"; a white
	// outline when it is the focused top-bar item.
	const std::string profile = stremio().profile_name();
	const float name_w = fonts_.card_title.measure(profile);
	const float name_x = W - MARGIN_X - name_w;
	if (focus_row_ == -3 && menu_index_ == 7) outline(r, name_x - S(12), S(40), name_w + S(24), S(44));
	r.text(fonts_.card_title, profile, name_x, S(72), theme::BASE_CONTENT_MUTED);
	// "What to watch today?" button (right, before the profile): grey text,
	// white outline when focused (Notflix's focused state).
	const float wtw_w = S(280);
	const float wtw_x = name_x - S(24) - wtw_w;
	const bool wtw_focused = focus_row_ == -3 && menu_index_ == 6;
	r.rounded_rect(wtw_x, S(30), wtw_w, S(52), theme::radius_field(),
			wtw_focused ? theme::SECONDARY : theme::BASE_CONTENT_MUTED);
	r.rounded_rect(wtw_x + S(2), S(32), wtw_w - S(4), S(48), theme::radius_field(), theme::BASE_100);
	r.text(fonts_.body, fonts_.body.ellipsize("What to watch today?", wtw_w - S(24)), wtw_x + S(12), S(66),
			theme::BASE_CONTENT_MUTED);

	bar_.draw(r, fonts_);

	// "What to watch today?" modal.
	if (wtw_open_) {
		r.rect(0, 0, W, 1080, rgb(0x000000).with_alpha(0.7f));
		const float pw = S(1320), ph = S(595);
		const float px = (W - pw) / 2, py = (1080 - ph) / 2;
		r.rounded_rect(px, py, pw, ph, theme::radius_box(), theme::BASE_200);
		r.text(fonts_.section, "What to watch today?", px + S(48), py + S(76), theme::BASE_CONTENT);
		static const char *CHIPS[6] = { "Surprise me!", "Under 100 min", "Top rated (7.5+)", "Unwatched in My List",
			"Animation", "Bedtime" };
		float cx = px + S(48);
		const float chip_y = py + S(120), chip_h = S(52);
		for (int i = 0; i < 6; i++) {
			const float cw = ui::chip_width(fonts_.body, CHIPS[i]);
			ui::chip(r, fonts_.body, CHIPS[i], cx, chip_y, cw, chip_h, i == wtw_chip_,
					(wtw_zone_ == 0 && i == wtw_chip_) ? 1.0f : 0.0f, theme::BASE_200);
			cx += cw + S(16);
		}
		const float pick_y = py + S(210);
		if (wtw_has_pick_) {
			const float ppw = S(220), pph = S(330);
			r.rounded_rect(px + S(48), pick_y, ppw, pph, theme::radius_field(), theme::BASE_300);
			const Texture &art = images::first(
					wtw_pick_.poster_images.empty() ? wtw_pick_.images : wtw_pick_.poster_images);
			if (art.valid()) r.image_cover(art, px + S(48), pick_y, ppw, pph);
			r.round_corners(px + S(48), pick_y, ppw, pph, theme::radius_field(), theme::BASE_200);
			const float tx = px + S(48) + ppw + S(30);
			const float tw = px + pw - S(48) - tx;
			r.text(fonts_.section, fonts_.section.ellipsize(wtw_pick_.title, tw), tx, pick_y + S(30),
					theme::BASE_CONTENT);
			std::string meta;
			if (wtw_pick_.year > 0) meta = std::to_string(wtw_pick_.year);
			if (wtw_pick_.runtime_min > 0) {
				if (!meta.empty()) meta += " \xC2\xB7 ";
				meta += std::to_string(wtw_pick_.runtime_min) + " min";
			}
			if (wtw_pick_.rating > 0) {
				char buf[16];
				snprintf(buf, sizeof(buf), "%.1f", wtw_pick_.rating);
				if (!meta.empty()) meta += " \xC2\xB7 ";
				meta += "\xE2\x98\x85 " + std::string(buf);
			}
			if (wtw_fetching_) meta += "  \xE2\x80\xA6";
			r.text(fonts_.body, meta, tx, pick_y + S(66), theme::BASE_CONTENT_MUTED);
			float sy = pick_y + S(104);
			for (const std::string &ln : fonts_.body.wrap(wtw_pick_.description, tw, 3)) {
				r.text(fonts_.body, ln, tx, sy, theme::BASE_CONTENT);
				sy += S(28);
			}
			static const char *BUTTONS[3] = { "Play now", "More info", "Another pick" };
			float bx = tx;
			const float bby = py + ph - S(110);
			for (int i = 0; i < 3; i++) {
				const float bw = fonts_.card_title.measure(BUTTONS[i]) + S(48);
				const float f = (wtw_zone_ == 1 && i == wtw_button_) ? 1.0f : 0.0f;
				ui::begin_focus(r, bx, bby, bw, S(56), theme::radius_field(), f, 1.03f,
						i == 0 ? theme::PRIMARY : theme::SECONDARY);
				r.rounded_rect(bx, bby, bw, S(56), theme::radius_field(), i == 0 ? theme::PRIMARY : theme::BASE_300);
				r.text(fonts_.card_title, BUTTONS[i], bx + (bw - fonts_.card_title.measure(BUTTONS[i])) / 2,
						bby + S(56) / 2 + S(9), theme::BASE_CONTENT);
				ui::end_focus(r, bx, bby, bw, S(56), theme::radius_field(), f);
				bx += bw + S(16);
			}
		} else {
			r.text(fonts_.body, wtw_status_.empty() ? "Loading titles\xE2\x80\xA6" : wtw_status_, px + S(48),
					pick_y + S(30), theme::BASE_CONTENT_MUTED);
		}
	}

#if defined(STREMIO_DEV)
	char stats[64];
	snprintf(stats, sizeof(stats), "%d fps \xC2\xB7 %d draw calls", fps_, r.draw_calls());
	r.text(fonts_.small, stats, 24, 1080 - 20, theme::BASE_CONTENT_MUTED);
#endif
}
