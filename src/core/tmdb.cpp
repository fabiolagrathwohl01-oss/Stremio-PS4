#include "tmdb.h"

#include "../net/http.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <memory>

// The user's own TMDB API key, embedded as the default when he sends it.
// Empty until then — the key is NOT invented here; a key typed in Settings
// (tmdb_key.txt) always wins over this default.
const char *DEFAULT_TMDB_API_KEY = "";

namespace {

const char *API_BASE = "https://api.themoviedb.org/3";
const char *IMAGE_BASE = "https://image.tmdb.org/t/p";

// Parses JSON on the worker thread (same shape as stremio.cpp's).
void parse_on_worker(http::Response &res) {
	if (!res.error.empty()) return;
	std::string err;
	auto json = std::make_shared<Json>(Json::parse(res.body, &err));
	if (!err.empty()) {
		res.error = "invalid JSON (" + err + ")";
		return;
	}
	res.body.clear();
	res.payload = json;
}

std::string str(const Json &v) {
	return v.is_string() ? v.as_string() : std::string();
}

TmdbItem item_from_json(const Json &j, const std::string &type) {
	TmdbItem item;
	item.id = (int)j["id"].as_int(0);
	item.type = type;
	item.title = str(j["title"]);
	if (item.title.empty()) item.title = str(j["name"]);
	item.overview = str(j["overview"]);
	item.poster_path = str(j["poster_path"]);
	item.backdrop_path = str(j["backdrop_path"]);
	item.release_date = str(j["release_date"]);
	if (item.release_date.empty()) item.release_date = str(j["first_air_date"]);
	item.vote_average = j["vote_average"].as_number(0);
	for (const Json &g : j["genre_ids"].elements()) {
		if (g.is_number()) item.genre_ids.push_back((int)g.as_int(0));
	}
	return item;
}

bool is_series_path(const std::string &path) {
	return path.find("/tv/") != std::string::npos || path.rfind("trending/tv", 0) == 0 ||
			path.rfind("tv/", 0) == 0 || path.rfind("discover/tv", 0) == 0;
}

// Percent-encodes a query value (TMDB search): unreserved characters
// pass through, everything else becomes %XX (UTF-8 bytes as-is).
std::string url_encode(const std::string &s) {
	static const char HEX[] = "0123456789ABCDEF";
	std::string out;
	for (unsigned char c : s) {
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
				c == '.' || c == '~') {
			out += (char)c;
		} else {
			out += '%';
			out += HEX[c >> 4];
			out += HEX[c & 0xF];
		}
	}
	return out;
}

std::string lower_ascii(std::string s) {
	for (char &ch : s) ch = (char)tolower((unsigned char)ch);
	return s;
}

// Release year of a TMDB search result ("2026-11-24" -> 2026, "" -> 0).
int result_year(const TmdbItem &item) {
	return item.release_date.size() >= 4 && std::isdigit((unsigned char)item.release_date[0])
			? atoi(item.release_date.c_str())
			: 0;
}

} // namespace

TmdbClient &tmdb() {
	static TmdbClient instance;
	return instance;
}

void TmdbClient::set_api_key(const std::string &key) {
	api_key_ = key;
}

std::string TmdbClient::poster_url(const std::string &path) {
	return path.empty() ? std::string() : std::string(IMAGE_BASE) + "/w500" + path;
}

std::string TmdbClient::backdrop_url(const std::string &path) {
	return path.empty() ? std::string() : std::string(IMAGE_BASE) + "/w1280" + path;
}

std::string TmdbClient::url(const std::string &path, const std::string &extra_query) const {
	std::string u = std::string(API_BASE) + "/" + path + "?api_key=" + api_key_ + "&language=pt-BR&region=BR";
	if (!extra_query.empty()) u += "&" + extra_query;
	return u;
}

void TmdbClient::fetch_list(const std::string &path, const std::string &extra_query, ListCallback cb) {
	if (!has_key()) return cb(false, {}, "no TMDB API key");
	const std::string type = is_series_path(path) ? "series" : "movie";
	http::get(url(path, extra_query),
			[cb, type](http::Response &res) {
				if (!res.error.empty()) return cb(false, {}, res.error);
				auto json = std::static_pointer_cast<Json>(res.payload);
				if (!json || !json->is_object() || !(*json)["results"].is_array())
					return cb(false, {}, "unexpected TMDB response (HTTP " + std::to_string(res.status) + ")");
				std::vector<TmdbItem> items;
				for (const Json &j : (*json)["results"].elements()) {
					if (j.is_object()) items.push_back(item_from_json(j, type));
				}
				cb(true, items, "");
			},
			parse_on_worker);
}

