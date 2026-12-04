#include "service_screen.h"

#include "../core/stremio.h"
#include "../platform/platform.h"
#include "components.h"
#include "tab_bar.h"
#include "theme.h"

#include <algorithm>
#include <cctype>
#include <map>

namespace {

using theme::S;
using namespace poster_grid;

const float W = 1920;
const float MARGIN_X = 120;
const float VIEW_W = W - 2 * MARGIN_X;
float title_baseline() { return S(150); }
float chips_y() { return S(200); }
float grid_top() { return S(284); }

std::string lowercased(std::string s) {
	for (char &ch : s) ch = (char)tolower((unsigned char)ch);
	return s;
}

} // namespace

// The six services of the home "Serviços" row, in row order. `provider_name`
// is the name TMDB's /watch/providers list returns for the service in
// Brazil — verified live 2026-12-01 (both the movie and the TV list,
// same ids in both): Netflix 8, Amazon Prime Video 119, Disney Plus 337,
// HBO Max 1899, Globoplay 307, Apple TV 350. The display name in the app
// is the service's current brand (Max, Apple TV+); the TMDB name is only
// used to match the runtime list, so a TMDB rename never breaks the page.
// `color_hex` is the tile's brand colour (an approximation for Globoplay
// and Apple TV+, whose marks are multi-colour / black-on-black here).
const ServiceDef kServices[6] = {
	{ "netflix", "Netflix", "Netflix", 0xE50914 },
	{ "prime-video", "Prime Video", "Amazon Prime Video", 0x00A8E1 },
	{ "disney-plus", "Disney+", "Disney Plus", 0x113CCF },
	{ "max", "Max", "HBO Max", 0x002BE7 },
	{ "globoplay", "Globoplay", "Globoplay", 0xFF6B00 },
	{ "apple-tv-plus", "Apple TV+", "Apple TV", 0x2A2A2E },
};

bool ServiceScreen::branded() const {
	// Netflix / Prime Video series pages only: def_.slug is const char*,
	// so compare through std::string.
	const std::string slug(def_.slug ? def_.slug : "");
	return (slug == "netflix" || slug == "prime-video") && type_ == 1;
}

ServiceScreen::ServiceScreen(Fonts &fonts, Navigator &nav, const std::string &slug) : fonts_(fonts), nav_(nav) {
	bool found = false;
	for (const ServiceDef &def : kServices) {
		if (slug == def.slug) {
			def_ = def;
			found = true;
			break;
		}
	}
	if (!found) {
		loading_ = false;
		error_ = "Unknown service.";
		return;
	}
	if (!tmdb().has_key()) {
		loading_ = false;
		error_ = "Add your TMDB API key in Settings to browse services.";
		return;
	}
	const int gen = ++gen_;
	std::weak_ptr<int> alive = alive_;
	// The provider id is resolved from TMDB's own list at runtime (see
	// the table above): nothing about the service is hardcoded except
	// its TMDB display name, which is only used for the match.
	tmdb().fetch_watch_providers("movie",
			[this, alive, gen](bool ok, const std::vector<TmdbClient::WatchProvider> &providers,
					const std::string &error) {
				if (alive.expired() || gen != gen_) return;
				on_providers(ok, providers, error);
			});
}

void ServiceScreen::on_providers(bool ok, const std::vector<TmdbClient::WatchProvider> &providers,
		const std::string &error) {
	if (!ok) {
		loading_ = false;
		error_ = error;
		return;
	}
	const std::string want = lowercased(def_.provider_name);
	for (const TmdbClient::WatchProvider &p : providers) {
		if (lowercased(p.name) == want) {
			provider_id_ = p.id;
			break;
		}
	}
	if (provider_id_ > 0) {
		fetch_type(type_);
		return;
	}
	if (!tried_tv_providers_) {
		// Not in the movie list: try the TV list once (provider ids are
		// global across TMDB's movie/TV lists).
		tried_tv_providers_ = true;
		const int gen = gen_;
		std::weak_ptr<int> alive = alive_;
		tmdb().fetch_watch_providers("series",
				[this, alive, gen](bool ok2, const std::vector<TmdbClient::WatchProvider> &providers2,
						const std::string &error2) {
					if (alive.expired() || gen != gen_) return;
					on_providers(ok2, providers2, error2);
				});
		return;
	}
	loading_ = false;
	error_ = std::string(def_.name) + " is not listed by TMDB in Brazil right now.";
}

