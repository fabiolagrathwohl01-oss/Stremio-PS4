// Full-screen video player. Controls: Cross play/pause, Left/Right seek 10 s
// (presses add up), Up opens the player menu (subtitles, audio, episodes for
// series, and playback: speed, sleep timer, next episode), Down shows the
// controls, Triangle cycles the aspect ratio (Fit, Fill, Stretch, 16:9, 4:3,
// 21:9), Circle back. Watch progress is reported to Stremio (stremio-core's
// player rules) so it resumes everywhere.
//
// Subtitles come from the video itself (embedded tracks, drawn by the
// backend's cues) or from subtitle add-ons (SRT/VTT, parsed here). The
// chosen subtitle and audio languages are remembered for the next video.
#pragma once

#include "../core/models.h"
#include "../core/subtitles.h"
#include "../video/video_player.h"
#include "components.h"
#include "screen.h"

#include <memory>
#include <string>
#include <vector>

class PlayerScreen : public Screen {
public:
	struct Args {
		StreamItem stream;
		std::vector<StreamItem> fallbacks; // autoplay: next ranked streams if this one fails to start (max 2)
		std::string meta_id, type, video_id, title, subtitle;
		bool has_meta = false;
		MetaItem meta;
	};
	PlayerScreen(Fonts &fonts, Navigator &nav, const Args &args);
	~PlayerScreen() override;
	void update(double dt, uint32_t pressed) override;
	void draw(Renderer &r) override;

private:
	// One row of the subtitles column.
	struct SubtitleOption {
		enum Kind { OFF, EMBEDDED, ADDON } kind = OFF;
		int id = -1;          // embedded: track id; add-on: index into addon_subs_
		std::string lang;     // ISO code
		std::string label, detail;
	};
	// A language tab above the subtitles column (L1 / R1): the column lists
	// "Off" and that language's subtitles only.
	struct LanguageTab {
		std::string name, label; // "Arabic", "Arabic (3)"
		float x = 0, w = 0;      // position in the scrolling row
	};
	struct Column {
		int selected = 0;
		float scroll = 0;
	};

	void queue_seek(double step);
	void exit();
	void show_overlay();

	void rebuild_subtitle_options();
	void show_language_tab(int tab);
	void open_menu();
	void choose_subtitle(const SubtitleOption &option, bool remember);
	void choose_audio(int track, bool remember);
	void auto_select();
	void update_menu(uint32_t pressed);
	void draw_subtitles(Renderer &r, float vx, float vy, float vw, float vh);
	void draw_menu(Renderer &r);

	// Player menu columns (visible positions): 0 subtitles, 1 audio,
	// 2 episodes (series with episodes only), then playback (speed, sleep
	// timer, next episode). L1 / R1 switches the subtitle language tab
	// while on the subtitles column and moves between columns elsewhere;
	// Left / Right moves between columns, except on the playback column's
	// Speed / Sleep timer rows, where they change the value instead.
	bool has_episodes() const;
	int episodes_column() const; // -1 when there is no episodes column
	int playback_column() const;
	int menu_column_count() const;
	int menu_count(int column) const; // rows in that column
	float menu_col_x(int column) const;
	float menu_col_w(int column) const;
	const Video *next_video() const; // the following released episode, or nullptr
	void cycle_speed(int step);
	void cycle_sleep(int step);
	void apply_sleep(); // (re)starts the countdown from sleep_idx_
	// Loads another episode of this series the same way DetailsScreen
	// plays one: request its streams, take the first of autoplay_order,
	// and open a new PlayerScreen for it (this player is popped first).
	void load_video(const Video &video, const char *loading_toast);

	Fonts &fonts_;
	Navigator &nav_;
	Args args_;
	std::unique_ptr<VideoPlayer> player_;
	std::shared_ptr<int> alive_ = std::make_shared<int>(0); // guards async callbacks
	double pending_seek_ = -1; // target while Left/Right presses are still coming
	double seek_timer_ = 0;
	double report_timer_ = 0;
	double resume_s_ = 0; // resume position for this video, reused on autoplay fallback
	// Smart autoplay fallback: the first stream that actually starts
	// playing is remembered (Stremio::record_last_stream); a stream that
	// fails before PLAYING is retried with the next ranked one, at most
	// 3 attempts in total (the pick + 2 fallbacks).
	bool started_playing_ = false;
	size_t fallback_idx_ = 0;
	float overlay_ = 1;          // overlay opacity
	double overlay_timer_ = 0;
	bool session_ = false;
	VideoPlayer::State last_state_ = VideoPlayer::IDLE;
	ui::Toast toast_;
	int aspect_ = 0; // index into the aspect ratio modes (player_screen.cpp)

	// Tracks and subtitles.
	std::vector<SubtitleItem> addon_subs_;
	std::vector<SubtitleOption> sub_options_;
	std::vector<LanguageTab> sub_tabs_;
	int sub_tab_ = 0;
	int sub_tabs_first_ = 0;    // first tab shown in the row
	std::vector<int> sub_rows_; // sub_options_ listed in the current tab
	std::vector<VideoPlayer::Track> audio_tracks_;
	SubtitleOption::Kind sub_kind_ = SubtitleOption::OFF;
	int sub_id_ = -1;                 // embedded track id or add-on index
	std::vector<SubtitleCue> addon_cues_;
	int addon_cues_for_ = -1;         // add-on index the cues belong to
	bool user_chose_subtitles_ = false, user_chose_audio_ = false;
	bool audio_auto_done_ = false;
	std::string pref_sub_lang_, pref_audio_lang_; // "" = none, "off" = subtitles off

	// The player menu (Audio & subtitles panel).
	bool menu_open_ = false;
	float menu_ = 0; // panel opacity
	int menu_column_ = 0; // 0 subtitles, 1 audio, 2 episodes, 3 playback (see above)
	Column columns_[4];

	// Playback options (the menu's playback column).
	int speed_idx_ = 2; // index into SPEEDS (player_screen.cpp): 1x
	int sleep_idx_ = 0; // index into SLEEP_OPTIONS: Off
	double sleep_remaining_ = -1; // seconds left on a timed sleep timer, -1 = none
	bool sleep_end_of_episode_ = false; // "End of episode": exit at ENDED, no next episode
	bool loading_next_ = false; // a next-episode / episode stream request is running
};