void TmdbClient::search_title(const std::string &title, const std::string &type, int year, SearchCallback cb) {
	if (!has_key()) return cb(false, {}, "no TMDB API key");
	if (title.empty()) return cb(true, {}, "");
	const std::string path = type == "series" ? "search/tv" : "search/movie";
	const std::string item_type = type == "series" ? "series" : "movie";
	http::get(url(path, "query=" + url_encode(title)),
			[cb, title, year, item_type](http::Response &res) {
				if (!res.error.empty()) return cb(false, {}, res.error);
				auto json = std::static_pointer_cast<Json>(res.payload);
				if (!json || !json->is_object() || !(*json)["results"].is_array())
					return cb(false, {}, "unexpected TMDB response (HTTP " + std::to_string(res.status) + ")");
				// Best match: an exact title (or original title) with a
				// matching year first, then any title with a matching
				// year, then TMDB's first (most relevant) result. The
				// search answers in pt-BR, so the title may be localised
				// — the original title is checked too, and the year is
				// the disambiguator when neither matches.
				const std::string want = lower_ascii(title);
				TmdbItem best, year_match;
				bool have_best = false, have_year = false;
				for (const Json &j : (*json)["results"].elements()) {
					if (!j.is_object()) continue;
					TmdbItem item = item_from_json(j, item_type);
					if (item.id <= 0 || item.title.empty()) continue;
					const int y = result_year(item);
					const bool exact = lower_ascii(item.title) == want ||
							lower_ascii(str(j["original_title"])) == want;
					if (exact && (year <= 0 || y == 0 || y == year)) {
						// An exact title wins outright (year checked when both known).
						return cb(true, item, "");
					}
					if (!have_best) {
						best = item;
						have_best = true;
					}
					if (!have_year && year > 0 && y == year) {
						year_match = item;
						have_year = true;
					}
				}
				if (have_year) return cb(true, year_match, "");
				if (have_best) return cb(true, best, "");
				cb(true, {}, ""); // TMDB has no match for this title
			},
			parse_on_worker);
}

void TmdbClient::fetch_genres(GenresCallback cb) {
	if (genres_loaded_) {
		std::vector<std::pair<int, std::string>> genres(genre_names_.begin(), genre_names_.end());
		return cb(true, genres, "");
	}
	if (!has_key()) return cb(false, {}, "no TMDB API key");
	http::get(url("genre/movie/list", ""),
			[this, cb](http::Response &res) {
				if (!res.error.empty()) return cb(false, {}, res.error);
				auto json = std::static_pointer_cast<Json>(res.payload);
				if (!json || !json->is_object() || !(*json)["genres"].is_array())
					return cb(false, {}, "unexpected TMDB response (HTTP " + std::to_string(res.status) + ")");
				std::vector<std::pair<int, std::string>> genres;
				for (const Json &j : (*json)["genres"].elements()) {
					if (j.is_object() && j["id"].is_number()) genres.push_back({ (int)j["id"].as_int(0), str(j["name"]) });
				}
				set_genre_names(genres);
				cb(true, genres, "");
			},
			parse_on_worker);
}

void TmdbClient::fetch_watch_providers(const std::string &type, ProvidersCallback cb) {
	if (!has_key()) return cb(false, {}, "no TMDB API key");
	const std::string path = std::string("watch/providers/") + (type == "series" ? "tv" : "movie");
	http::get(url(path, "watch_region=BR"),
			[cb](http::Response &res) {
				if (!res.error.empty()) return cb(false, {}, res.error);
				auto json = std::static_pointer_cast<Json>(res.payload);
				if (!json || !json->is_object() || !(*json)["results"].is_array())
					return cb(false, {}, "unexpected TMDB response (HTTP " + std::to_string(res.status) + ")");
				std::vector<WatchProvider> providers;
				for (const Json &p : (*json)["results"].elements()) {
					if (!p.is_object() || !p["provider_id"].is_number()) continue;
					WatchProvider w;
					w.id = (int)p["provider_id"].as_int(0);
					w.name = str(p["provider_name"]);
					w.logo_path = str(p["logo_path"]);
					providers.push_back(w);
				}
				cb(true, providers, "");
			},
			parse_on_worker);
}

