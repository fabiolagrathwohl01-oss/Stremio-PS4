#include "stremio.h"

#include "../net/http.h"
#include "../net/urls.h"
#include "../platform/platform.h"
#include "tmdb.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <memory>

namespace {

const char *API_URL = "https://api.strem.io/api/";
const char *LINK_API_URL = "https://link.stremio.com/api/v2/";
const char *LIBRARY_COLLECTION = "libraryItem";
const size_t CATALOG_PREVIEW_SIZE = 100;
const int NOTIFICATION_ITEMS_COUNT = 100;
const size_t BOARD_ROW_SIZE = 30;
const double LINK_POLL_SECONDS = 3.0;
const double LINK_CODE_TTL_SECONDS = 300.0;

std::string session_path() {
	return platform::data_dir() + "session.json";
}

// The TMDB key typed in Settings; the embedded default (the user's own key,
// sent by him) applies when this file is absent or empty.
std::string tmdb_key_path() {
	return platform::data_dir() + "tmdb_key.txt";
}

std::string profiles_path() {
	return platform::data_dir() + "profiles.txt";
}

std::string watched_path() {
	return platform::data_dir() + "watched.txt";
}

std::string hidden_path() {
	return platform::data_dir() + "hidden.txt";
}

// Likes / dislikes (v1.4.6): one id per line in likes.txt, "+id" liked,
// "-id" disliked, with an optional TAB-separated type ("movie"/"series").
std::string likes_path() {
	return platform::data_dir() + "likes.txt";
}

// Reminders / UI prefs / profile PINs / per-episode watched (v1.4.5).
std::string reminders_path() {
	return platform::data_dir() + "reminders.txt";
}

std::string ui_prefs_path() {
	return platform::data_dir() + "ui_prefs.txt";
}

std::string profile_pins_path() {
	return platform::data_dir() + "profile_pins.txt";
}

std::string watched_episodes_path() {
	return platform::data_dir() + "watched_episodes.txt";
}

// Smart autoplay prefs and last-working-stream memory (v1.4.0).
std::string autoplay_path() {
	return platform::data_dir() + "autoplay.txt";
}

std::string last_streams_path() {
	return platform::data_dir() + "last_streams.txt";
}

const int64_t LAST_STREAM_TTL_SECONDS = 7 * 24 * 3600; // Notflix reuses a working link for 7 days
const size_t LAST_STREAM_MAX = 100;

// Parses JSON on the worker thread (libraries can be several MB).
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

std::string capitalize(const std::string &s) {
	if (s.empty()) return s;
	std::string out = s;
	out[0] = (char)toupper((unsigned char)out[0]);
	return out;
}

// Splits one TAB-separated line (reminders.txt, profile_pins.txt,
// watched_episodes.txt). Always returns at least one field.
std::vector<std::string> split_tabs(const std::string &line) {
	std::vector<std::string> f;
	size_t s = 0;
	while (s <= line.size()) {
		const size_t t = line.find('\t', s);
		f.push_back(line.substr(s, t == std::string::npos ? t : t - s));
		if (t == std::string::npos) break;
		s = t + 1;
	}
	return f;
}

// Content types in the order they're offered: movie and series first, then A-Z.
void sort_types(std::vector<std::string> &types) {
	auto rank = [](const std::string &t) { return t == "movie" ? 0 : t == "series" ? 1 : 2; };
	std::sort(types.begin(), types.end(), [&](const std::string &a, const std::string &b) {
		return rank(a) != rank(b) ? rank(a) < rank(b) : a < b;
	});
}

} // namespace

Stremio &stremio() {
	static Stremio instance;
	return instance;
}

// --- plumbing -------------------------------------------------------------------

void Stremio::fetch_json(const std::string &url, std::function<void(bool, const Json &, const std::string &)> cb) {
	http::get(
			url,
			[cb](http::Response &res) {
				if (!res.error.empty()) return cb(false, Json(), res.error);
				auto json = std::static_pointer_cast<Json>(res.payload);
				if (!json) return cb(false, Json(), "HTTP " + std::to_string(res.status));
				cb(true, *json, "");
			},
			parse_on_worker);
}

void Stremio::fetch_json_retry(const std::string &url, std::function<void(bool, const Json &, const std::string &)> cb) {
	fetch_json(url, [this, url, cb](bool ok, const Json &json, const std::string &error) {
		if (ok) return cb(true, json, "");
		platform::log("fetch %s failed (%s), retrying once", urls::for_log(url).c_str(), error.c_str());
		fetch_json(url, cb);
	});
}

// APIResult envelope: {"result": ...} or {"error": {message, code}}.
static void unwrap(http::Response &res, const std::function<void(bool, const Json &, const std::string &)> &cb) {
	if (!res.error.empty()) return cb(false, Json(), res.error);
	auto json = std::static_pointer_cast<Json>(res.payload);
	if (!json || !json->is_object()) return cb(false, Json(), "unexpected response (HTTP " + std::to_string(res.status) + ")");
	if (json->has("error")) {
		const Json &e = (*json)["error"];
		return cb(false, Json(), e.is_object() ? e["message"].as_string("unknown error") : e.dump());
	}
	if (json->has("result")) return cb(true, (*json)["result"], "");
	cb(false, Json(), "malformed response");
}

void Stremio::call_api(const std::string &method, const Json &body, ApiCallback cb) {
	http::Request req;
	req.method = "POST";
	req.url = std::string(API_URL) + method;
	req.headers.push_back("Content-Type: application/json");
	req.body = body.dump();
	http::send(req, [cb](http::Response &res) { unwrap(res, cb); }, parse_on_worker);
}

void Stremio::call_link_api(const std::string &method, const std::string &query, ApiCallback cb) {
	http::get(std::string(LINK_API_URL) + method + "?" + query, [cb](http::Response &res) { unwrap(res, cb); },
			parse_on_worker);
}

// --- session ----------------------------------------------------------------------

void Stremio::init() {
	std::string text;
	if (platform::read_file(session_path(), text)) {
		Json s = Json::parse(text);
		if (s["authKey"].is_string()) {
			auth_key_ = s["authKey"].as_string();
			user_ = s["user"];
		}
	}
	platform::log("session: %s", logged_in() ? "signed in" : "signed out");
	// TMDB key: the one typed in Settings wins, else the embedded default
	// (the user's own key); empty = no TMDB rows, Cinemeta rows only.
	std::string key_text;
	const std::string stored = platform::read_file(tmdb_key_path(), key_text) ? key_text : "";
	std::string key = stored;
	key.erase(0, key.find_first_not_of(" \t\r\n"));
	key.erase(key.find_last_not_of(" \t\r\n") + 1);
	if (key.empty()) key = DEFAULT_TMDB_API_KEY;
	tmdb().set_api_key(key);
	platform::log("tmdb: %s", tmdb().has_key() ? "key set" : "no key (TMDB rows hidden)");
	// Local profiles / watched / hidden (v1.4.0): one id per line.
	if (platform::read_file(profiles_path(), text)) {
		const size_t nl = text.find('\n');
		profile_name_ = text.substr(0, nl);
		kids_profile_ = nl != std::string::npos && nl + 1 < text.size() && text[nl + 1] == '1';
		if (!profile_name_.empty()) profile_saved_ = true;
	}
	load_id_set(watched_path(), watched_);
	load_id_set(hidden_path(), hidden_);
	load_likes();
	// Reminders / UI prefs / profile PINs / per-episode watched (v1.4.5).
	load_reminders();
	load_ui_prefs();
	load_profile_pins();
	load_watched_episodes();
	// Smart autoplay prefs + last working stream per title (v1.4.0).
	load_autoplay();
	load_last_streams();
}

void Stremio::load_id_set(const std::string &path, std::set<std::string> &out) {
	std::string text;
	if (!platform::read_file(path, text)) return;
	size_t start = 0;
	while (start < text.size()) {
		const size_t end = text.find('\n', start);
		const std::string id = text.substr(start, end == std::string::npos ? end : end - start);
		if (!id.empty()) out.insert(id);
		if (end == std::string::npos) break;
		start = end + 1;
	}
}

void Stremio::save_id_set(const std::string &path, const std::set<std::string> &set) {
	std::string text;
	for (const std::string &id : set) text += id + "\n";
	platform::write_file(path, text);
}

void Stremio::set_profile(const std::string &name, bool kids) {
	profile_name_ = name.empty() ? "Perfil 1" : name;
	kids_profile_ = kids;
	profile_saved_ = true;
	platform::write_file(profiles_path(), profile_name_ + "\n" + (kids ? "1" : "0") + "\n");
	platform::log("profile: %s (%s)", profile_name_.c_str(), kids ? "KIDS" : "default");
}

