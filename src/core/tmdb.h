// TMDB (themoviedb.org) metadata: the Notflix-style layer on top of the
// Stremio add-ons. TMDB hosts and indexes no content — it only supplies
// posters, backdrops, synopses, ratings and ready-made rows (trending,
// popular, top rated, new releases, genres, Top 10 in Brazil). Streams
// still come from Torrentio, resolved by IMDb id (see fetch_imdb_id).
//
// The API key is the user's own free TMDB key (themoviedb.org/settings/api).
// It is never hardcoded here: DEFAULT_TMDB_API_KEY is the fallback the user
// sends, and a key typed in Settings overrides it (stored in tmdb_key.txt).
#pragma once

#include "json.h"
#include "models.h"

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

// The user's own TMDB API key, embedded as the default when he sends it.
// Empty until then: without a key the TMDB rows stay hidden and the app
// keeps working on the Cinemeta rows alone.
extern const char *DEFAULT_TMDB_API_KEY;

struct TmdbItem {
	int id = 0;
	std::string type; // "movie" or "series"
	std::string title, overview, poster_path, backdrop_path, release_date;
	double vote_average = 0;
	std::vector<int> genre_ids; // list endpoints: genre ids, resolved via genre_name()
};

// Full details for one title: genres, runtime (episode runtime for
// series) and the title logo image (TMDB /images, pt-BR preferred).
struct TmdbDetails {
	std::string genres; // "Action · Adventure · Drama"
	int runtime_min = -1;
	std::string logo_path; // TMDB file path, "" = no logo
	double vote_average = 0;
};

// One billed cast member (top 10, in order).
struct TmdbCastMember {
	std::string name, character, profile_path;
};

// One season of a series: overview, episode count and first air date.
struct TmdbSeason {
	std::string overview;
	int episode_count = 0;
	std::string air_date;
	// vote_average per episode, by episode_number — the season response
	// lists every episode with its own rating. Empty when the response
	// carries none (or no episode has a rating yet).
	std::map<int, double> episode_ratings;
};

// One episode of a TV season (TMDB tv/{id}/season/{n}): number, name,
// overview, TMDB rating and vote count, and the still image path
// ("" = none). vote_count == 0 means TMDB has no votes for the episode:
// no rating is shown for it, never a placeholder score.
struct TmdbEpisode {
	int episode = 0;
	std::string name, overview, still_path;
	double vote_average = 0;
	int vote_count = 0;
};

// Where to watch in Brazil (TMDB /watch/providers, JustWatch data):
// provider names per country entry, BR only. Empty vectors = no BR
// entry or no providers for that kind — the screen shows nothing.
struct TmdbWatchProviders {
	std::vector<std::string> flatrate; // streaming subscriptions
	std::vector<std::string> buy;
	std::vector<std::string> rent;
};

class TmdbClient {
public:
	void set_api_key(const std::string &key);
	std::string api_key() const { return api_key_; }
	bool has_key() const { return !api_key_.empty(); }

	// https://image.tmdb.org/t/p/w500 (posters) and /w1280 (backdrops).
	static std::string poster_url(const std::string &path);
	static std::string backdrop_url(const std::string &path);

