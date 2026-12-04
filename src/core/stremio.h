// The app-facing Stremio facade: session, link (QR) login, library, add-ons,
// Continue Watching, new-episode notifications and the catalog board.
// A C++ port of the parts of stremio-core the app needs.
//
// Network results arrive on the main thread (http::poll). Screens read the
// public state each frame and compare the *_rev counters to notice changes.
#pragma once

#include "autoplay.h"
#include "json.h"
#include "models.h"

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

struct BoardRow {
	std::string title, url;
	std::vector<MetaItem> items;
	bool loading = true;
	std::string error;
	bool top10 = false; // Notflix-style row: giant outlined rank numbers
};

// Discover (stremio-core CatalogWithFilters): one add-on catalog at a time,
// picked by type, catalog and its filter (genre, year...), loaded a page at
// a time.
struct Discover {
	std::vector<std::string> types;          // movie and series first, then A-Z
	std::string type;
	std::vector<std::string> catalogs;       // the type's catalogs (names)
	int catalog = 0;
	std::vector<std::string> filter_options; // the catalog's genres, years...; "" = All
	std::string filter;
	std::vector<MetaItem> items;
	bool loading = false, has_more = false;
	std::string error;
};

struct LinkLogin {
	bool active = false;
	std::string code, link, qr_url;
	std::string status;
	bool error = false;
};

// One add-on manifest load: what the Settings screen shows, so a failed
// Torrentio manifest is visible instead of a silently empty stream list.
struct AddonStatus {
	std::string name; // manifest "name" when loaded, else the manifest host
	bool loaded = false;
	std::string error; // "" when loaded
};

// A reminder for a title on a date ("YYYY-MM-DD"), stored one per line
// in reminders.txt: id TAB title TAB date.
struct Reminder {
	std::string id, title, date;
};

class Stremio {
public:
	void init(); // loads the saved session

	// Add-on load status (built-in Cinemeta/Torrentio in public mode, the
	// account's add-ons when signed in). Empty before the first sync.
	const std::vector<AddonStatus> &addon_statuses() const { return addon_statuses_; }
	// Why the last request_streams() found nothing ("" = no failure, or the
	// add-ons simply had no streams). Shown on the details screen.
	const std::string &last_streams_error() const { return last_streams_error_; }
	// Counts from the last request_streams(): streams received in total,
	// how many of them are playable, and how many add-ons answered. The
	// details screen shows these so an empty list is diagnosable on the
	// PS4 instead of silently empty.
	int last_streams_received() const { return last_streams_received_; }
	int last_streams_playable() const { return last_streams_playable_; }
	int last_streams_answered() const { return last_streams_answered_; }
	// Is any loaded add-on able to provide streams at all? (False when the
	// Torrentio manifest never loaded — the list can never fill then.)
	bool stream_addon_loaded() const;

	// "Test torrent" (Settings): re-fetches the Torrentio manifest when it
	// is missing, then requests streams for a known title (tt0111161) and
	// records one line per stage. Read back with torrent_test_lines();
	// empty until the first run, live while it runs.
	void run_torrent_test();
	bool torrent_test_running() const { return torrent_test_running_; }
	const std::vector<std::string> &torrent_test_lines() const { return torrent_test_lines_; }

	// Public catalog (Popcorn style, v1.2.0): no account, no auth key, no
	// API calls. Loads the built-in Cinemeta (catalog/meta) and Torrentio
	// (streams) manifests and builds the board from them, so the Home
	// screen works signed out. Library changes stay in the session only.
	void start_public_catalog();
	bool public_mode() const { return public_; }

	// TMDB (Notflix-style rows, v1.3.0): the user's own free API key, from
	// Settings (tmdb_key.txt) or the embedded default. Empty = no TMDB rows.
	bool tmdb_has_key() const;
	std::string tmdb_key() const;
	// Saves the key ("" clears the custom key, falling back to the default)
	// and rebuilds the board so the TMDB rows appear / disappear.
	void set_tmdb_key(const std::string &key);

	// Local profiles (Notflix-style "Who's watching?", v1.4.0): a default
	// profile and a KIDS profile, stored in profiles.txt. No account sync.
	// The KIDS profile hides Horror/Terror titles (the only age signal
	// the catalog data carries).
	std::string profile_name() const { return profile_name_; }
	bool is_kids_profile() const { return kids_profile_; }
	bool needs_profile_pick() const { return !profile_saved_; }
	void set_profile(const std::string &name, bool kids);
	// Profile avatar colour (blue for the default profile, yellow for KIDS).
	uint32_t profile_color_hex() const { return kids_profile_ ? 0xF5B81D : 0x2E7DE9; }

