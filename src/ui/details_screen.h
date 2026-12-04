// Details for one title: description, episode list (series) and the streams
// for the selected video from all add-ons. Picking a playable stream opens
// the player (stremio-core MetaDetails).
#pragma once

#include "../core/models.h"
#include "../core/tmdb.h"
#include "components.h"
#include "screen.h"

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

class DetailsScreen : public Screen {
public:
	struct Target {
		std::string meta_id, type, name, poster, release_info, description;
		std::vector<std::string> images;
		int tmdb_id = 0; // TMDB title: meta comes from the card, streams need the IMDb id first
		bool auto_play = false; // hero / expanded-card Play: play the first stream when it loads
	};
	DetailsScreen(Fonts &fonts, Navigator &nav, const Target &target);
	void update(double dt, uint32_t pressed) override;
	void draw(Renderer &r) override;

private:
	struct ListState {
		int selected = 0;
		float scroll = 0;
		std::vector<float> focus; // animated per row
	};
	void on_meta(const MetaItem &meta);
	void resolve_tmdb(); // TMDB title: external_ids -> IMDb id -> add-on meta + streams
	void request_extras(); // cast + previous-season recap, once the TMDB id is known
	void fetch_cast_and_season(); // fetch_credits + (series) fetch_season, tmdb_id already known
	// Episode ratings (TMDB, series only): one fetch_season_episodes
	// per distinct season in meta_.videos, once the TMDB id is known.
	// Results land in episode_ratings_ keyed by (season, episode).
	void fetch_episode_ratings();
	// "★ 8.4 (123 votos)" for an episode from its TMDB rating, or ""
	// when TMDB has no votes for it — never a placeholder score.
	std::string episode_rating_text(const Video &v) const;
	// All season fetches answered (or none were needed).
	bool episode_ratings_ready() const { return episode_ratings_requested_ && episode_ratings_pending_ == 0; }
	// Highest-rated UNWATCHED episode with >= 5 TMDB votes, played
	// through the existing episode path (streams, then autoplay);
	// honest toast when none qualifies.
	void play_best_unwatched_episode();
	void fetch_watch_providers(); // fetch_watch_providers, tmdb_id already known
	// "Onde assistir (BR)" lines, flatrate then buy then rent, one line
	// per non-empty group ("Streaming: Netflix, Prime Video", ...).
	// Empty = nothing to show (no BR entry, or the fetch failed).
	std::vector<std::string> watch_lines() const;
	float watch_block_h() const; // 0 when watch_lines() is empty
	void load_streams(const std::string &video_id);
	void play(const StreamItem &stream, const std::vector<StreamItem> &fallbacks = {});
	void play_first(); // Smart autoplay: the best ranked stream, not the first playable one
	void start_download(); // best ranked stream for the selected video
	// The Download button's label for the selected video, from the
	// download manager's state ("Download" / "Downloading N%" /
	// "✓ Downloaded" / "Download failed").
	std::string download_label() const;
	// Episodes column rows: the videos plus, for series, the "mark whole
	// series as watched" row at the top (row 0) and the "Episódio
	// aleatório ótimo" row at the bottom (last row).
	int episode_rows() const;
	bool all_episodes_watched() const;
	// Lists geometry: the lists start below the buttons, plus the cast
	// row, the "Anteriormente..." block and the "Onde assistir (BR)"
	// block when they are showing.
	float lists_top() const;
	float list_y() const;
	float list_h() const;
	void play_trailer(); // TMDB/YouTube trailer, resolved fresh, played by the player
	// The IMDb tt-id for the trailer (Cinemeta titles only carry the
	// tt-id): the meta id, or the head of an episode video id
	// ("tt0944947:1:1" -> "tt0944947"). "" when there is none.
	std::string imdb_id_for_trailer() const;
	void toggle_library();
	// One row of a list: a title, an optional second line, greyed out if
	// `muted`.
	struct ListRow {
		std::string line1, line2;
		bool muted = false;
		std::string badge; // optional, at the right end of line 1
		Color badge_bg;
		std::string note; // optional, muted, before the badge (e.g. the size)
	};
	void draw_list(Renderer &r, ListState &list, const std::vector<ListRow> &rows, int active, float x, float y, float w,
			float h);
	// Add-on filter above the streams (a small tab bar): All, then each add-on
	// in the order they answered. Shown once two or more have streams.
	bool has_filter() const { return addons_.size() > 1; }
	void set_filter(int filter);
	void refilter(); // rebuilds visible_ from streams_ and filter_
	void draw_filter(Renderer &r, float x, float y, float w);
	std::vector<float> filter_widths(); // per chip

	Fonts &fonts_;
	Navigator &nav_;
	Target target_;
	std::shared_ptr<int> alive_ = std::make_shared<int>(0); // guards async callbacks

	bool has_meta_ = false;
	MetaItem meta_;
	std::string description_;
	std::string meta_error_;
	std::string video_id_;
	std::string logo_url_; // title logo (Cinemeta meta.logo, else the TMDB logo)

	std::vector<StreamItem> streams_;
	std::vector<std::string> addons_;
	int filter_ = 0;           // 0 = All, else addons_[filter_ - 1]
	std::vector<int> visible_; // indices into streams_ that pass the filter
	bool filter_focused_ = false;
	std::vector<float> filter_focus_;
	float filter_scroll_ = 0;
	bool streams_loading_ = false;
	std::string streams_status_;

	ListState episodes_list_, streams_list_;
	int column_ = 1; // 0 = episodes, 1 = streams
	// Netflix-style buttons above the lists (focused with Up from the
	// top of the streams list): 0 = Play, 1 = + My list, 2 = Trailer,
	// 3 = Download.
	bool play_focused_ = false;
	int button_ = 0;
	float play_focus_ = 0;
	bool auto_play_ = false; // Target::auto_play: play once the streams land
	bool streams_requested_ = false; // load_streams() ran at least once
	// Cast (TMDB credits, at most 8 shown) and the previous season's
	// overview for the "Anteriormente..." block; empty = draw nothing.
	std::vector<TmdbCastMember> cast_;
	std::string season_overview_;
	bool extras_requested_ = false; // cast/season fetch started at most once
	// Per-episode TMDB ratings (series only): (season, episode) ->
	// TMDB episode (rating, vote count, still path). Filled by
	// fetch_episode_ratings(); empty until the first season answers.
	// Watched state is NOT duplicated here — the ✓ tick still reads
	// stremio().is_episode_watched() (watched_episodes.txt).
	std::map<std::pair<int, int>, TmdbEpisode> episode_ratings_;
	bool episode_ratings_requested_ = false; // season fetches started at most once
	int episode_ratings_pending_ = 0;        // season fetches still in flight
	// "Onde assistir (BR)" (TMDB watch/providers, BR only): provider
	// names, flatrate then buy then rent; all empty = draw nothing.
	std::vector<std::string> watch_flatrate_, watch_buy_, watch_rent_;
	bool watch_requested_ = false; // providers fetch started at most once
	// Trailer (TMDB/YouTube): the direct mp4 URL for this title, resolved
	// fresh on the first press and reused while this screen is open.
	bool trailer_loading_ = false;
	std::string trailer_url_, trailer_name_;
	ui::Toast toast_;
};
