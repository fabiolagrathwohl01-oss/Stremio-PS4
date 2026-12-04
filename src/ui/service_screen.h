// "Serviços" page (v1.4.6): one streaming service's top titles this week,
// from TMDB discover with with_watch_providers=<id> + watch_region=BR.
// The provider id is resolved at runtime from TMDB's /watch/providers
// list (matched by the service's TMDB name) — never hardcoded: TMDB
// renames services (Max is still "HBO Max", Apple TV+ is "Apple TV")
// and ids change. Filmes / Séries chips switch the discover type;
// X on a poster opens its details, O goes back to Home.
#pragma once

#include "../core/tmdb.h"
#include "card.h"
#include "screen.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// One service of the home "Serviços" row, in row order. `provider_name`
// is the name TMDB's /watch/providers list uses for the service in
// Brazil (verified live 2026-12-01: Max is still "HBO Max", Apple TV+
// is "Apple TV"); `color_hex` is the tile's brand colour (0xRRGGBB).
struct ServiceDef {
	const char *slug;
	const char *name;
	const char *provider_name;
	uint32_t color_hex;
};
extern const ServiceDef kServices[6];

class ServiceScreen : public Screen {
public:
	ServiceScreen(Fonts &fonts, Navigator &nav, const std::string &slug);
	void update(double dt, uint32_t pressed) override;
	void draw(Renderer &r) override;

private:
	enum Zone { CHIPS, GRID };
	// Branded page (v1.6.4): Netflix or Prime Video with the Séries chip
	// on — the only pages painted in the brand colour, with white text
	// and captions under the posters. Movies on those pages, and every
	// other service, keep the standard black theme.
	bool branded() const;
	void on_providers(bool ok, const std::vector<TmdbClient::WatchProvider> &providers, const std::string &error);
	void fetch_type(int type); // 0 Filmes, 1 Séries; no-op when already loaded
	void on_list(int type, bool ok, const std::vector<TmdbItem> &items, const std::string &error);
	void rebuild_cards(); // the active type's cards into cards_
	void move(int dx, int dy);

	Fonts &fonts_;
	Navigator &nav_;
	ServiceDef def_ = { "", "", "", 0 };
	std::shared_ptr<int> alive_ = std::make_shared<int>(0); // guards async TMDB callbacks
	int gen_ = 0; // bumped per fetch round: stale answers are dropped

	int provider_id_ = 0;
	bool tried_tv_providers_ = false; // the movie providers list lacked the name: try the TV list once
	bool loading_ = true;
	std::string error_;
	int type_ = 0; // 0 Filmes, 1 Séries
	Zone zone_ = GRID;
	bool user_moved_ = false;
	bool movies_done_ = false, series_done_ = false;
	std::vector<Card> movies_, series_;
	std::vector<Card> cards_;
	int selected_ = 0;
	float scroll_ = 0;
};