	// Smart autoplay (Notflix-style, v1.4.0): rank Torrentio streams and
	// remember the last one that actually started playing.
	AutoplayPrefs autoplay_prefs() const { return autoplay_; }
	void set_autoplay_prefs(const AutoplayPrefs &prefs);
	// Ranked playable streams for a title: the remembered stream first
	// (when it is still in the fresh results and younger than 7 days),
	// then the ranked rest. Empty when nothing is playable.
	std::vector<StreamItem> autoplay_order(const std::string &meta_id, const std::string &video_id,
			const std::vector<StreamItem> &streams) const;
	// Called by the player the first time a stream actually starts
	// playing (state PLAYING), so a later Play reuses the working link.
	void record_last_stream(const std::string &meta_id, const std::string &video_id, const StreamItem &stream);

	// Watched / hidden titles (local, v1.4.0): the expanded card's eye
	// marks a title watched, the hide button removes it from the rows.
	// Stored one id per line in watched.txt / hidden.txt.
	bool is_watched(const std::string &id) const { return watched_.count(id) > 0; }
	void toggle_watched(const std::string &id);
	bool is_hidden(const std::string &id) const { return hidden_.count(id) > 0; }
	void hide_title(const std::string &id);

	// Likes / dislikes (local, v1.4.6): the expanded card's Curtir /
	// Não curtir buttons. Stored one id per line in likes.txt, with a
	// leading marker: "+<id>" = liked, "-<id>" = disliked, plus an
	// optional TAB-separated type ("movie"/"series") so the
	// "Escolhido para você" row can fetch TMDB recommendations for the
	// liked titles. Toggling a like clears a dislike and vice versa;
	// toggling the same one again removes it. Bumps likes_rev.
	int like_state(const std::string &id) const; // 1 liked, -1 disliked, 0 neither
	bool is_liked(const std::string &id) const { return like_state(id) == 1; }
	bool is_disliked(const std::string &id) const { return like_state(id) == -1; }
	void toggle_like(const std::string &id, const std::string &type);
	void toggle_dislike(const std::string &id, const std::string &type);
	// Liked titles only, as (meta id, type) pairs, for the Home row.
	std::vector<std::pair<std::string, std::string>> liked_titles() const;

	// Reminders (v1.4.5): one per title+date, stored in reminders.txt
	// (id TAB title TAB date, one line per reminder). toggle adds it
	// when missing, removes it when already set.
	void toggle_reminder(const std::string &id, const std::string &title, const std::string &date);
	bool has_reminder(const std::string &id) const;
	std::vector<Reminder> reminders_today() const; // reminders whose date == today
	std::string today_date() const;                // local date "YYYY-MM-DD"

	// UI prefs (v1.4.5): stored in ui_prefs.txt ("key=value" lines),
	// saved on every setter.
	int card_size() const { return card_size_; }             // 0 compact, 1 normal (default), 2 large
	void set_card_size(int v);                               // clamp 0..2
	int card_open_delay_ms() const { return card_open_delay_ms_; } // 0 (default), 250, 500
	void set_card_open_delay_ms(int v);                      // clamp to one of 0/250/500 (snap to nearest)
	int kids_age_limit() const { return kids_age_limit_; }   // 7, 10 (default), 13, 16
	void set_kids_age_limit(int v);                          // clamp to one of 7/10/13/16 (snap to nearest)

	// Profile PIN (v1.4.5): stored in profile_pins.txt, one line per
	// profile (name TAB 4-digit pin); "" = no PIN set.
	std::string profile_pin(const std::string &name) const; // "" = none set
	void set_profile_pin(const std::string &name, const std::string &pin); // "" removes the PIN

	// Per-episode watched (v1.4.5): stored in watched_episodes.txt, one
	// line per episode (meta_id TAB video_id). The title-level watched_
	// set is untouched.
	void mark_series_watched(const std::string &meta_id, const std::vector<std::string> &video_ids);
	bool is_episode_watched(const std::string &meta_id, const std::string &video_id) const;
	int episode_watched_count(const std::string &meta_id) const;

#if defined(STREMIO_DEV)
	// Desktop testing without an account: no Stremio API calls; a small
	// sample library and the public Cinemeta add-on. Never saves a session.
	void start_demo();
#endif

	bool logged_in() const { return !auth_key_.empty(); }
	std::string user_email() const { return user_["email"].as_string(""); }
	void logout();

	// QR / link login (stremio-core models/link.rs).
	void start_link_login();
	void stop_link_login();
	const LinkLogin &link() const { return link_; }

	// Library + add-ons, then the board and notifications.
	void refresh();

