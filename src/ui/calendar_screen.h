// Calendar (v1.4.5): upcoming episodes this week, from TMDB
// tv/airing_today + tv/on_the_air. Each row has a "Remind me" toggle
// backed by stremio()'s reminders; no fake data — without a TMDB key
// (or when the fetch fails) the screen says so.
#pragma once

#include "../core/tmdb.h"
#include "screen.h"

#include <memory>
#include <string>
#include <vector>

class CalendarScreen : public Screen {
public:
	CalendarScreen(Fonts &fonts, Navigator &nav);
	void update(double dt, uint32_t pressed) override;
	void draw(Renderer &r) override;

private:
	struct Row {
		int id = 0;
		std::string title, date, overview;
		bool reminder = false;
		float focus = 0;
	};
	void on_list(const std::string &which, bool ok, const std::vector<TmdbItem> &items, const std::string &error);
	void rebuild(); // merge the two lists, dedupe by TMDB id, sort by air date

	Fonts &fonts_;
	Navigator &nav_;
	std::vector<Row> rows_;
	int selected_ = 0;
	float scroll_ = 0;
	bool loading_ = true;
	bool airing_done_ = false, on_air_done_ = false;
	std::string error_;
	std::shared_ptr<int> alive_ = std::make_shared<int>(0); // guards async TMDB callbacks
	int gen_ = 0; // bumped per fetch round: stale answers are dropped
	std::vector<TmdbItem> airing_, on_air_;
};