void TmdbClient::set_genre_names(const std::vector<std::pair<int, std::string>> &genres) {
	genre_names_.clear();
	for (const auto &g : genres) genre_names_[g.first] = g.second;
	genres_loaded_ = true;
}

std::string TmdbClient::genre_name(int id) const {
	auto it = genre_names_.find(id);
	return it == genre_names_.end() ? std::string() : it->second;
}

// Details + logos: two calls chained, one callback. The logo is the
// pt-BR one when TMDB has it, else English, else any logo.
void TmdbClient::fetch_details(const std::string &type, int tmdb_id, DetailsCallback cb) {
	if (!has_key()) return cb(false, {}, "no TMDB API key");
	const std::string base = (type == "series" ? "tv/" : "movie/") + std::to_string(tmdb_id);
	http::get(url(base, ""),
			[this, base, cb](http::Response &res) {
				if (!res.error.empty()) return cb(false, {}, res.error);
				auto json = std::static_pointer_cast<Json>(res.payload);
				if (!json || !json->is_object())
					return cb(false, {}, "unexpected TMDB response (HTTP " + std::to_string(res.status) + ")");
				TmdbDetails d;
				for (const Json &g : (*json)["genres"].elements()) {
					if (!g.is_object() || !g["name"].is_string()) continue;
					if (!d.genres.empty()) d.genres += " \xC2\xB7 ";
					d.genres += g["name"].as_string();
				}
				if ((*json)["runtime"].is_number()) {
					d.runtime_min = (int)(*json)["runtime"].as_int(-1);
				} else { // series: episode_run_time[0]
					for (const Json &rt : (*json)["episode_run_time"].elements()) {
						if (rt.is_number()) d.runtime_min = (int)rt.as_int(-1);
						break;
					}
				}
				if (d.runtime_min == 0) d.runtime_min = -1;
				d.vote_average = (*json)["vote_average"].as_number(0);
				http::get(url(base + "/images", ""),
						[cb, d](http::Response &res2) mutable {
							if (!res2.error.empty()) return cb(false, {}, res2.error);
							auto json2 = std::static_pointer_cast<Json>(res2.payload);
							if (!json2 || !json2->is_object() || !(*json2)["logos"].is_array())
								return cb(false, {}, "unexpected TMDB response (HTTP " + std::to_string(res2.status) + ")");
							std::string any;
							for (const Json &logo : (*json2)["logos"].elements()) {
								if (!logo.is_object() || !logo["file_path"].is_string()) continue;
								const std::string lang = str(logo["iso_639_1"]);
								const std::string path = logo["file_path"].as_string();
								if (any.empty()) any = path;
								if (lang == "pt") {
									d.logo_path = path;
									break;
								}
								if (lang == "en" && d.logo_path.empty()) d.logo_path = path;
							}
							if (d.logo_path.empty()) d.logo_path = any;
							cb(true, d, "");
						},
						parse_on_worker);
			},
			parse_on_worker);
}

void TmdbClient::fetch_credits(const std::string &type, int tmdb_id, CreditsCallback cb) {
	if (!has_key()) return cb(false, {}, "no TMDB API key");
	const std::string path = (type == "series" ? "tv/" : "movie/") + std::to_string(tmdb_id) + "/credits";
	http::get(url(path, ""),
			[cb](http::Response &res) {
				if (!res.error.empty()) return cb(false, {}, res.error);
				auto json = std::static_pointer_cast<Json>(res.payload);
				if (!json || !json->is_object())
					return cb(false, {}, "unexpected TMDB response (HTTP " + std::to_string(res.status) + ")");
				std::vector<TmdbCastMember> cast;
				const Json &arr = (*json)["cast"];
				if (arr.is_array()) {
					for (const Json &c : arr.elements()) {
						if (!c.is_object()) continue;
						TmdbCastMember m;
						m.name = str(c["name"]);
						m.character = str(c["character"]);
						m.profile_path = str(c["profile_path"]);
						cast.push_back(m);
						if (cast.size() >= 10) break;
					}
				}
				cb(true, cast, "");
			},
			parse_on_worker);
}