void Stremio::toggle_watched(const std::string &id) {
	if (id.empty()) return;
	if (watched_.count(id)) watched_.erase(id);
	else watched_.insert(id);
	save_id_set(watched_path(), watched_);
}

void Stremio::hide_title(const std::string &id) {
	if (id.empty()) return;
	hidden_.insert(id);
	save_id_set(hidden_path(), hidden_);
}

// --- Likes / dislikes (v1.4.6) ------------------------------------------------
// likes.txt: "+<id>" liked, "-<id>" disliked, optional TAB type after the
// id. A line without a marker is read as a like (forward-compatible).
void Stremio::load_likes() {
	std::string text;
	if (!platform::read_file(likes_path(), text)) return;
	size_t start = 0;
	while (start < text.size()) {
		const size_t end = text.find('\n', start);
		const std::string line = text.substr(start, end == std::string::npos ? end : end - start);
		if (!line.empty()) {
			int state = 1;
			std::string rest = line;
			if (rest[0] == '+') rest.erase(0, 1);
			else if (rest[0] == '-') {
				state = -1;
				rest.erase(0, 1);
			}
			const std::vector<std::string> f = split_tabs(rest);
			if (!f.empty() && !f[0].empty()) likes_[f[0]] = { state, f.size() > 1 ? f[1] : "" };
		}
		if (end == std::string::npos) break;
		start = end + 1;
	}
}

void Stremio::save_likes() {
	std::string text;
	for (const auto &kv : likes_) {
		text += kv.second.first > 0 ? "+" : "-";
		text += kv.first;
		if (!kv.second.second.empty()) text += "\t" + kv.second.second;
		text += "\n";
	}
	platform::write_file(likes_path(), text);
}

int Stremio::like_state(const std::string &id) const {
	const auto it = likes_.find(id);
	return it == likes_.end() ? 0 : it->second.first;
}

void Stremio::toggle_like(const std::string &id, const std::string &type) {
	if (id.empty()) return;
	if (like_state(id) == 1) likes_.erase(id); // liked -> remove the like
	else likes_[id] = { 1, type };             // disliked / neither -> like (clears a dislike)
	save_likes();
	likes_rev++;
}

void Stremio::toggle_dislike(const std::string &id, const std::string &type) {
	if (id.empty()) return;
	if (like_state(id) == -1) likes_.erase(id); // disliked -> remove the dislike
	else likes_[id] = { -1, type };            // liked / neither -> dislike (clears a like)
	save_likes();
	likes_rev++;
}

std::vector<std::pair<std::string, std::string>> Stremio::liked_titles() const {
	std::vector<std::pair<std::string, std::string>> out;
	for (const auto &kv : likes_) {
		if (kv.second.first == 1) out.push_back({ kv.first, kv.second.second });
	}
	return out;
}

// --- Reminders / UI prefs / profile PINs / per-episode watched (v1.4.5) --------
// reminders.txt: id \t title \t date ("YYYY-MM-DD"), one line per reminder.
void Stremio::load_reminders() {
	std::string text;
	if (!platform::read_file(reminders_path(), text)) return;
	size_t start = 0;
	while (start < text.size()) {
		const size_t end = text.find('\n', start);
		const std::vector<std::string> f = split_tabs(text.substr(start, end == std::string::npos ? end : end - start));
		if (f.size() == 3 && !f[0].empty()) reminders_[f[0]] = { f[0], f[1], f[2] };
		if (end == std::string::npos) break;
		start = end + 1;
	}
}

void Stremio::save_reminders() {
	std::string text;
	for (const auto &kv : reminders_) text += kv.second.id + "\t" + kv.second.title + "\t" + kv.second.date + "\n";
	platform::write_file(reminders_path(), text);
}

void Stremio::toggle_reminder(const std::string &id, const std::string &title, const std::string &date) {
	if (id.empty()) return;
	if (reminders_.count(id)) reminders_.erase(id);
	else reminders_[id] = { id, title, date };
	save_reminders();
}

bool Stremio::has_reminder(const std::string &id) const {
	return reminders_.count(id) > 0;
}

std::string Stremio::today_date() const {
	const time_t now = time(nullptr);
	const struct tm *t = localtime(&now); // PS4 local time
	if (!t) return "";
	char buf[11];
	snprintf(buf, sizeof(buf), "%04d-%02d-%02d", t->tm_year + 1900, t->tm_mon + 1, t->tm_mday);
	return buf;
}

std::vector<Reminder> Stremio::reminders_today() const {
	const std::string today = today_date();
	std::vector<Reminder> out;
	for (const auto &kv : reminders_) {
		if (kv.second.date == today) out.push_back(kv.second);
	}
	return out;
}

// ui_prefs.txt: "card_size=1\ncard_open_delay_ms=0\nkids_age_limit=10\n".
void Stremio::load_ui_prefs() {
	std::string text;
	if (!platform::read_file(ui_prefs_path(), text)) return;
	auto value = [&](const std::string &key, int fallback) {
		const size_t i = text.find(key + "=");
		if (i == std::string::npos) return fallback;
		return atoi(text.c_str() + i + key.size() + 1);
	};
	card_size_ = value("card_size", 1);
	card_open_delay_ms_ = value("card_open_delay_ms", 0);
	kids_age_limit_ = value("kids_age_limit", 10);
	// Normalise anything an older/hand-edited file may hold.
	set_card_size(card_size_);
	set_card_open_delay_ms(card_open_delay_ms_);
	set_kids_age_limit(kids_age_limit_);
}

void Stremio::save_ui_prefs() {
	platform::write_file(ui_prefs_path(), "card_size=" + std::to_string(card_size_) +
			"\ncard_open_delay_ms=" + std::to_string(card_open_delay_ms_) +
			"\nkids_age_limit=" + std::to_string(kids_age_limit_) + "\n");
}

void Stremio::set_card_size(int v) {
	card_size_ = std::clamp(v, 0, 2);
	save_ui_prefs();
}

void Stremio::set_card_open_delay_ms(int v) {
	// Snap to the nearest of 0 / 250 / 500 (midpoints 125 and 375).
	card_open_delay_ms_ = v <= 125 ? 0 : v <= 375 ? 250 : 500;
	save_ui_prefs();
}

void Stremio::set_kids_age_limit(int v) {
	// Snap to the nearest of 7 / 10 / 13 / 16 (midpoints 8.5, 11.5, 14.5).
	kids_age_limit_ = v <= 8 ? 7 : v <= 11 ? 10 : v <= 14 ? 13 : 16;
	save_ui_prefs();
}

// profile_pins.txt: name \t 4-digit pin, one line per profile.
void Stremio::load_profile_pins() {
	std::string text;
	if (!platform::read_file(profile_pins_path(), text)) return;
	size_t start = 0;
	while (start < text.size()) {
		const size_t end = text.find('\n', start);
		const std::vector<std::string> f = split_tabs(text.substr(start, end == std::string::npos ? end : end - start));
		if (f.size() == 2 && !f[0].empty()) profile_pins_[f[0]] = f[1];
		if (end == std::string::npos) break;
		start = end + 1;
	}
}

void Stremio::save_profile_pins() {
	std::string text;
	for (const auto &kv : profile_pins_) text += kv.first + "\t" + kv.second + "\n";
	platform::write_file(profile_pins_path(), text);
}

std::string Stremio::profile_pin(const std::string &name) const {
	auto it = profile_pins_.find(name);
	return it == profile_pins_.end() ? std::string() : it->second;
}

void Stremio::set_profile_pin(const std::string &name, const std::string &pin) {
	if (name.empty()) return;
	if (pin.empty()) profile_pins_.erase(name);
	else profile_pins_[name] = pin;
	save_profile_pins();
}

// watched_episodes.txt: meta_id \t video_id, one line per episode.
void Stremio::load_watched_episodes() {
	std::string text;
	if (!platform::read_file(watched_episodes_path(), text)) return;
	size_t start = 0;
	while (start < text.size()) {
		const size_t end = text.find('\n', start);
		const std::vector<std::string> f = split_tabs(text.substr(start, end == std::string::npos ? end : end - start));
		if (f.size() == 2 && !f[0].empty() && !f[1].empty()) watched_episodes_.insert(f[0] + "\n" + f[1]);
		if (end == std::string::npos) break;
		start = end + 1;
	}
}

void Stremio::save_watched_episodes() {
	std::string text;
	for (const std::string &key : watched_episodes_) {
		const size_t nl = key.find('\n');
		text += key.substr(0, nl) + "\t" + key.substr(nl + 1) + "\n";
	}
	platform::write_file(watched_episodes_path(), text);
}

