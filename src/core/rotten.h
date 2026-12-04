// Rotten Tomatoes rows (v1.4.6): the "Rotten Tomatoes: Populares" and
// "Certified Fresh" home rows, built from Rotten Tomatoes' own browse
// API (cnapi) and matched to TMDB titles so the posters, backdrops and
// details open exactly like the other TMDB rows.
//
// Sources (verified live 2026-12-01, HTTP 200, 30 items each):
//   Populares:      https://www.rottentomatoes.com/cnapi/browse/movies_at_home/sort:popular
//   Certified Fresh: https://www.rottentomatoes.com/cnapi/browse/movies_at_home/critics:certified_fresh
// Both answer grid.list[] with title, type ("Movie"/"TvSeries"),
// mediaUrl, criticsScore { score, certified }, audienceScore { score,
// certified }, releaseDateText ("Streaming Nov 24, 2026") and posterUri.
// The scores shown on screen come ONLY from these responses — when a
// source returns no score for a title, no score is shown (never a
// placeholder). The Certified Fresh endpoint returns certified titles
// only; the client still filters to certified ones, so a changed
// upstream response can never put an uncertified title in that row.
//
// The raw browse JSON is cached 3 h in the app data dir
// (rotten_popular.json / rotten_certified.json: first line the Unix
// fetch time, then the raw body), so a home rebuild re-reads the file
// instead of hitting RT again. TMDB title matches are cached in memory
// for the same reason. Rotten Tomatoes hosts no streams — these rows
// are ratings + discovery only, like the TMDB rows.
#pragma once

#include "tmdb.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

// Scores from the Rotten Tomatoes response. -1 = the response carried
// no score for this title (shown as nothing, never invented).
struct RottenScores {
	int critics = -1;   // Tomatometer %, -1 = none
	int audience = -1;  // Popcornmeter %, -1 = none
	bool certified = false; // Rotten Tomatoes Certified Fresh
};

// One RT title matched to its TMDB title.
struct RottenTitle {
	TmdbItem tmdb;
	RottenScores scores;
};

class RottenClient {
public:
	// One parsed browse item, before TMDB matching.
	struct RawItem {
		std::string title, type; // type: "movie" or "series"
		int year = 0;
		RottenScores scores;
	};

	// Both lists, each matched to TMDB (unmatched titles are dropped —
	// no row ever shows a title the app cannot open). ok=false only
	// when neither list could be fetched at all; one list failing
	// still delivers the other.
	using RowsCallback = std::function<void(bool, const std::vector<RottenTitle> &, const std::vector<RottenTitle> &,
			const std::string &)>;
	void fetch_rows(RowsCallback cb);

private:
	// One list, from the 3 h cache or the network. ok=false = the list
	// could not be fetched (cache miss + network failure).
	using ListCallback = std::function<void(bool, const std::vector<RawItem> &, const std::string &)>;
	void fetch_list(const std::string &url, const std::string &cache_file, bool certified_only, ListCallback cb);
	// Matches one raw list to TMDB titles (in-memory match cache).
	using MatchCallback = std::function<void(const std::vector<RottenTitle> &)>;
	void match_list(const std::vector<RawItem> &items, MatchCallback cb);

	std::map<std::string, TmdbItem> match_cache_; // "movie\0<lower title>" -> TMDB match (id 0 = no match)
};

RottenClient &rotten();