	// stremio-core ContinueWatchingPreview: in-progress items plus items with
	// new episodes, newest first.
	std::vector<const LibraryItem *> continue_watching() const;
	int notification_count(const std::string &meta_id) const;

	const std::vector<BoardRow> &board() const { return board_; }

	// Search (stremio-core CatalogsWithExtra with the "search" extra): one row
	// per add-on catalog that supports searching. "" clears the results.
	void search(const std::string &query);
	const std::vector<BoardRow> &search_results() const { return search_; }
	const std::string &search_query() const { return search_query_; }
	// Discover: discover_open() loads the first catalog the first time;
	// discover_select() switches type / catalog / filter ("" type: keep).
	const Discover &discover() const { return discover_; }
	void discover_open();
	void discover_select(const std::string &type, int catalog, const std::string &filter);
	void discover_load_more();
	bool addons_loaded() const { return addons_loaded_; }

	bool library_loaded() const { return library_loaded_; }
	const std::string &library_error() const { return library_error_; }
	const std::string &addons_error() const { return addons_error_; }

	// Meta details from the first add-on that provides them.
	using MetaCallback = std::function<void(bool ok, const MetaItem &meta, const std::string &error)>;
	void request_meta(const std::string &type, const std::string &id, MetaCallback cb);
	// Streams for one video from every add-on that provides them:
	// `on_addon` once per add-on, then `on_done`.
	using StreamsCallback = std::function<void(const std::string &addon, std::vector<StreamItem> &streams, const std::string &error)>;
	// Subtitles from every add-on with the "subtitles" resource; `stream`
	// (optional) adds its filename / size / hash so add-ons can match it.
	using SubtitlesCallback = std::function<void(std::vector<SubtitleItem> &subtitles)>;
	void request_subtitles(const std::string &type, const std::string &video_id, const StreamItem *stream,
			SubtitlesCallback on_addon);
	void request_streams(const std::string &type, const std::string &video_id, StreamsCallback on_addon,
			std::function<void()> on_done);
	const LibraryItem *library_item(const std::string &id) const;

	// The library page (stremio-core LibraryWithFilters): items that aren't
	// removed, of `type` ("" = all types), in `sort` order.
	enum class LibrarySort { LAST_WATCHED, NAME, TIMES_WATCHED };
	std::vector<const LibraryItem *> library(const std::string &type, LibrarySort sort) const;
	// The types in the library: movie and series first, then the rest A-Z.
	std::vector<std::string> library_types() const;
	bool in_library(const std::string &id) const;
	// ActionCtx::AddToLibrary / RemoveFromLibrary.
	void add_to_library(const MetaItem &meta);
	void remove_from_library(const std::string &id);

	// Player session: port of the library parts of stremio-core's player.rs.
	// Returns the resume position (ms) for `video_id`, 0 = from the start.
	int64_t player_start(const std::string &meta_id, const std::string &video_id, const MetaItem *meta);
	void player_time_changed(int64_t time_ms, int64_t duration_ms); // ~1/s while playing
	void player_seeked(int64_t time_ms, int64_t duration_ms);
	void player_stop();

	// Main-thread tick (link polling).
	void update(double dt);

	// Bumped whenever the corresponding state changes.
	int auth_rev = 0, library_rev = 0, board_rev = 0, notifications_rev = 0, search_rev = 0, discover_rev = 0,
			likes_rev = 0;

private:
	using ApiCallback = std::function<void(bool ok, const Json &result, const std::string &error)>;
	void call_api(const std::string &method, const Json &body, ApiCallback cb);
	void call_link_api(const std::string &method, const std::string &query, ApiCallback cb);
	void fetch_json(const std::string &url, std::function<void(bool ok, const Json &json, const std::string &error)> cb);
	// fetch_json, retried once on failure: the PS4's network drops a request
	// now and then (slow first byte, a busy HTTP pool), and a single failed
	// manifest or stream fetch used to mean a totally empty stream list.
	void fetch_json_retry(const std::string &url, std::function<void(bool ok, const Json &json, const std::string &error)> cb);