void Stremio::mark_series_watched(const std::string &meta_id, const std::vector<std::string> &video_ids) {
	if (meta_id.empty()) return;
	for (const std::string &vid : video_ids) {
		if (!vid.empty()) watched_episodes_.insert(meta_id + "\n" + vid);
	}
	save_watched_episodes();
}

bool Stremio::is_episode_watched(const std::string &meta_id, const std::string &video_id) const {
	return watched_episodes_.count(meta_id + "\n" + video_id) > 0;
}

int Stremio::episode_watched_count(const std::string &meta_id) const {
	int n = 0;
	const std::string prefix = meta_id + "\n";
	for (const std::string &key : watched_episodes_) {
		if (key.rfind(prefix, 0) == 0) n++;
	}
	return n;
}

// --- Smart autoplay (Notflix-style, v1.4.0) -------------------------------------------
// autoplay.txt: "language_first=1\nquality=1080\naudio=0\n".
void Stremio::load_autoplay() {
	std::string text;
	if (!platform::read_file(autoplay_path(), text)) return;
	auto value = [&](const std::string &key, int fallback) {
		const size_t i = text.find(key + "=");
		if (i == std::string::npos) return fallback;
		return atoi(text.c_str() + i + key.size() + 1);
	};
	autoplay_.language_first = value("language_first", 1) != 0;
	autoplay_.preferred_quality = value("quality", 1080);
	autoplay_.preferred_audio = value("audio", 0);
	if (autoplay_.preferred_quality != 1080 && autoplay_.preferred_quality != 720 && autoplay_.preferred_quality != 0) {
		autoplay_.preferred_quality = 1080;
	}
	if (autoplay_.preferred_audio != 0 && autoplay_.preferred_audio != 1) autoplay_.preferred_audio = 0;
}

void Stremio::save_autoplay_prefs() {
	platform::write_file(autoplay_path(), "language_first=" + std::to_string(autoplay_.language_first ? 1 : 0) +
			"\nquality=" + std::to_string(autoplay_.preferred_quality) +
			"\naudio=" + std::to_string(autoplay_.preferred_audio) + "\n");
}

void Stremio::set_autoplay_prefs(const AutoplayPrefs &prefs) {
	autoplay_ = prefs;
	save_autoplay_prefs();
}

// last_streams.txt, one per line:
// meta_id \t video_id \t info_hash \t url \t file_idx \t unix_seconds
// (info_hash for torrents, url for direct http streams).
void Stremio::load_last_streams() {
	std::string text;
	if (!platform::read_file(last_streams_path(), text)) return;
	const int64_t now = platform::unix_time();
	size_t start = 0;
	while (start < text.size()) {
		const size_t end = text.find('\n', start);
		const std::string line = text.substr(start, end == std::string::npos ? end : end - start);
		std::vector<std::string> f;
		size_t s = 0;
		while (s <= line.size()) {
			const size_t t = line.find('\t', s);
			f.push_back(line.substr(s, t == std::string::npos ? t : t - s));
			if (t == std::string::npos) break;
			s = t + 1;
		}
		if (f.size() == 6) {
			LastStream ls;
			ls.info_hash = f[2];
			ls.url = f[3];
			ls.file_idx = atoi(f[4].c_str());
			ls.saved_at = atoll(f[5].c_str());
			if (now - ls.saved_at < LAST_STREAM_TTL_SECONDS) last_streams_[f[0] + "\n" + f[1]] = ls;
		}
		if (end == std::string::npos) break;
		start = end + 1;
	}
}

void Stremio::save_last_streams() {
	const int64_t now = platform::unix_time();
	std::string text;
	size_t kept = 0;
	for (const auto &kv : last_streams_) {
		if (kept >= LAST_STREAM_MAX || now - kv.second.saved_at >= LAST_STREAM_TTL_SECONDS) continue;
		const size_t nl = kv.first.find('\n');
		text += kv.first.substr(0, nl) + "\t" + kv.first.substr(nl + 1) + "\t" + kv.second.info_hash + "\t" +
				kv.second.url + "\t" + std::to_string(kv.second.file_idx) + "\t" +
				std::to_string(kv.second.saved_at) + "\n";
		kept++;
	}
	platform::write_file(last_streams_path(), text);
}

void Stremio::record_last_stream(const std::string &meta_id, const std::string &video_id, const StreamItem &stream) {
	if (meta_id.empty() || video_id.empty()) return;
	LastStream ls;
	ls.info_hash = stream.info_hash;
	ls.url = stream.source == StreamItem::URL ? stream.url : "";
	ls.file_idx = stream.file_idx;
	if (ls.info_hash.empty() && ls.url.empty()) return; // nothing to remember it by
	ls.saved_at = platform::unix_time();
	last_streams_[meta_id + "\n" + video_id] = ls;
	save_last_streams();
}

std::vector<StreamItem> Stremio::autoplay_order(const std::string &meta_id, const std::string &video_id,
		const std::vector<StreamItem> &streams) const {
	// Same torrent file (or same direct URL) as a remembered stream?
	auto same_stream = [](const StreamItem &s, const LastStream &ls) {
		if (!ls.info_hash.empty() && s.source == StreamItem::TORRENT && s.info_hash == ls.info_hash) {
			return ls.file_idx < 0 || s.file_idx == ls.file_idx;
		}
		return !ls.url.empty() && s.source == StreamItem::URL && s.url == ls.url;
	};
	const std::vector<const StreamItem *> ranked = rank_streams(streams, autoplay_);
	std::vector<StreamItem> out;
	const auto remembered = last_streams_.find(meta_id + "\n" + video_id);
	if (remembered != last_streams_.end() &&
			platform::unix_time() - remembered->second.saved_at < LAST_STREAM_TTL_SECONDS) {
		for (const StreamItem *s : ranked) {
			if (same_stream(*s, remembered->second)) {
				out.push_back(*s);
				break;
			}
		}
	}
	for (const StreamItem *s : ranked) {
		bool dup = false;
		for (const StreamItem &o : out) {
			if (o.playable_url() == s->playable_url() && o.info_hash == s->info_hash && o.file_idx == s->file_idx) {
				dup = true;
				break;
			}
		}
		if (!dup) out.push_back(*s);
	}
	return out;
}

bool Stremio::tmdb_has_key() const {
	return tmdb().has_key();
}

std::string Stremio::tmdb_key() const {
	return tmdb().api_key();
}

void Stremio::set_tmdb_key(const std::string &key) {
	if (key.empty()) {
		platform::remove_file(tmdb_key_path()); // back to the embedded default
	} else {
		platform::write_file(tmdb_key_path(), key + "\n");
	}
	tmdb().set_api_key(key.empty() ? std::string(DEFAULT_TMDB_API_KEY) : key);
	platform::log("tmdb: %s", tmdb().has_key() ? "key set" : "no key (TMDB rows hidden)");
	if (addons_loaded_) load_board(); // TMDB rows appear / disappear at once
}

#if defined(STREMIO_DEV)
// Development builds: a sample session that never talks to an account.
void Stremio::start_demo() {
	demo_ = true;
	auth_key_ = "demo";
	user_ = Json::object();
	user_.set("email", "demo@example.com");
	auth_rev++;
	platform::log("demo mode (no account)");
}
#endif

// Public catalog (Popcorn style): the built-in Cinemeta + Torrentio
// manifests, fetched with the same manifest loop as the demo extras. No
// auth key, no Stremio API calls, nothing written to an account; the
// library only lives in memory for this session (push_library_item already
// returns early when not logged in).
void Stremio::start_public_catalog() {
	if (public_) return;
	public_ = true;
	library_.clear();
	library_loaded_ = true; // Home shows "Nothing to continue yet", not "Loading…"
	library_rev++;
	addons_.clear();
	pending_syncs_ = 1;
	add_extra_addons({ "https://v3-cinemeta.strem.io/manifest.json", "https://torrentio.strem.fun/manifest.json" },
			[this] {
				addons_loaded_ = true;
				after_sync();
			});
	platform::log("public catalog mode (no account)");
}

void Stremio::save_session() {
	if (demo_) return;
	Json s = Json::object();
	s.set("authKey", auth_key_).set("user", user_);
	platform::write_file(session_path(), s.dump());
}

void Stremio::apply_auth(const Json &result) {
	auth_key_ = result["authKey"].as_string();
	user_ = result["user"];
	save_session();
	auth_rev++;
}