void ServiceScreen::fetch_type(int type) {
	// Cached: switching back to a loaded type never refetches.
	if (type == 0 && movies_done_) {
		type_ = 0;
		rebuild_cards();
		return;
	}
	if (type == 1 && series_done_) {
		type_ = 1;
		rebuild_cards();
		return;
	}
	type_ = type;
	loading_ = true;
	const int gen = gen_;
	std::weak_ptr<int> alive = alive_;
	// "Top titles this week": TMDB discover has no this-week window, so
	// the current popularity ranking is the week's top list.
	const std::string path = type == 0 ? "discover/movie" : "discover/tv";
	const std::string extra = "with_watch_providers=" + std::to_string(provider_id_) +
			"&watch_region=BR&sort_by=popularity.desc";
	tmdb().fetch_list(path, extra,
			[this, alive, gen, type](bool ok, const std::vector<TmdbItem> &items, const std::string &error) {
				if (alive.expired() || gen != gen_) return;
				on_list(type, ok, items, error);
			});
}

void ServiceScreen::on_list(int type, bool ok, const std::vector<TmdbItem> &items, const std::string &error) {
	if (type == 0) movies_done_ = true;
	else series_done_ = true;
	std::vector<Card> &into = type == 0 ? movies_ : series_;
	into.clear();
	if (ok) {
		for (const TmdbItem &it : items) {
			TmdbItem item = it;
			if (item.type.empty()) item.type = type == 0 ? "movie" : "series";
			Card c = Card::from_meta(tmdb().to_meta(item));
			if (stremio().is_hidden(c.meta_id)) continue;
			if (stremio().is_kids_profile()) {
				const std::string g = lowercased(c.genres);
				if (g.find("terror") != std::string::npos || g.find("horror") != std::string::npos) continue;
			}
			into.push_back(c);
		}
	}
	if (type != type_) return; // a superseded type's answer: cached, not shown
	loading_ = false;
	if (ok) error_.clear();
	else error_ = error;
	rebuild_cards();
}

void ServiceScreen::rebuild_cards() {
	// Cards, keeping the focused title (by id) when it's still there.
	const std::string selected_id = selected_ < (int)cards_.size() ? cards_[selected_].meta_id : "";
	std::map<std::string, float> focus;
	for (const Card &c : cards_) focus[c.meta_id] = c.focus;
	cards_ = type_ == 0 ? movies_ : series_;
	for (Card &c : cards_) {
		auto f = focus.find(c.meta_id);
		if (f != focus.end()) c.focus = f->second;
	}
	selected_ = 0;
	for (size_t i = 0; i < cards_.size(); i++) {
		if (cards_[i].meta_id == selected_id) selected_ = (int)i;
	}
	if (cards_.empty()) scroll_ = 0;
	// Before the user has moved, focus starts on the grid once it has cards.
	if (!user_moved_) zone_ = cards_.empty() ? CHIPS : GRID;
	if (zone_ == GRID && cards_.empty()) zone_ = CHIPS;
}

void ServiceScreen::move(int dx, int dy) {
	const int count = (int)cards_.size();
	if (count == 0) return;
	const int cols = columns(), row = selected_ / cols, last_row = (count - 1) / cols;
	if (dx != 0) { // stays within the row
		const int target = selected_ + dx;
		if (target >= 0 && target < count && target / cols == row) selected_ = target;
	} else if (dy < 0) {
		if (row > 0) selected_ -= cols;
		else zone_ = CHIPS; // up from the first row: the type chips
	} else if (dy > 0) {
		if (row < last_row) selected_ = std::min(selected_ + cols, count - 1);
	}
}

void ServiceScreen::update(double dt, uint32_t pressed) {
	if (pressed & platform::BUTTON_BACK) {
		nav_.pop();
		return;
	}
	if (zone_ == CHIPS) {
		if ((pressed & platform::BUTTON_LEFT) && type_ == 1) fetch_type(0);
		if ((pressed & platform::BUTTON_RIGHT) && type_ == 0) fetch_type(1);
		if ((pressed & platform::BUTTON_DOWN) && !cards_.empty()) zone_ = GRID;
		if ((pressed & platform::BUTTON_ACCEPT) && !cards_.empty()) zone_ = GRID;
	} else {
		if (pressed & platform::BUTTON_LEFT) move(-1, 0);
		if (pressed & platform::BUTTON_RIGHT) move(1, 0);
		if (pressed & platform::BUTTON_UP) move(0, -1);
		if (pressed & platform::BUTTON_DOWN) move(0, 1);
		if ((pressed & platform::BUTTON_ACCEPT) && selected_ < (int)cards_.size()) {
			open_details(cards_[selected_], fonts_, nav_);
		}
	}
	if (pressed & platform::DIRECTIONS) user_moved_ = true;
	for (int i = 0; i < (int)cards_.size(); i++) {
		cards_[i].focus = ui::approach(cards_[i].focus, (zone_ == GRID && i == selected_) ? 1.0f : 0.0f, dt);
	}
	if (zone_ == GRID)
		scroll_ = ui::follow(scroll_, (selected_ / columns()) * pitch(), cell_h(),
				tabs::content_bottom() - grid_top(), dt);
}

