#include "rotten.h"

#include "../net/http.h"
#include "../platform/platform.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <memory>

// Rotten Tomatoes' browse API (cnapi). Verified live 2026-12-01:
// both URLs answer HTTP 200 with grid.list[] (30 items). The browser
// User-Agent + Accept header are required — the default app UA gets a
// different (non-JSON) answer.
namespace {

const char *POPULAR_URL = "https://www.rottentomatoes.com/cnapi/browse/movies_at_home/sort:popular";
const char *CERTIFIED_URL = "https://www.rottentomatoes.com/cnapi/browse/movies_at_home/critics:certified_fresh";
const char *RT_USER_AGENT =
		"Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/130.0 Safari/537.36";
const int64_t CACHE_SECONDS = 3 * 60 * 60; // 3 h
const size_t MAX_MATCHED = 15;              // titles matched per list (home rows scroll anyway)

std::string str(const Json &v) {
	return v.is_string() ? v.as_string() : std::string();
}

// A score from the RT response: the live API sends it as a string
// ("97"), but a number is accepted too. -1 when the field is missing.
int score_of(const Json &v) {
	if (v.is_number()) return (int)v.as_int(-1);
	if (v.is_string()) {
		const std::string s = v.as_string();
		if (s.empty()) return -1;
		return atoi(s.c_str());
	}
	return -1;
}

// Release year from releaseDateText ("Streaming Nov 24, 2026" -> 2026):
// the last 4 characters when they are digits, else 0 (unknown).
int year_of(const std::string &text) {
	if (text.size() < 4) return 0;
	const std::string tail = text.substr(text.size() - 4);
	for (char ch : tail) {
		if (!std::isdigit((unsigned char)ch)) return 0;
	}
	return atoi(tail.c_str());
}

std::string lower_ascii(std::string s) {
	for (char &ch : s) ch = (char)tolower((unsigned char)ch);
	return s;
}

// Parses one cached / fetched browse body into raw items. `certified_only`
// keeps only critics-certified titles (the Certified Fresh row).
std::vector<RottenClient::RawItem> parse_browse(const std::string &body, bool certified_only) {
	std::vector<RottenClient::RawItem> items;
	std::string err;
	Json json = Json::parse(body, &err);
	if (!err.empty() || !json.is_object()) return items;
	const Json &list = json["grid"]["list"];
	if (!list.is_array()) return items;
	for (const Json &j : list.elements()) {
		if (!j.is_object()) continue;
		RottenClient::RawItem item;
		item.title = str(j["title"]);
		const std::string type = str(j["type"]);
		if (type == "Movie") item.type = "movie";
		else if (type == "TvSeries") item.type = "series";
		else continue; // unknown type: cannot be matched to TMDB
		if (item.title.empty()) continue;
		const Json &critics = j["criticsScore"];
		const Json &audience = j["audienceScore"];
		item.scores.critics = score_of(critics["score"]);
		item.scores.audience = score_of(audience["score"]);
		item.scores.certified = critics["certified"].as_bool(false);
		if (certified_only && !item.scores.certified) continue;
		item.year = year_of(str(j["releaseDateText"]));
		items.push_back(item);
	}
	return items;
}

} // namespace

RottenClient &rotten() {
	static RottenClient instance;
	return instance;
}

void RottenClient::fetch_list(const std::string &url, const std::string &cache_file, bool certified_only,
		ListCallback cb) {
	// 3 h cache: first line the Unix fetch time, then the raw JSON body.
	const std::string path = platform::data_dir() + cache_file;
	std::string cached;
	if (platform::read_file(path, cached)) {
		const size_t nl = cached.find('\n');
		if (nl != std::string::npos) {
			const int64_t fetched = (int64_t)atoll(cached.substr(0, nl).c_str());
			if (fetched > 0 && platform::unix_time() - fetched < CACHE_SECONDS) {
				std::vector<RawItem> items = parse_browse(cached.substr(nl + 1), certified_only);
				if (!items.empty()) return cb(true, items, "");
				// A cached body that parses to nothing is treated as a
				// miss, not as an empty list — the network is retried.
			}
		}
	}
	http::Request req;
	req.method = "GET";
	req.url = url;
	req.headers = { std::string("User-Agent: ") + RT_USER_AGENT, "Accept: application/json" };
	// No parse_on_worker: the raw body is cached verbatim (timestamp +
	// body), so it is parsed here on the main thread instead — the
	// browse body is ~20 KB, a trivial parse.
	http::send(req, [path, certified_only, cb](http::Response &res) {
		if (!res.error.empty()) return cb(false, {}, res.error);
		if (res.status < 200 || res.status >= 300)
			return cb(false, {}, "Rotten Tomatoes HTTP " + std::to_string(res.status));
		std::string err;
		Json json = Json::parse(res.body, &err);
		if (!err.empty() || !json.is_object() || !json["grid"].is_object() || !json["grid"]["list"].is_array())
			return cb(false, {}, "unexpected Rotten Tomatoes response");
		platform::write_file(path, std::to_string(platform::unix_time()) + "\n" + res.body);
		cb(true, parse_browse(res.body, certified_only), "");
	});
}