void Stremio::logout() {
	stop_link_login();
	if (logged_in() && !demo_) {
		Json body = Json::object(); // best effort: invalidate the key server-side
		body.set("type", "Logout").set("authKey", auth_key_);
		call_api("logout", body, [](bool, const Json &, const std::string &) {});
	}
	auth_key_.clear();
	user_ = Json();
	gen_++;
	library_.clear();
	library_loaded_ = false;
	addons_.clear();
	addons_loaded_ = false;
	notifications_.clear();
	board_.clear();
	discover_ = Discover();
	discover_opened_ = false;
	discover_sources_.clear();
	if (!demo_) platform::remove_file(session_path());
	demo_ = false;
	public_ = false;
	auth_rev++;
	library_rev++;
	board_rev++;
}

// --- link (QR) login ----------------------------------------------------------------

void Stremio::start_link_login() {
	stop_link_login();
	const int gen = link_gen_;
	link_.active = true;
	link_.status = "Getting a code\xE2\x80\xA6";
	link_polling_ = true; // request in flight: update() must not restart it
	call_link_api("create", "type=Create", [this, gen](bool ok, const Json &result, const std::string &error) {
		if (gen != link_gen_) return;
		link_polling_ = false;
		platform::log("link create: %s", ok ? result["code"].as_string("?").c_str() : error.c_str());
		if (!ok || !result["code"].is_string()) {
			link_.status = ok ? "Unexpected link response" : error;
			link_.error = true;
			link_poll_in_ = 5; // retry
			link_.code.clear();
			return;
		}
		link_.code = result["code"].as_string();
		link_.link = result["link"].as_string("");
		link_.qr_url = result["qrcode"].as_string("");
		link_.status = "Waiting for you to approve the sign-in\xE2\x80\xA6";
		link_.error = false;
		link_age_ = 0;
		link_poll_in_ = LINK_POLL_SECONDS;
	});
}

void Stremio::stop_link_login() {
	link_gen_++;
	link_ = LinkLogin();
	link_polling_ = false;
}

void Stremio::update(double dt) {
	if (!link_.active) return;
	link_age_ += dt;
	link_poll_in_ -= dt;
	if (link_poll_in_ > 0 || link_polling_) return;
	if (link_.code.empty() || link_age_ > LINK_CODE_TTL_SECONDS) {
		start_link_login(); // first code failed, or this one expired
		return;
	}
	poll_link();
}

void Stremio::poll_link() {
	const int gen = link_gen_;
	link_polling_ = true;
	call_link_api("read", "type=Read&code=" + uri_encode(link_.code), [this, gen](bool ok, const Json &result, const std::string &) {
		if (gen != link_gen_) return;
		link_polling_ = false;
		link_poll_in_ = LINK_POLL_SECONDS;
		// Until the code is approved, `read` answers with an error: keep polling.
		if (!ok || !result["authKey"].is_string()) return;
		const std::string token = result["authKey"].as_string();
		stop_link_login();
		link_.status = "Signing in\xE2\x80\xA6";
		Json body = Json::object();
		body.set("type", "LoginWithToken").set("token", token);
		call_api("loginWithToken", body, [this](bool ok2, const Json &auth, const std::string &error) {
			if (!ok2 || !auth["authKey"].is_string()) {
				platform::log("loginWithToken failed: %s", error.c_str());
				start_link_login();
				link_.status = "Sign-in failed: " + error;
				link_.error = true;
				return;
			}
			apply_auth(auth);
			platform::log("signed in as %s", user_email().c_str());
		});
	});
}

// --- data ---------------------------------------------------------------------------

#if defined(STREMIO_DEV)
// Sample library for demo mode: in-progress items and a series watched long
// ago (so the real Cinemeta add-on reports new episodes for it).
static const char *DEMO_LIBRARY = R"([
 {"_id":"tt0903747","name":"Breaking Bad","type":"series","poster":"https://images.metahub.space/poster/medium/tt0903747/img","removed":false,"temp":false,"_mtime":"2026-10-05T20:00:00.000Z","state":{"video_id":"tt0903747:2:5","timeOffset":1200000,"duration":2820000,"lastWatched":"2026-10-05T20:00:00.000Z"}},
 {"_id":"tt15239678","name":"Dune: Part Two","type":"movie","poster":"https://images.metahub.space/poster/medium/tt15239678/img","removed":false,"temp":false,"_mtime":"2026-10-04T20:00:00.000Z","state":{"video_id":"tt15239678","timeOffset":5400000,"duration":9960000,"lastWatched":"2026-10-04T20:00:00.000Z"}},
 {"_id":"tt14452776","name":"The Bear","type":"series","poster":"https://images.metahub.space/poster/medium/tt14452776/img","removed":false,"temp":false,"_mtime":"2026-10-03T20:00:00.000Z","state":{"video_id":"tt14452776:2:3","timeOffset":0,"duration":0,"lastWatched":"2023-07-01T00:00:00.000Z"}}
])";
#endif

void Stremio::refresh() {
	if (!logged_in()) return;
#if defined(STREMIO_DEV)
	if (demo_) {
		pending_syncs_ = 1;
		library_.clear();
		const Json demo = Json::parse(DEMO_LIBRARY); // keep alive for the loop
		for (const Json &d : demo.elements()) {
			LibraryItem item = LibraryItem::from_json(d);
			library_[item.id] = item;
		}
		library_loaded_ = true;
		library_rev++;
		addons_.clear();
		add_extra_addons({ "https://v3-cinemeta.strem.io/manifest.json" }, [this] {
			addons_loaded_ = true;
			after_sync();
		});
		return;
	}
#endif
	pending_syncs_ = 2;
	sync_library();
	sync_addons();
}

void Stremio::sync_library() {
	const int gen = gen_;
	Json body = Json::object();
	body.set("authKey", auth_key_).set("collection", LIBRARY_COLLECTION).set("ids", Json::array()).set("all", true);
	call_api("datastoreGet", body, [this, gen](bool ok, const Json &result, const std::string &error) {
		if (gen != gen_) return;
		if (!ok) {
			library_error_ = error;
			platform::log("library sync failed: %s", error.c_str());
			// The API answers a revoked key with "Session does not exist".
			std::string e = error;
			for (char &c : e) c = (char)tolower((unsigned char)c);
			if (e.find("session") != std::string::npos || e.find("authkey") != std::string::npos) {
				logout(); // the key was revoked
				return;
			}
		} else {
			library_.clear();
			for (const Json &d : result.elements()) {
				if (d.is_object()) {
					LibraryItem item = LibraryItem::from_json(d);
					library_[item.id] = item;
				}
			}
			library_error_.clear();
			platform::log("library: %zu items", library_.size());
		}
		library_loaded_ = true;
		library_rev++;
		after_sync();
	});
}

void Stremio::sync_addons() {
	const int gen = gen_;
	Json body = Json::object();
	body.set("type", "AddonCollectionGet").set("authKey", auth_key_).set("update", true);
	call_api("addonCollectionGet", body, [this, gen](bool ok, const Json &result, const std::string &error) {
		if (gen != gen_) return;
		if (!ok) {
			addons_error_ = error;
			platform::log("add-ons sync failed: %s", error.c_str());
		} else {
			addons_.clear();
			addon_statuses_.clear();
			for (const Json &d : result["addons"].elements()) {
				if (!d.is_object()) continue;
				addons_.push_back(Addon::from_json(d));
				addon_statuses_.push_back({ addons_.back().name, true, "" });
			}
			addons_error_.clear();
			platform::log("add-ons: %zu", addons_.size());
		}
		auto done = [this, gen] {
			if (gen != gen_) return;
			addons_loaded_ = true;
			after_sync();
		};
		add_extra_addons({}, done);
	});
}