void ServiceScreen::draw(Renderer &r) {
	// Branded series pages (Netflix / Prime Video only) are painted in
	// the brand colour first; every other page keeps the black header
	// band that covers cards scrolled under it.
	if (branded()) {
		r.rect(0, 0, 1920, 1080, rgb(def_.color_hex));
	} else {
		// Header band (covers cards scrolled under it): the top bar, the
		// service name and the Filmes / Séries chips.
		r.rect(0, 0, W, grid_top() - S(24), theme::BASE_100);
	}
	ui::top_bar(r, fonts_, -1, stremio().profile_name(), branded());
	r.text(fonts_.page_header, def_.name[0] ? def_.name : "Serviços", MARGIN_X, title_baseline(),
			theme::BASE_CONTENT);
	static const char *TYPES[2] = { "Filmes", "Séries" };
	float cx = MARGIN_X;
	for (int i = 0; i < 2; i++) {
		const float cw = ui::chip_width(fonts_.body, TYPES[i]);
		ui::chip(r, fonts_.body, TYPES[i], cx, chips_y(), cw, S(52), i == type_,
				(zone_ == CHIPS && i == type_) ? 1.0f : 0.0f, theme::BASE_100);
		cx += cw + S(16);
	}

	// Status line instead of (or under) the grid while loading, on error,
	// or when the service has nothing this week.
	if (loading_ || !error_.empty() || cards_.empty()) {
		const std::string msg = loading_ ? "Loading top titles this week\xE2\x80\xA6"
				: !error_.empty() ? "Couldn't load this service: " + error_
				: std::string("Nothing on ") + def_.name + " this week.";
		r.text(fonts_.body, fonts_.body.ellipsize(msg, VIEW_W), MARGIN_X, grid_top() + S(40),
				branded() ? theme::BASE_CONTENT
						: (error_.empty() ? theme::BASE_CONTENT_MUTED : theme::ERROR));
	}
	// The poster grid (Discover's pattern): the focused card last, so it
	// overlaps its neighbours.
	for (int pass = 0; pass < 2; pass++) {
		for (int i = 0; i < (int)cards_.size(); i++) {
			if ((pass == 0) == (cards_[i].focus > 0.5f)) continue;
			const float x = MARGIN_X + (i % columns()) * (card_w() + gap());
			const float y = grid_top() + (i / columns()) * pitch() - scroll_;
			if (y > tabs::content_bottom() || y + cell_h() < 0) continue; // off screen: don't load its art
			draw_poster(r, fonts_, cards_[i], x, y, card_w(), card_h(), branded());
			if (branded()) {
				// Captions under the poster (the grid reserves
				// poster_caption_h() = S(84) for them): title, then the
				// rating/year/runtime line when there is one — white on
				// the brand colour, same pass so the z-order matches.
				r.text(fonts_.card_title, fonts_.card_title.ellipsize(cards_[i].title, card_w()), x,
						y + card_h() + S(32), theme::BASE_CONTENT);
				const std::string sub = card_meta_line(cards_[i], cards_[i].runtime_min);
				if (!sub.empty()) {
					r.text(fonts_.small, fonts_.small.ellipsize(sub, card_w()), x, y + card_h() + S(60),
							theme::BASE_CONTENT);
				}
			}
		}
	}
	ui::hints(r, fonts_.small,
			{ { "\xE2\x86\x91\xE2\x86\x93\xE2\x86\x90\xE2\x86\x92", "Move" }, { "\xC3\x97", "Open" },
					{ "\xE2\x97\x8B", "Back" } },
			MARGIN_X, 1080 - S(40), branded() ? theme::BASE_CONTENT : theme::BASE_CONTENT_MUTED);
}