void TmdbClient::fetch_season(int tmdb_id, int season, SeasonCallback cb) {
	if (!has_key()) return cb(false, {}, "no TMDB API key");
	const std::string path = "tv/" + std::to_string(tmdb_id) + "/season/" + std::to_string(season);
	http::get(url(path, ""),
			[cb](http::Response &res) {
				if (!res.error.empty()) return cb(false, {}, res.error);
				auto json = std::static_pointer_cast<Json>(res.payload);
				if (!json || !json->is_object())
					return cb(false, {}, "unexpected TMDB response (HTTP " + std::to_string(res.status) + ")");
				TmdbSeason s;
				s.overview = str((*json)["overview"]);
				s.air_date = str((*json)["air_date"]);
				const Json &eps = (*json)["episodes"];
				if (eps.is_array()) {
					s.episode_count = (int)eps.elements().size();
					for (const Json &e : eps.elements()) {
						const int num = (int)e["episode_number"].as_number(0);
						const double rating = e["vote_average"].as_number(0);
						if (num > 0 && rating > 0) s.episode_ratings[num] = rating;
					}
				}
				cb(true, s, "");
			},
			parse_on_worker);
}

void TmdbClient::fetch_season_episodes(int tmdb_id, int season, EpisodesCallback cb) {
	if (!has_key()) return cb(false, {}, "no TMDB API key");
	const std::string path = "tv/" + std::to_string(tmdb_id) + "/season/" + std::to_string(season);
	http::get(url(path, ""),
			[cb](http::Response &res) {
				if (!res.error.empty()) return cb(false, {}, res.error);
				auto json = std::static_pointer_cast<Json>(res.payload);
				if (!json || !json->is_object())
					return cb(false, {}, "unexpected TMDB response (HTTP " + std::to_string(res.status) + ")");
				std::vector<TmdbEpisode> episodes;
				const Json &eps = (*json)["episodes"];
				if (eps.is_array()) {
					for (const Json &e : eps.elements()) {
						if (!e.is_object()) continue;
						TmdbEpisode ep;
						ep.episode = (int)e["episode_number"].as_int(0);
						ep.name = str(e["name"]);
						ep.overview = str(e["overview"]);
						ep.vote_average = e["vote_average"].as_number(0);
						ep.vote_count = (int)e["vote_count"].as_int(0);
						ep.still_path = str(e["still_path"]);
						episodes.push_back(ep);
					}
				}
				cb(true, episodes, "");
			},
			parse_on_worker);
}

void TmdbClient::fetch_watch_providers(const std::string &type, int tmdb_id, WatchProvidersCallback cb) {
	if (!has_key()) return cb(false, {}, "no TMDB API key");
	if (tmdb_id <= 0) return cb(false, {}, "no TMDB id for this title");
	const std::string path = (type == "series" ? "tv/" : "movie/") + std::to_string(tmdb_id) + "/watch/providers";
	http::get(url(path, ""),
			[cb](http::Response &res) {
				if (!res.error.empty()) return cb(false, {}, res.error);
				auto json = std::static_pointer_cast<Json>(res.payload);
				if (!json || !json->is_object() || !(*json)["results"].is_object())
					return cb(false, {}, "unexpected TMDB response (HTTP " + std::to_string(res.status) + ")");
				TmdbWatchProviders p;
				// BR only: any other country in the response is ignored.
				const Json &br = (*json)["results"]["BR"];
				if (br.is_object()) {
					auto collect = [](const Json &arr, std::vector<std::string> &out) {
						if (!arr.is_array()) return;
						for (const Json &pr : arr.elements()) {
							if (!pr.is_object()) continue;
							const std::string name = str(pr["provider_name"]);
							if (!name.empty()) out.push_back(name);
						}
					};
					collect(br["flatrate"], p.flatrate);
					collect(br["buy"], p.buy);
					collect(br["rent"], p.rent);
				}
				cb(true, p, ""); // empty vectors when TMDB has no BR entry
			},
			parse_on_worker);
}