// Fetches `urls` plus, in dev builds, the add-ons in STREMIO_PS4_DEMO_ADDONS
// (comma-separated manifest URLs), used on top of the account's but never
// saved to it, and appends them to addons_ in that order, then calls `done`.
void Stremio::add_extra_addons(std::vector<std::string> urls, std::function<void()> done) {
#if defined(STREMIO_DEV)
	if (const char *env = getenv("STREMIO_PS4_DEMO_ADDONS")) {
		const std::string list = env;
		for (size_t start = 0; start < list.size();) {
			size_t end = list.find(',', start);
			if (end == std::string::npos) end = list.size();
			std::string u = list.substr(start, end - start);
			u.erase(0, u.find_first_not_of(' '));
			u.erase(u.find_last_not_of(' ') + 1);
			if (!u.empty()) urls.push_back(u);
			start = end + 1;
		}
	}
#endif
	if (urls.empty()) {
		done();
		return;
	}
	// One status row per manifest (shown in Settings): the name when the
	// manifest loaded, else the manifest host and the failure, so a dead
	// add-on is visible instead of silently missing from the app. Rows are
	// matched by host when an answer lands, so a second load (e.g. after
	// sign-in) can't make a still-flying answer write out of bounds.
	addon_statuses_.clear();
	for (const std::string &u : urls) {
		std::string host = urls::origin(u);
		const size_t scheme = host.find("://");
		if (scheme != std::string::npos) host.erase(0, scheme + 3);
		addon_statuses_.push_back({ host, false, "loading\xE2\x80\xA6" });
	}
	auto set_status = [this](const std::string &host, const std::string &name, bool loaded, const std::string &error) {
		for (auto &st : addon_statuses_) {
			if (st.name == host) {
				st = { name, loaded, error };
				return;
			}
		}
	};
	auto remaining = std::make_shared<int>((int)urls.size());
	auto loaded = std::make_shared<std::vector<std::pair<size_t, Addon>>>();
	for (size_t i = 0; i < urls.size(); i++) {
		const std::string url = urls[i];
		std::string host = urls::origin(url);
		const size_t scheme = host.find("://");
		if (scheme != std::string::npos) host.erase(0, scheme + 3);
		fetch_json_retry(url, [this, url, host, i, remaining, loaded, done, set_status](bool ok, const Json &manifest, const std::string &error) {
			if (ok) {
				Json d = Json::object();
				d.set("transportUrl", url).set("manifest", manifest);
				loaded->push_back({ i, Addon::from_json(d) });
				set_status(host, manifest["name"].as_string(host), true, "");
				platform::log("extra add-on: %s", urls::for_log(url).c_str());
			} else {
				set_status(host, host, false, error);
				platform::log("extra add-on %s failed: %s", urls::for_log(url).c_str(), error.c_str());
				if (demo_) addons_error_ = error;
			}
			if (--*remaining > 0) return;
			std::sort(loaded->begin(), loaded->end(), [](const auto &a, const auto &b) { return a.first < b.first; });
			for (auto &entry : *loaded) addons_.push_back(entry.second);
			done();
		});
	}
}

void Stremio::after_sync() {
	if (--pending_syncs_ > 0) return;
	load_board();
	discover_rebuild();
	pull_notifications();
}

// --- Continue watching ----------------------------------------------------------------

int Stremio::notification_count(const std::string &meta_id) const {
	auto it = notifications_.find(meta_id);
	return it == notifications_.end() ? 0 : it->second.count;
}

int64_t Stremio::cw_time(const LibraryItem &item) const {
	auto it = notifications_.find(item.id);
	return (it != notifications_.end() && it->second.count > 0) ? it->second.newest : item.mtime;
}

std::vector<const LibraryItem *> Stremio::continue_watching() const {
	std::vector<const LibraryItem *> items;
	for (const auto &kv : library_) {
		const LibraryItem &item = kv.second;
		if (!item.is_live() && (item.is_in_continue_watching() || notification_count(item.id) > 0)) {
			items.push_back(&item);
		}
	}
	std::sort(items.begin(), items.end(), [this](const LibraryItem *a, const LibraryItem *b) { return cw_time(*a) > cw_time(*b); });
	if (items.size() > CATALOG_PREVIEW_SIZE) items.resize(CATALOG_PREVIEW_SIZE);
	return items;
}

// --- Notifications: port of models/ctx/update_notifications.rs -------------------------

void Stremio::pull_notifications() {
	std::vector<const LibraryItem *> pull;
	for (const auto &kv : library_) {
		if (kv.second.should_pull_notifications()) pull.push_back(&kv.second);
	}
	std::sort(pull.begin(), pull.end(), [](const LibraryItem *a, const LibraryItem *b) { return a->mtime > b->mtime; });
	if (pull.empty()) return;

	// AggrRequest::CatalogsFiltered over `lastVideosIds` catalogs.
	auto results = std::make_shared<std::map<std::string, MetaItem>>();
	auto remaining = std::make_shared<int>(0);
	std::vector<std::string> urls;
	for (const Addon &addon : addons_) {
		for (const Catalog &cat : addon.catalogs) {
			if (!cat.are_extra_names_supported({ "lastVideosIds" })) continue;
			std::vector<std::string> ids;
			for (const LibraryItem *item : pull) {
				if (cat.type == item->type && addon.catalog_resource_supports(item->id, item->type) &&
						addon.manifest_supports(item->id, item->type)) {
					ids.push_back(item->id);
				}
			}
			if (ids.empty()) continue;
			const ExtraProp *prop = cat.extra_prop("lastVideosIds");
			const size_t limit = (size_t)std::min(prop ? prop->options_limit : 1, NOTIFICATION_ITEMS_COUNT);
			if (ids.size() > limit) ids.resize(limit);
			std::sort(ids.begin(), ids.end()); // stable order improves add-on caching
			std::string joined;
			for (size_t i = 0; i < ids.size(); i++) joined += (i ? "," : "") + ids[i];
			const std::string url = addon.resource_url("catalog", cat.type, cat.id, { { "lastVideosIds", joined } });
			if (!url.empty()) urls.push_back(url);
		}
	}
	*remaining = (int)urls.size();
	const int gen = gen_;
	for (const std::string &url : urls) {
		fetch_json(url, [this, gen, results, remaining](bool ok, const Json &json, const std::string &) {
			if (gen != gen_) return;
			std::vector<MetaItem> metas;
			if (ok && metas_from_response(json, metas)) {
				for (MetaItem &m : metas) {
					if (!m.videos.empty() && !results->count(m.id)) (*results)[m.id] = m;
				}
			}
			if (--*remaining > 0) return;
			// Videos released after the item was last watched (and not in the future).
			const int64_t now = platform::unix_time();
			notifications_.clear();
			for (const auto &kv : library_) {
				const LibraryItem &item = kv.second;
				auto it = results->find(item.id);
				if (!item.should_pull_notifications() || it == results->end() || item.last_watched == 0) continue;
				Notif n;
				std::vector<std::string> seen;
				for (const Video &v : it->second.videos) {
					if (v.released > 0 && item.last_watched < v.released && v.released <= now &&
							std::find(seen.begin(), seen.end(), v.id) == seen.end()) {
						seen.push_back(v.id);
						n.count++;
						n.newest = std::max(n.newest, v.released);
					}
				}
				if (n.count > 0) notifications_[item.id] = n;
			}
			platform::log("notifications: %zu items with new episodes", notifications_.size());
			notifications_rev++;
		});
	}
}

// --- Board: port of models/catalogs_with_extra.rs with no extra --------------------------

void Stremio::load_board() {
	board_.clear();
	for (const Addon &addon : addons_) {
		for (const Catalog &cat : addon.catalogs) {
			if (!cat.are_extra_names_supported({})) continue;
			const std::string url = addon.resource_url("catalog", cat.type, cat.id);
			if (url.empty()) continue;
			BoardRow row;
			row.title = (cat.name.empty() ? cat.id : cat.name) + " - " + capitalize(cat.type);
			row.url = url;
			board_.push_back(row);
		}
	}
	// TMDB rows (Notflix-style): only with the user's API key.
	if (tmdb().has_key()) load_tmdb_rows();
	// Cinemeta genre rows: no key needed (genre extra on the top catalogs).
	load_cinemeta_genre_rows();
	board_rev++;
	const int gen = gen_;
	fetch_rows(board_, board_rev, [this, gen] { return gen == gen_; });
}

// TMDB rows: one placeholder row per list, filled by its own fetch (their
// url stays empty so fetch_rows skips them). The genre names are fetched
// first, so to_meta() can resolve the genre ids of every list item.
void Stremio::load_tmdb_rows() {
	const int gen = ++tmdb_gen_;
	if (tmdb().genres_loaded()) {
		load_tmdb_lists(gen);
		return;
	}
	tmdb().fetch_genres([this, gen](bool ok, const std::vector<std::pair<int, std::string>> &genres, const std::string &) {
		if (gen != tmdb_gen_) return;
		if (ok) tmdb().set_genre_names(genres);
		load_tmdb_lists(gen);
	});
}

