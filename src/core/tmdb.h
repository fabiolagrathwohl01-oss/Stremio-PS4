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