void TmdbClient::fetch_imdb_id(const std::string &type, int tmdb_id, ImdbCallback cb) {
	if (!has_key()) return cb(false, "", "no TMDB API key");
	const std::string path = (type == "series" ? "tv/" : "movie/") + std::to_string(tmdb_id) + "/external_ids";
	http::get(url(path, ""),
			[cb](http::Response &res) {
				if (!res.error.empty()) return cb(false, "", res.error);
				auto json = std::static_pointer_cast<Json>(res.payload);
				if (!json || !json->is_object())
					return cb(false, "", "unexpected TMDB response (HTTP " + std::to_string(res.status) + ")");
				cb(true, str((*json)["imdb_id"]), ""); // "" when TMDB has no IMDb id
			},
			parse_on_worker);
}

void TmdbClient::fetch_tmdb_id(const std::string &type, const std::string &imdb_id, TmdbIdCallback cb) {
	if (!has_key()) return cb(false, 0, "no TMDB API key");
	if (imdb_id.empty()) return cb(true, 0, "");
	http::get(url("find/" + imdb_id, "external_source=imdb_id"),
			[cb, type](http::Response &res) {
				if (!res.error.empty()) return cb(false, 0, res.error);
				auto json = std::static_pointer_cast<Json>(res.payload);
				if (!json || !json->is_object())
					return cb(false, 0, "unexpected TMDB response (HTTP " + std::to_string(res.status) + ")");
				const Json &results = (*json)[type == "series" ? "tv_results" : "movie_results"];
				int id = 0;
				for (const Json &r : results.elements()) {
					if (r.is_object() && r["id"].is_number()) {
						id = (int)r["id"].as_int(0);
						break;
					}
				}
				cb(true, id, ""); // 0 when TMDB has no match for this IMDb id
			},
			parse_on_worker);
}

// YouTube's player endpoint (Innertube, ANDROID client — the same call the
// official app makes) returns streamingData.formats: progressive mp4
// renditions with a plain `url`. Only those play in the app's FFmpeg
// player: adaptive formats are video-only or audio-only, and `cipher`
// formats need signature deciphering, so both are skipped.
//
// The call is retried (up to 3 attempts): YouTube intermittently answers
// unauthenticated player requests with playability LOGIN_REQUIRED
// ("Sign in to confirm you're not a bot") instead of streams — the same
// request can pass on a retry. Verified on host 2026-11-30: the exact
// app body returned LOGIN_REQUIRED for the official The Odyssey trailer
// (Mzw2ttJD2qQ) in one run and OK in another, and across 13 popular
// trailers ANDROID/WEB/iOS all returned LOGIN_REQUIRED on the gated runs
// (0/13 progressive formats); the public proxy fallbacks (lemnoslife,
// Piped, Invidious) were all unreachable from the host too (403 /
// connection closed), so there is no verified fallback resolver —
// Innertube with retries is the best available path, and the error names
// the stage (sign-in gate vs no streams vs no playable format) so the
// next PS4 test can report it. The Innertube key below is YouTube's own
// public web-client key, not a user secret.
void resolve_youtube(const std::string &key, const std::string &name, TmdbClient::TrailerCallback cb, int attempt) {
	http::Request req;
	req.method = "POST";
	req.url = "https://www.youtube.com/youtubei/v1/player?key=AIzaSyAO_FJ2SlqU8Q4STEHLGCilw_Y9_11qcW8";
	req.headers = { "Content-Type: application/json" };
	req.body = "{\"context\":{\"client\":{\"clientName\":\"ANDROID\",\"clientVersion\":\"20.10.38\","
			"\"androidSdkVersion\":34}},\"videoId\":\"" +
			key + "\"}";
	http::send(req,
			[cb, name, key, attempt](http::Response &res2) {
				if (!res2.error.empty()) {
					if (attempt < 3) return resolve_youtube(key, name, cb, attempt + 1);
					return cb(false, "", "", res2.error);
				}
				auto j2 = std::static_pointer_cast<Json>(res2.payload);
				const Json &ps = j2 && j2->is_object() ? (*j2)["playabilityStatus"] : Json();
				const std::string status = str(ps["status"]);
				const std::string reason = str(ps["reason"]);
				if (!j2 || !j2->is_object() || !(*j2)["streamingData"].is_object()) {
					if (attempt < 3) return resolve_youtube(key, name, cb, attempt + 1);
					if (status == "LOGIN_REQUIRED")
						return cb(false, "", "", "YouTube asked to sign in (bot check) — try again later");
					if (!reason.empty()) return cb(false, "", "", "YouTube: " + reason);
					return cb(false, "", "", "YouTube didn't return playable streams");
				}
				const Json &fmts = (*j2)["streamingData"]["formats"];
				std::string best;
				for (const Json &f : fmts.elements()) {
					if (!f.is_object()) continue;
					if (str(f["mimeType"]).find("video/mp4") != 0) continue;
					if (!f["url"].is_string()) continue; // ciphered: needs deciphering
					const int itag = (int)f["itag"].as_int(0);
					if (itag == 22) {
						best = str(f["url"]);
						break;
					}
					if (itag == 18) best = str(f["url"]);
					else if (best.empty()) best = str(f["url"]);
				}
				if (best.empty()) {
					if (attempt < 3) return resolve_youtube(key, name, cb, attempt + 1);
					return cb(false, "", "", "No playable trailer format (only ciphered streams)");
				}
				cb(true, best, name, "");
			},
			parse_on_worker);
}