void Stremio::load_tmdb_lists(int gen) {
	struct Def {
		const char *title, *path;
		bool top10;
	};
	static const Def defs[] = {
		{ "Em alta", "trending/movie/day", false },
		{ "Top 10 Filmes no Brasil Hoje", "trending/movie/day", true },
		{ "Top 10 Séries no Brasil Hoje", "trending/tv/day", true },
		{ "Populares", "movie/popular", false },
		{ "Bem avaliados", "movie/top_rated", false },
		{ "Lançamentos", "movie/now_playing", false },
		{ "Séries em alta", "trending/tv/day", false },
	};
	for (const Def &d : defs) {
		BoardRow row;
		row.title = d.title; // url empty: filled by fetch_tmdb_list_row
		row.top10 = d.top10;
		board_.push_back(row);
		fetch_tmdb_list_row(d.title, d.path, "", d.top10, gen);
	}
	// Genre rows (TMDB id -> pt-BR row title); only those the API
	// actually returns get a row (or all of them when the genre list
	// failed to load — the titles are hardcoded pt-BR).
	static const std::pair<int, const char *> wanted[] = {
		{ 28, "Ação" }, { 35, "Comédia" }, { 18, "Drama" }, { 27, "Terror" },
		{ 878, "Ficção científica" }, { 10749, "Romance" }, { 16, "Animação" }, { 53, "Suspense" },
	};
	for (const auto &w : wanted) {
		if (tmdb().genres_loaded() && !tmdb().has_genre(w.first)) continue;
		BoardRow row;
		row.title = w.second; // url empty: filled by fetch_tmdb_list_row
		board_.push_back(row);
		board_rev++;
		fetch_tmdb_list_row(w.second, "discover/movie", "with_genres=" + std::to_string(w.first), false, gen);
	}
}

void Stremio::fetch_tmdb_list_row(const std::string &title, const std::string &path, const std::string &extra,
		bool top10, int gen) {
	tmdb().fetch_list(path, extra, [this, title, top10, gen](bool ok, const std::vector<TmdbItem> &items, const std::string &error) {
		if (gen != tmdb_gen_) return; // a newer board rebuild superseded this
		for (BoardRow &row : board_) {
			if (row.title != title) continue;
			row.loading = false;
			row.top10 = top10; // the rank is drawn as a giant number, not a badge
			if (ok) {
				std::vector<MetaItem> metas;
				for (size_t i = 0; i < items.size() && metas.size() < BOARD_ROW_SIZE; i++) {
					metas.push_back(tmdb().to_meta(items[i]));
				}
				if (top10 && metas.size() > 10) metas.resize(10);
				row.items = std::move(metas);
			} else {
				row.error = error;
			}
			break;
		}
		board_rev++;
	});
}

// Cinemeta genre rows (no key): the top movie catalog supports the `genre`
// extra, so one row per genre, e.g. "Ação — Filmes".
void Stremio::load_cinemeta_genre_rows() {
	for (const Addon &addon : addons_) {
		if (addon.id != "com.linvo.cinemeta") continue;
		for (const Catalog &cat : addon.catalogs) {
			if (cat.type != "movie" || cat.id != "top") continue;
			static const std::pair<const char *, const char *> genres[] = {
				{ "Action", "Ação" }, { "Comedy", "Comédia" }, { "Drama", "Drama" }, { "Horror", "Terror" },
				{ "Sci-Fi", "Ficção científica" }, { "Romance", "Romance" }, { "Animation", "Animação" },
				{ "Thriller", "Suspense" },
			};
			for (const auto &g : genres) {
				const std::string url = addon.resource_url("catalog", "movie", "top", { { "genre", g.first } });
				if (url.empty()) continue;
				BoardRow row;
				row.title = std::string(g.second) + " — Filmes";
				row.url = url;
				board_.push_back(row);
			}
		}
	}
}

void Stremio::fetch_rows(std::vector<BoardRow> &rows, int &rev, std::function<bool()> current) {
	for (size_t i = 0; i < rows.size(); i++) {
		if (rows[i].url.empty()) continue; // TMDB rows: filled by their own fetch
		fetch_json(rows[i].url, [&rows, &rev, current, i](bool ok, const Json &json, const std::string &error) {
			if (!current() || i >= rows.size()) return;
			BoardRow &row = rows[i];
			row.loading = false;
			std::vector<MetaItem> metas;
			if (ok && metas_from_response(json, metas)) {
				if (metas.size() > BOARD_ROW_SIZE) metas.resize(BOARD_ROW_SIZE);
				row.items = std::move(metas);
			} else {
				row.error = ok ? "unexpected catalog response" : error;
			}
			rev++;
		});
	}
}

// --- Search (models/catalogs_with_extra.rs) ---------------------------------------------

void Stremio::search(const std::string &query) {
	search_query_ = query;
	search_.clear();
	const int gen = ++search_gen_;
	search_rev++;
	if (query.empty()) return;
	for (const Addon &addon : addons_) {
		for (const Catalog &cat : addon.catalogs) {
			if (!cat.are_extra_names_supported({ "search" })) continue;
			const std::string url = addon.resource_url("catalog", cat.type, cat.id, { { "search", query } });
			if (url.empty()) continue;
			BoardRow row;
			row.title = (cat.name.empty() ? addon.name : cat.name) + " - " + capitalize(cat.type);
			row.url = url;
			search_.push_back(row);
		}
	}
	fetch_rows(search_, search_rev, [this, gen] { return gen == search_gen_; });
}

// --- Discover (models/catalog_with_filters.rs) ------------------------------------------

namespace {

const size_t DISCOVER_MAX_ITEMS = 1000;

// Discover can show a catalog when each extra it requires has options to
// pick from (stremio-core: the catalog supports its default required extra).
bool discoverable(const Addon &addon, const Catalog &cat) {
	for (const ExtraProp &e : cat.extra) {
		if (e.is_required && e.options.empty()) return false;
	}
	return !addon.resource_url("catalog", cat.type, cat.id).empty();
}

// The extra offered as Discover's filter row: the first one with options.
const ExtraProp *discover_filter(const Catalog &cat) {
	for (const ExtraProp &e : cat.extra) {
		if (!e.options.empty()) return &e;
	}
	return nullptr;
}

} // namespace

void Stremio::discover_open() {
	if (discover_opened_) return;
	discover_opened_ = true;
	discover_rebuild();
}

std::string Stremio::discover_catalog_key() const {
	if (discover_.catalog >= (int)discover_sources_.size()) return "";
	const auto &src = discover_sources_[discover_.catalog];
	if (src.first >= addons_.size() || src.second >= addons_[src.first].catalogs.size()) return "";
	const Addon &addon = addons_[src.first];
	const Catalog &cat = addon.catalogs[src.second];
	return addon.transport_url + " " + cat.type + " " + cat.id;
}

// The type's catalogs (the one matching `catalog_key` selected, if any) and
// the selected catalog's filter options.
void Stremio::discover_lists(const std::string &catalog_key) {
	Discover &d = discover_;
	discover_sources_.clear();
	std::vector<std::string> names;
	for (size_t a = 0; a < addons_.size(); a++) {
		for (size_t c = 0; c < addons_[a].catalogs.size(); c++) {
			const Catalog &cat = addons_[a].catalogs[c];
			if (cat.type != d.type || !discoverable(addons_[a], cat)) continue;
			discover_sources_.push_back({ a, c });
			names.push_back(cat.name.empty() ? cat.id : cat.name);
		}
	}
	// Two add-ons' "Popular": name the add-on.
	d.catalogs.clear();
	for (size_t i = 0; i < names.size(); i++) {
		const bool shared = std::count(names.begin(), names.end(), names[i]) > 1;
		d.catalogs.push_back(shared ? names[i] + " (" + addons_[discover_sources_[i].first].name + ")" : names[i]);
	}
	d.catalog = std::clamp(d.catalog, 0, std::max(0, (int)d.catalogs.size() - 1));
	for (int i = 0; i < (int)discover_sources_.size(); i++) {
		const Addon &addon = addons_[discover_sources_[i].first];
		const Catalog &cat = addon.catalogs[discover_sources_[i].second];
		if (addon.transport_url + " " + cat.type + " " + cat.id == catalog_key) d.catalog = i;
	}

	// "All" (unless the filter is required), then the options.
	d.filter_options.clear();
	if (!discover_sources_.empty()) {
		const Catalog &cat = addons_[discover_sources_[d.catalog].first].catalogs[discover_sources_[d.catalog].second];
		if (const ExtraProp *f = discover_filter(cat)) {
			if (!f->is_required) d.filter_options.push_back("");
			d.filter_options.insert(d.filter_options.end(), f->options.begin(), f->options.end());
		}
	}
	if (std::find(d.filter_options.begin(), d.filter_options.end(), d.filter) == d.filter_options.end()) {
		d.filter = d.filter_options.empty() ? "" : d.filter_options[0];
	}
}