	// One list endpoint (trending/movie/day, movie/popular, movie/top_rated,
	// movie/now_playing, trending/tv/day, discover/movie, ...). `extra_query`
	// is appended after language/region, e.g. "with_genres=28".
	using ListCallback = std::function<void(bool, const std::vector<TmdbItem> &, const std::string &)>;
	void fetch_list(const std::string &path, const std::string &extra_query, ListCallback cb);
	// Movie genres (id + pt-BR name) for the genre rows.
	using GenresCallback = std::function<void(bool, const std::vector<std::pair<int, std::string>> &, const std::string &)>;
	void fetch_genres(GenresCallback cb);
	// watch/providers/{movie|tv}?watch_region=BR: the streaming providers
	// available in Brazil, in TMDB's display order. Provider ids are
	// resolved from here at runtime — never hardcoded: TMDB renames
	// services (Max is still "HBO Max", Apple TV+ is "Apple TV") and
	// ids change. `type` is the app's "movie" / "series".
	struct WatchProvider {
		int id = 0;
		std::string name, logo_path;
	};
	using ProvidersCallback = std::function<void(bool, const std::vector<WatchProvider> &, const std::string &)>;
	void fetch_watch_providers(const std::string &type, ProvidersCallback cb);
	// search/movie (or search/tv) by title: the best TMDB match for a
	// title from another source (Rotten Tomatoes), preferring an exact
	// title match and a matching release year. `type` is "movie" or
	// "series", `year` 0 when the source gave no year. ok=true with an
	// empty item (id 0) when TMDB has no match; ok=false is a transport
	// or parse failure.
	using SearchCallback = std::function<void(bool, const TmdbItem &, const std::string &)>;
	void search_title(const std::string &title, const std::string &type, int year, SearchCallback cb);
	// movie/{id}/external_ids (or tv/{id}/external_ids): the IMDb tt-id, or
	// "" when TMDB has none for this title.
	using ImdbCallback = std::function<void(bool, const std::string &, const std::string &)>;
	void fetch_imdb_id(const std::string &type, int tmdb_id, ImdbCallback cb);
	// find/{imdb_id}?external_source=imdb_id: the TMDB id for a Cinemeta
	// (tt-id) title, or 0 when TMDB has no match for it. Trailers need a
	// TMDB id (TMDB /videos), so a title opened from a Cinemeta row —
	// which only carries the tt-id — resolves it through here first.
	using TmdbIdCallback = std::function<void(bool, int, const std::string &)>;
	void fetch_tmdb_id(const std::string &type, const std::string &imdb_id, TmdbIdCallback cb);
	// Trailer: TMDB movie/{id}/videos (or tv/{id}/videos) picks the
	// official YouTube trailer, then resolves it to a direct mp4 URL
	// (YouTube's player endpoint, ANDROID client) that the app's FFmpeg
	// player can play through its HTTP RangeReader — a youtube.com/watch
	// URL is not playable by itself. The direct URL is short-lived
	// (~6 h): resolve it fresh on every press, never cache it on disk.
	// `title` is the trailer's name for the player screen.
	using TrailerCallback = std::function<void(bool, const std::string &url, const std::string &title, const std::string &error)>;
	void fetch_trailer(const std::string &type, int tmdb_id, TrailerCallback cb);
	// movie/{id} (or tv/{id}) + /images: genres, runtime and title logo.
	using DetailsCallback = std::function<void(bool, const TmdbDetails &, const std::string &)>;
	void fetch_details(const std::string &type, int tmdb_id, DetailsCallback cb);
	// {movie|tv}/{id}/credits: the top 10 cast members, in billed order.
	using CreditsCallback = std::function<void(bool, const std::vector<TmdbCastMember> &, const std::string &)>;
	void fetch_credits(const std::string &type, int tmdb_id, CreditsCallback cb);
	// tv/{id}/season/{n}: overview, episode count and air date.
	using SeasonCallback = std::function<void(bool, const TmdbSeason &, const std::string &)>;
	void fetch_season(int tmdb_id, int season, SeasonCallback cb);
	// tv/{id}/season/{n}: the season's episodes, each with its TMDB
	// rating (vote_average) and vote count, name, overview and still
	// path. Same endpoint as fetch_season, different projection: the
	// per-episode list the details screen's episode ratings need.
	using EpisodesCallback = std::function<void(bool, const std::vector<TmdbEpisode> &, const std::string &)>;
	void fetch_season_episodes(int tmdb_id, int season, EpisodesCallback cb);
	// {movie|tv}/{id}/watch/providers: the BR entry's provider names,
	// grouped flatrate / buy / rent. Only what TMDB returns for BR is
	// reported — a failed call or no BR entry yields empty vectors
	// (the caller shows nothing, never invented providers).
	using WatchProvidersCallback = std::function<void(bool, const TmdbWatchProviders &, const std::string &)>;
	void fetch_watch_providers(const std::string &type, int tmdb_id, WatchProvidersCallback cb);

	// Genre id -> pt-BR name, from fetch_genres (cached: later calls get
	// the list at once). to_meta() resolves genre_ids through this.
	void set_genre_names(const std::vector<std::pair<int, std::string>> &genres);
	bool genres_loaded() const { return genres_loaded_; }
	bool has_genre(int id) const { return genre_names_.count(id) > 0; }
	std::string genre_name(int id) const;

	// A TMDB result as the app's MetaItem: id "tmdb:<id>", type
	// "movie"/"series", TMDB poster/backdrop, year + rating as release info.
	// `badge` is the Top 10 rank ("#1") or "".
	MetaItem to_meta(const TmdbItem &item, const std::string &badge = "") const;

private:
	std::string url(const std::string &path, const std::string &extra_query) const;
	std::string api_key_;
	std::map<int, std::string> genre_names_;
	bool genres_loaded_ = false;
};

TmdbClient &tmdb();