void RottenClient::match_list(const std::vector<RawItem> &items, MatchCallback cb) {
	// (RT index, matched title): the delivery is sorted back into RT
	// order, since async searches can complete out of order.
	auto matched = std::make_shared<std::vector<std::pair<int, RottenTitle>>>();
	auto pending = std::make_shared<int>(0);
	auto delivered = std::make_shared<bool>(false);
	auto deliver = [matched, delivered, cb]() {
		if (*delivered) return;
		*delivered = true;
		std::vector<RottenTitle> ordered;
		std::sort(matched->begin(), matched->end(),
				[](const std::pair<int, RottenTitle> &a, const std::pair<int, RottenTitle> &b) {
					return a.first < b.first;
				});
		for (const auto &kv : *matched) ordered.push_back(kv.second);
		cb(ordered);
	};
	auto done = [pending, deliver]() {
		if (--(*pending) == 0) deliver();
	};
	// The first MAX_MATCHED raw items, in RT order; the rest never
	// reaches the home row anyway.
	const size_t n = std::min(items.size(), MAX_MATCHED);
	// First pass: cache hits in, and count the searches to fire — the
	// count is set before any fetch fires, so a synchronous answer
	// can't deliver with only part of the list matched (same pattern
	// as HomeScreen::fetch_because_row).
	std::vector<std::pair<int, RawItem>> to_search;
	for (size_t i = 0; i < n; i++) {
		const RawItem item = items[i];
		const std::string key = item.type + '\0' + lower_ascii(item.title);
		auto hit = match_cache_.find(key);
		if (hit != match_cache_.end()) {
			if (hit->second.id > 0) matched->push_back({ (int)i, { hit->second, item.scores } });
			continue;
		}
		to_search.push_back({ (int)i, item });
	}
	*pending = (int)to_search.size();
	// Second pass: fire the searches.
	for (const auto &kv : to_search) {
		const int index = kv.first;
		const RawItem item = kv.second;
		const std::string key = item.type + '\0' + lower_ascii(item.title);
		tmdb().search_title(item.title, item.type, item.year,
				[matched, done, key, item, index, this](bool ok, const TmdbItem &found, const std::string &) {
					if (ok) {
						match_cache_[key] = found; // id 0 = no match: remembered too
						if (found.id > 0) matched->push_back({ index, { found, item.scores } });
					}
					// A failed search just drops this title — the row
					// shows the titles that did match, nothing invented.
					done();
				});
	}
	if (*pending == 0) deliver();
}

void RottenClient::fetch_rows(RowsCallback cb) {
	auto popular = std::make_shared<std::vector<RottenTitle>>();
	auto certified = std::make_shared<std::vector<RottenTitle>>();
	auto pending = std::make_shared<int>(2);
	auto any_ok = std::make_shared<bool>(false);
	auto finish = [popular, certified, pending, any_ok, cb]() {
		if (--(*pending) > 0) return;
		cb(*any_ok, *popular, *certified, *any_ok ? "" : "Couldn't load Rotten Tomatoes");
	};
	fetch_list(POPULAR_URL, "rotten_popular.json", false,
			[popular, any_ok, finish, this](bool ok, const std::vector<RawItem> &items, const std::string &) {
				if (!ok) return finish();
				*any_ok = true;
				match_list(items, [popular, finish](const std::vector<RottenTitle> &matched) {
					*popular = matched;
					finish();
				});
			});
	fetch_list(CERTIFIED_URL, "rotten_certified.json", true,
			[certified, any_ok, finish, this](bool ok, const std::vector<RawItem> &items, const std::string &) {
				if (!ok) return finish();
				*any_ok = true;
				match_list(items, [certified, finish](const std::vector<RottenTitle> &matched) {
					*certified = matched;
					finish();
				});
			});
}