// After an add-on sync: the lists again, reloading only if the selected
// catalog or filter is gone.
void Stremio::discover_rebuild() {
	if (!discover_opened_) return;
	Discover &d = discover_;
	const std::string key = discover_catalog_key(), filter = d.filter;
	d.types.clear();
	for (const Addon &addon : addons_) {
		for (const Catalog &cat : addon.catalogs) {
			if (discoverable(addon, cat) && std::find(d.types.begin(), d.types.end(), cat.type) == d.types.end()) {
				d.types.push_back(cat.type);
			}
		}
	}
	sort_types(d.types);
	if (std::find(d.types.begin(), d.types.end(), d.type) == d.types.end()) {
		d.type = d.types.empty() ? "" : d.types[0];
	}
	discover_lists(key);
	if (discover_catalog_key() != key || d.filter != filter || (d.items.empty() && !d.loading)) {
		d.items.clear();
		discover_fetch(false);
	}
	discover_rev++;
}

void Stremio::discover_select(const std::string &type, int catalog, const std::string &filter) {
	Discover &d = discover_;
	d.type = type;
	d.catalog = catalog;
	d.filter = filter;
	discover_lists("");
	d.items.clear();
	discover_fetch(false);
}

void Stremio::discover_load_more() {
	if (!discover_.loading && discover_.has_more) discover_fetch(true);
}

void Stremio::discover_fetch(bool next_page) {
	Discover &d = discover_;
	const int gen = ++discover_gen_, session = gen_;
	d.error.clear();
	d.has_more = false;
	d.loading = false;
	discover_rev++;
	const std::string key = discover_catalog_key();
	if (key.empty()) return; // no catalogs (yet)
	const Addon &addon = addons_[discover_sources_[d.catalog].first];
	const Catalog &cat = addon.catalogs[discover_sources_[d.catalog].second];
	const ExtraProp *filter = discover_filter(cat);
	std::vector<std::pair<std::string, std::string>> extra;
	for (const ExtraProp &e : cat.extra) {
		if (filter && e.name == filter->name) {
			if (!d.filter.empty()) extra.push_back({ e.name, d.filter });
		} else if (e.is_required) {
			extra.push_back({ e.name, e.options[0] });
		}
	}
	if (next_page) extra.push_back({ "skip", std::to_string(d.items.size()) });
	const bool pages = cat.extra_prop("skip") != nullptr;
	d.loading = true;
	fetch_json(addon.resource_url("catalog", cat.type, cat.id, extra),
			[this, gen, session, pages](bool ok, const Json &json, const std::string &error) {
				if (gen != discover_gen_ || session != gen_) return;
				Discover &d = discover_;
				d.loading = false;
				std::vector<MetaItem> metas;
				if (ok && metas_from_response(json, metas)) {
					size_t added = 0;
					for (MetaItem &m : metas) { // pages can repeat titles
						if (d.items.size() >= DISCOVER_MAX_ITEMS) break;
						if (std::any_of(d.items.begin(), d.items.end(), [&](const MetaItem &i) { return i.id == m.id; })) continue;
						d.items.push_back(std::move(m));
						added++;
					}
					d.has_more = pages && added > 0 && d.items.size() < DISCOVER_MAX_ITEMS;
				} else {
					d.error = ok ? "unexpected catalog response" : error;
				}
				discover_rev++;
			});
}

// --- Meta details & streams (models/meta_details.rs) -----------------------------------

const LibraryItem *Stremio::library_item(const std::string &id) const {
	auto it = library_.find(id);
	return it == library_.end() ? nullptr : &it->second;
}

std::vector<const LibraryItem *> Stremio::library(const std::string &type, LibrarySort sort) const {
	std::vector<const LibraryItem *> items;
	for (const auto &kv : library_) {
		if (!kv.second.removed && (type.empty() || kv.second.type == type)) items.push_back(&kv.second);
	}
	auto lower = [](std::string s) {
		for (char &c : s) c = (char)tolower((unsigned char)c);
		return s;
	};
	std::map<const LibraryItem *, std::string> names; // sort keys, lowercased once
	for (const LibraryItem *item : items) names[item] = lower(item->name);
	std::stable_sort(items.begin(), items.end(), [&](const LibraryItem *a, const LibraryItem *b) {
		switch (sort) {
		case LibrarySort::LAST_WATCHED:
			if (a->last_watched != b->last_watched) return a->last_watched > b->last_watched;
			break;
		case LibrarySort::TIMES_WATCHED:
			if (a->times_watched != b->times_watched) return a->times_watched > b->times_watched;
			break;
		case LibrarySort::NAME:
			break;
		}
		return names[a] < names[b];
	});
	return items;
}

std::vector<std::string> Stremio::library_types() const {
	std::vector<std::string> types;
	for (const auto &kv : library_) {
		const LibraryItem &item = kv.second;
		if (!item.removed && !item.type.empty() && std::find(types.begin(), types.end(), item.type) == types.end()) {
			types.push_back(item.type);
		}
	}
	sort_types(types);
	return types;
}

bool Stremio::in_library(const std::string &id) const {
	const LibraryItem *item = library_item(id);
	return item && !item->removed;
}

void Stremio::add_to_library(const MetaItem &meta) {
	LibraryItem item;
	if (const LibraryItem *existing = library_item(meta.id)) { // LibraryItem::from((meta, item)): keeps the state
		item = *existing;
		if (!meta.name.empty()) item.name = meta.name;
		if (!meta.type.empty()) item.type = meta.type;
		if (!meta.poster.empty()) item.poster = meta.poster;
	} else {
		item = LibraryItem::from_meta(meta, platform::unix_time());
	}
	item.removed = false;
	item.temp = false;
	push_library_item(item);
}

void Stremio::remove_from_library(const std::string &id) {
	const LibraryItem *existing = library_item(id);
	if (!existing || existing->removed) return;
	LibraryItem item = *existing;
	item.removed = true;
	push_library_item(item);
}

void Stremio::request_meta(const std::string &type, const std::string &id, MetaCallback cb) {
	auto candidates = std::make_shared<std::vector<std::string>>();
	for (const Addon &addon : addons_) {
		if (addon.is_resource_supported("meta", type, id)) {
			const std::string url = addon.resource_url("meta", type, id);
			if (!url.empty()) candidates->push_back(url);
		}
	}
	// Try add-ons in order until one answers with a meta.
	auto attempt = std::make_shared<std::function<void(size_t, std::string)>>();
	const int gen = gen_;
	*attempt = [this, candidates, attempt, cb, gen](size_t i, std::string last_error) {
		if (i >= candidates->size()) {
			cb(false, MetaItem(), last_error.empty() ? "No add-on can show details for this title" : last_error);
			return;
		}
		fetch_json_retry((*candidates)[i], [this, candidates, attempt, cb, gen, i](bool ok, const Json &json, const std::string &error) {
			if (gen != gen_) return;
			if (ok && json["meta"].is_object()) {
				cb(true, MetaItem::from_json(json["meta"]), "");
			} else {
				(*attempt)(i + 1, ok ? "unexpected meta response" : error);
			}
		});
	};
	(*attempt)(0, "");
}

bool Stremio::stream_addon_loaded() const {
	for (const Addon &addon : addons_) {
		if (addon.is_resource_supported("stream", "movie", "tt0000000")) return true;
	}
	return false;
}

void Stremio::request_streams(const std::string &type, const std::string &video_id, StreamsCallback on_addon,
		std::function<void()> on_done) {
	std::vector<const Addon *> pending;
	for (const Addon &addon : addons_) {
		if (addon.is_resource_supported("stream", type, video_id) && !addon.resource_url("stream", type, video_id).empty()) {
			pending.push_back(&addon);
		}
	}
	last_streams_received_ = 0;
	last_streams_playable_ = 0;
	last_streams_answered_ = 0;
	if (pending.empty()) {
		last_streams_error_ = "No add-on in this catalog provides streams for this title.";
		on_done();
		return;
	}
	last_streams_error_.clear();
	auto remaining = std::make_shared<int>((int)pending.size());
	const int gen = gen_;
	for (const Addon *addon : pending) {
		const std::string name = addon->name;
		fetch_json_retry(addon->resource_url("stream", type, video_id), [this, gen, name, remaining, on_addon, on_done](bool ok, const Json &json, const std::string &error) {
			// Every path counts down: the old early return left `remaining`
			// stuck above zero when the session changed mid-flight, so
			// on_done never fired and the details screen sat on
			// "Finding streams…" forever with an empty list.
			auto finish = [&] {
				if (--*remaining == 0) on_done();
			};
			if (gen != gen_) return finish();
			std::vector<StreamItem> streams;
			std::string err = error;
			if (ok && json["streams"].is_array()) {
				for (const Json &st : json["streams"].elements()) {
					if (st.is_object()) streams.push_back(StreamItem::from_json(st, name));
				}
			} else if (ok) {
				err = "unexpected streams response";
			}
			// Diagnostics for the details screen: how many streams arrived
			// and how many are playable, per add-on answer.
			last_streams_received_ += (int)streams.size();
			for (const StreamItem &s : streams) {
				if (!s.playable_url().empty()) last_streams_playable_++;
			}
			if (ok) last_streams_answered_++;
			if (!err.empty()) {
				if (!last_streams_error_.empty()) last_streams_error_ += "; ";
				last_streams_error_ += name + ": " + err;
			}
			on_addon(name, streams, err);
			finish();
		});
	}
}