void TmdbClient::fetch_trailer(const std::string &type, int tmdb_id, TrailerCallback cb) {
	if (!has_key()) return cb(false, "", "", "no TMDB API key");
	if (tmdb_id <= 0) return cb(false, "", "", "no TMDB id for this title");
	const std::string path = (type == "series" ? "tv/" : "movie/") + std::to_string(tmdb_id) + "/videos";
	http::get(url(path, ""),
			[cb](http::Response &res) {
				if (!res.error.empty()) return cb(false, "", "", res.error);
				auto json = std::static_pointer_cast<Json>(res.payload);
				if (!json || !json->is_object() || !(*json)["results"].is_array())
					return cb(false, "", "", "unexpected TMDB response (HTTP " + std::to_string(res.status) + ")");
				// Official Trailer first, then any Trailer, then a Teaser —
				// YouTube only (TMDB also lists Vimeo and others).
				std::string key, name;
				for (int pass = 0; pass < 3 && key.empty(); pass++) {
					for (const Json &v : (*json)["results"].elements()) {
						if (!v.is_object() || str(v["site"]) != "YouTube") continue;
						const std::string t = str(v["type"]);
						if (pass == 0 && !(t == "Trailer" && v["official"].as_bool(false))) continue;
						if (pass == 1 && t != "Trailer") continue;
						if (pass == 2 && t != "Trailer" && t != "Teaser") continue;
						key = str(v["key"]);
						name = str(v["name"]);
						break;
					}
				}
				if (key.empty()) return cb(false, "", "", "No trailer on TMDB for this title");
				resolve_youtube(key, name, cb, 1);
			},
			parse_on_worker);
}

MetaItem TmdbClient::to_meta(const TmdbItem &item, const std::string &badge) const {
	MetaItem m;
	m.id = "tmdb:" + std::to_string(item.id);
	m.type = item.type;
	m.name = item.title;
	m.poster = poster_url(item.poster_path);
	m.background = backdrop_url(item.backdrop_path);
	const std::string year = item.release_date.size() >= 4 ? item.release_date.substr(0, 4) : "";
	if (!year.empty() && item.vote_average > 0) {
		char buf[16];
		snprintf(buf, sizeof(buf), "%.1f", item.vote_average);
		m.release_info = year + " \xC2\xB7 " + buf;
	} else {
		m.release_info = year;
	}
	// TMDB's own rating (labelled TMDB, never IMDb) and the genres from
	// the cached genre list ("" until fetch_genres has answered).
	if (item.vote_average > 0) {
		m.rating = item.vote_average;
		m.rating_source = "TMDB";
	}
	for (int id : item.genre_ids) {
		const std::string name = genre_name(id);
		if (name.empty()) continue;
		if (!m.genres.empty()) m.genres += " \xC2\xB7 ";
		m.genres += name;
	}
	m.description = item.overview;
	m.badge = badge;
	return m;
}