	void apply_auth(const Json &result);
	void save_session();
	void sync_library();
	void sync_addons();
	void after_sync();
	// Fetches manifest `urls` and appends them to addons_ in order, then
	// calls `done`. (The STREMIO_PS4_DEMO_ADDONS env list is dev-only.)
	void add_extra_addons(std::vector<std::string> urls, std::function<void()> done);
	void load_board();
	// TMDB rows (need the API key) and Cinemeta genre rows (no key needed).
	void load_tmdb_rows();
	// The list rows, once the genre names are cached (to_meta resolves
	// genre ids through them).
	void load_tmdb_lists(int gen);
	void fetch_tmdb_list_row(const std::string &title, const std::string &path, const std::string &extra,
			bool top10, int gen);
	void load_cinemeta_genre_rows();
	int tmdb_gen_ = 0; // bumped on every board rebuild: stale TMDB answers are dropped
	// Loads each row's catalog URL into its items; answers are dropped once
	// `current` is false (a newer board / search). Bumps `rev` per answer.
	void fetch_rows(std::vector<BoardRow> &rows, int &rev, std::function<bool()> current);
	std::vector<BoardRow> search_;
	std::string search_query_;
	int search_gen_ = 0;
	// Discover's selectable lists from the add-ons; keeps the selection when
	// it's still there.
	void discover_rebuild();
	void discover_lists(const std::string &catalog_key);
	std::string discover_catalog_key() const;
	void discover_fetch(bool next_page);
	Discover discover_;
	bool discover_opened_ = false;
	std::vector<std::pair<size_t, size_t>> discover_sources_; // the type's catalogs: (add-on, catalog) indices
	int discover_gen_ = 0;
	void pull_notifications();
	void poll_link();
	int64_t cw_time(const LibraryItem &item) const;

	bool demo_ = false;
	bool public_ = false; // public catalog mode: no account, session-only library
	std::string auth_key_;
	Json user_;
	int gen_ = 0; // bumped on logout: responses for the old session are dropped

	std::map<std::string, LibraryItem> library_;
	bool library_loaded_ = false;
	std::string library_error_;
	std::vector<Addon> addons_;
	bool addons_loaded_ = false;
	std::string addons_error_;
	std::vector<AddonStatus> addon_statuses_; // one row per manifest load
	std::string last_streams_error_;          // why the last stream request found nothing
	int last_streams_received_ = 0;          // streams received by the last request
	int last_streams_playable_ = 0;          // of them, with a playable URL
	int last_streams_answered_ = 0;          // add-ons that answered it
	// "Test torrent" (Settings): one line per stage, live while running.
	bool torrent_test_running_ = false;
	std::vector<std::string> torrent_test_lines_;
	void run_torrent_test_streams(); // stage B of the test: the stream request
	int pending_syncs_ = 0;

	struct Notif {
		int count = 0;
		int64_t newest = 0;
	};
	std::map<std::string, Notif> notifications_;
	std::vector<BoardRow> board_;

	// Local profiles / watched / hidden (v1.4.0).
	std::string profile_name_ = "Perfil 1";
	bool kids_profile_ = false, profile_saved_ = false;
	std::set<std::string> watched_, hidden_;
	void load_id_set(const std::string &path, std::set<std::string> &out);
	void save_id_set(const std::string &path, const std::set<std::string> &set);

	// Likes / dislikes (v1.4.6): id -> (+1 liked / -1 disliked, type),
	// stored in likes.txt ("+id<TAB>type" / "-id<TAB>type", one per line).
	std::map<std::string, std::pair<int, std::string>> likes_;
	void load_likes();
	void save_likes();

	// Reminders / UI prefs / profile PINs / per-episode watched (v1.4.5).
	std::map<std::string, Reminder> reminders_; // key = reminder id
	void load_reminders();
	void save_reminders();
	int card_size_ = 1;
	int card_open_delay_ms_ = 0;
	int kids_age_limit_ = 10;
	void load_ui_prefs();
	void save_ui_prefs();
	std::map<std::string, std::string> profile_pins_; // profile name -> 4-digit pin ("" = none)
	void load_profile_pins();
	void save_profile_pins();
	std::set<std::string> watched_episodes_; // key = meta_id + "\n" + video_id
	void load_watched_episodes();
	void save_watched_episodes();

	// Smart autoplay (v1.4.0): prefs in autoplay.txt, last working
	// stream per title in last_streams.txt (7-day expiry).
	AutoplayPrefs autoplay_;
	struct LastStream {
		std::string info_hash, url;
		int file_idx = -1;
		int64_t saved_at = 0;
	};
	std::map<std::string, LastStream> last_streams_; // key = meta_id + "\n" + video_id
	void load_autoplay();
	void save_autoplay_prefs();
	void load_last_streams();
	void save_last_streams();

	void push_library_item(LibraryItem item);
	void player_push_throttled();
	bool player_active_ = false;
	LibraryItem player_item_;
	std::string player_video_id_;
	bool player_has_meta_ = false;
	MetaItem player_meta_;
	double player_last_push_ = 0;

	LinkLogin link_;
	int link_gen_ = 0;
	double link_poll_in_ = 0;
	double link_age_ = 0;
	bool link_polling_ = false;
};

Stremio &stremio();