// --- "Test torrent" (Settings) -------------------------------------------------------
// Stage A: the Torrentio manifest (re-fetched when it never loaded, which
// used to leave the stream list empty with no way to recover short of
// restarting the app). Stage B: a real stream request for a known title.
void Stremio::run_torrent_test() {
	if (torrent_test_running_) return;
	torrent_test_running_ = true;
	torrent_test_lines_.clear();
	const Addon *torrentio = nullptr;
	for (const Addon &a : addons_) {
		if (a.id == "com.stremio.torrentio.addon") torrentio = &a;
	}
	if (torrentio) {
		torrent_test_lines_.push_back("Torrentio manifest: loaded");
		run_torrent_test_streams();
		return;
	}
	torrent_test_lines_.push_back("Torrentio manifest: missing — fetching it now…");
	const std::string url = "https://torrentio.strem.fun/manifest.json";
	fetch_json_retry(url, [this, url](bool ok, const Json &manifest, const std::string &error) {
		if (!ok) {
			torrent_test_lines_.push_back("Manifest: FAILED — " + error);
			torrent_test_running_ = false;
			return;
		}
		Json d = Json::object();
		d.set("transportUrl", url).set("manifest", manifest);
		addons_.push_back(Addon::from_json(d));
		for (auto &st : addon_statuses_) {
			if (st.name == "torrentio.strem.fun") st = { "Torrentio", true, "" };
		}
		torrent_test_lines_.push_back("Manifest: loaded (was missing)");
		run_torrent_test_streams();
	});
}

void Stremio::run_torrent_test_streams() {
	torrent_test_lines_.push_back("Requesting streams for tt0111161…");
	request_streams("movie", "tt0111161",
			[this](const std::string &addon, std::vector<StreamItem> &streams, const std::string &error) {
				if (!error.empty()) {
					torrent_test_lines_.push_back(addon + ": FAILED — " + error);
					return;
				}
				int playable = 0;
				for (const StreamItem &s : streams) {
					if (!s.playable_url().empty()) playable++;
				}
				torrent_test_lines_.push_back(
						addon + ": " + std::to_string(streams.size()) + " streams, " + std::to_string(playable) + " playable");
			},
			[this] {
				if (!last_streams_error_.empty()) {
					torrent_test_lines_.push_back("Result: FAILED — " + last_streams_error_);
				} else if (last_streams_received_ == 0) {
					torrent_test_lines_.push_back("Result: Torrentio answered but returned 0 streams");
				} else {
					torrent_test_lines_.push_back("Result: torrent OK — " + std::to_string(last_streams_playable_) +
							" playable streams");
				}
				torrent_test_running_ = false;
			});
}

void Stremio::request_subtitles(const std::string &type, const std::string &video_id, const StreamItem *stream,
		SubtitlesCallback on_addon) {
	std::vector<std::pair<std::string, std::string>> extra;
	if (stream) {
		if (!stream->filename.empty()) extra.push_back({ "filename", stream->filename });
		if (stream->video_size > 0) extra.push_back({ "videoSize", std::to_string(stream->video_size) });
		if (!stream->video_hash.empty()) extra.push_back({ "videoHash", stream->video_hash });
	}
	const int gen = gen_;
	for (const Addon &addon : addons_) {
		if (!addon.is_resource_supported("subtitles", type, video_id)) continue;
		const std::string url = addon.resource_url("subtitles", type, video_id, extra);
		if (url.empty()) continue;
		const std::string name = addon.name;
		fetch_json(url, [this, gen, name, on_addon](bool ok, const Json &json, const std::string &) {
			if (gen != gen_ || !ok || !json["subtitles"].is_array()) return;
			std::vector<SubtitleItem> subs;
			for (const Json &j : json["subtitles"].elements()) {
				if (j.is_object() && j["url"].is_string()) subs.push_back(SubtitleItem::from_json(j, name));
			}
			on_addon(subs);
		});
	}
}

// --- Player session: library parts of models/player.rs ----------------------------------

namespace {
const double PUSH_TO_LIBRARY_EVERY_SECONDS = 90.0; // PUSH_TO_LIBRARY_EVERY
const double WATCHED_THRESHOLD_COEF = 0.7;
const double CREDITS_THRESHOLD_COEF = 0.9;
} // namespace

int64_t Stremio::player_start(const std::string &meta_id, const std::string &video_id, const MetaItem *meta) {
	const LibraryItem *existing = library_item(meta_id);
	if (existing) {
		player_item_ = *existing;
	} else if (meta) {
		player_item_ = LibraryItem::from_meta(*meta, platform::unix_time());
	} else {
		player_active_ = false;
		return 0;
	}
	player_active_ = true;
	player_video_id_ = video_id;
	player_has_meta_ = meta != nullptr;
	if (meta) player_meta_ = *meta;
	player_last_push_ = platform::now();
	return (player_item_.video_id == video_id && player_item_.time_offset > 0) ? player_item_.time_offset : 0;
}

// ActionPlayer::TimeChanged
void Stremio::player_time_changed(int64_t time_ms, int64_t duration_ms) {
	if (!player_active_) return;
	LibraryItem &item = player_item_;
	const std::string video_id = item.is_live() ? item.id : player_video_id_;
	item.last_watched = platform::unix_time();
	if (item.video_id != video_id) {
		// A different video (e.g. the next episode) restarts the per-video counters.
		item.video_id = video_id;
		item.overall_time_watched += item.time_watched;
		item.time_watched = 0;
		item.flagged_watched = 0;
	} else {
		const int64_t watched = std::max<int64_t>(0, time_ms - item.time_offset);
		item.time_watched += watched;
		item.overall_time_watched += watched;
	}
	if (time_ms > item.time_offset) {
		item.time_offset = time_ms;
		item.duration = duration_ms;
	}
	if (!item.is_live() && item.flagged_watched == 0 && item.duration > 0 &&
			item.time_watched > item.duration * WATCHED_THRESHOLD_COEF) {
		item.flagged_watched = 1;
		item.times_watched++;
	}
	if (item.temp && item.times_watched == 0) item.removed = true;
	if (item.removed) item.temp = true;
	player_push_throttled();
}

// ActionPlayer::Seek: moves the offset but doesn't count as watching.
void Stremio::player_seeked(int64_t time_ms, int64_t duration_ms) {
	if (!player_active_) return;
	player_item_.last_watched = platform::unix_time();
	player_item_.time_offset = time_ms;
	player_item_.duration = duration_ms;
	player_push_throttled();
}

// Action::Unload: final state, including moving past the credits to the next
// episode (item_state_update), always pushed.
void Stremio::player_stop() {
	if (!player_active_) return;
	LibraryItem &item = player_item_;
	if (item.is_live()) {
		item.time_offset = 0;
		item.video_id = item.id;
	} else if (item.duration > 0 && item.time_offset > item.duration * CREDITS_THRESHOLD_COEF) {
		item.time_offset = 0;
		const Video *next = player_has_meta_ ? player_meta_.next_video(player_video_id_, platform::unix_time()) : nullptr;
		if (next) { // LibraryItem::advance_to_video
			item.video_id = next->id;
			item.overall_time_watched += item.time_watched;
			item.time_watched = 0;
			item.flagged_watched = 0;
			item.time_offset = 1;
		}
	}
	push_library_item(item);
	player_active_ = false;
}

void Stremio::player_push_throttled() {
	if (platform::now() - player_last_push_ >= PUSH_TO_LIBRARY_EVERY_SECONDS) {
		player_last_push_ = platform::now();
		push_library_item(player_item_);
	}
}

// Internal::UpdateLibraryItem + push_items_to_api (DatastoreCommand::Put).
void Stremio::push_library_item(LibraryItem item) {
	item.mtime = platform::unix_time();
	library_[item.id] = item;
	library_rev++;
	if (demo_ || !logged_in()) return; // demo mode never writes to an account
	Json changes = Json::array();
	changes.push(item.to_json());
	Json body = Json::object();
	body.set("authKey", auth_key_).set("collection", LIBRARY_COLLECTION).set("changes", changes);
	call_api("datastorePut", body, [](bool ok, const Json &, const std::string &error) {
		if (!ok) platform::log("couldn't save watch progress: %s", error.c_str());
	});
}
