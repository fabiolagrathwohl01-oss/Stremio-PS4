#include "settings_screen.h"

#include "../core/stremio.h"
#include "../platform/platform.h"
#include "../video/video_player.h"
#include "components.h"
#include "login_screen.h"
#include "theme.h"

#include <algorithm>
#include <cmath>

namespace {
using theme::S;
const float MARGIN_X = 120;
float item_w() { return S(900); }
float item_h() { return S(84); }
float item_gap() { return S(16); }
float items_top() { return S(215); }
const float SIGN_OUT_CONFIRM_SECONDS = 3.0f;

// TMDB key editor keyboard (same grid as the search keyboard).
const int KEY_COLS = 6;
float key_gap() { return S(8); }
float key() { return S(64); }
float kb_w() { return KEY_COLS * key() + (KEY_COLS - 1) * key_gap(); }
float kb_x() { return (1920 - kb_w()) / 2; }
float field_y() { return S(250); }
float keys_top() { return S(430); }
} // namespace

SettingsScreen::SettingsScreen(Fonts &fonts, Navigator &nav) : fonts_(fonts), navigator_(nav) {
	avplayer_ = VideoPlayer::hardware_selected();
	refresh_items();
}

void SettingsScreen::refresh_items() {
	std::vector<Item> items;
	const bool armed = sign_out_armed_ > 0;
	if (stremio().logged_in()) {
		items.push_back({ SIGN_OUT, armed ? "Press \xC3\x97 again to sign out" : "Sign out", stremio().user_email(), armed });
	} else {
		// Public catalog mode: offer the QR sign-in here instead.
		items.push_back({ SIGN_IN, "Sign in (QR code)", "Scan with your phone" });
	}
	// "◀ 110% ▶", with an arrow only where there's further to go.
	const int pct = theme::ui_scale_percent();
	items.push_back({ UI_SCALE, "UI scale",
		std::string(pct > theme::UI_SCALE_MIN ? "\xE2\x97\x80  " : "") + std::to_string(pct) + "%" +
				(pct < theme::UI_SCALE_MAX ? "  \xE2\x96\xB6" : "") });
#if defined(STREMIO_PS4)
	items.push_back({ VIDEO_PLAYER, "Video player", avplayer_ ? "PS4 hardware (MP4 only)" : "FFmpeg (plays everything)" });
#endif
	// TMDB API key (free, from themoviedb.org/settings/api): unlocks the
	// trending, Top 10 and genre rows. The key itself is never shown here.
	items.push_back({ TMDB_KEY, "TMDB API key", stremio().tmdb_has_key() ? "Set — tap to change" : "Not set — tap to add" });
	// Profile PIN (v1.4.5): 4 digits gating this profile, and leaving the
	// KIDS profile. The PIN itself is never shown here.
	items.push_back({ PROFILE_PIN, "Profile PIN",
		!stremio().profile_pin(stremio().profile_name()).empty() ? "Set — tap to change" : "Not set — tap to add" });
	// KIDS age limit (v1.4.5): the KIDS profile's PIN gates the change.
	{
		const int age = stremio().kids_age_limit();
		items.push_back({ KIDS_AGE_LIMIT, "KIDS age limit",
			std::string("\xE2\x97\x80  ") + std::to_string(age) + "+  \xE2\x96\xB6" });
	}
	// Card size / open delay (v1.4.5): poster density and expanded-card timing.
	{
		const int size = stremio().card_size();
		items.push_back({ CARD_SIZE, "Card size",
			std::string("\xE2\x97\x80  ") + (size == 0 ? "Compact" : size == 2 ? "Large" : "Normal") + "  \xE2\x96\xB6" });
		const int delay = stremio().card_open_delay_ms();
		items.push_back({ CARD_OPEN_DELAY, "Card open delay",
			std::string("\xE2\x97\x80  ") + (delay == 0 ? "Instant" : delay == 250 ? "0.25 s" : "0.5 s") + "  \xE2\x96\xB6" });
	}
	// Smart autoplay (Notflix-style): how Play picks a Torrentio stream.
	const AutoplayPrefs prefs = stremio().autoplay_prefs();
	items.push_back({ AUTOPLAY_PRIORITY, "Autoplay priority",
		std::string(prefs.language_first ? "\xE2\x97\x80  Language first  \xE2\x96\xB6" : "\xE2\x97\x80  Quality first  \xE2\x96\xB6") });
	items.push_back({ AUTOPLAY_QUALITY, "Preferred quality",
		std::string("\xE2\x97\x80  ") +
				(prefs.preferred_quality == 720 ? "720p" : prefs.preferred_quality == 0 ? "Best available" : "1080p") +
				"  \xE2\x96\xB6" });
	items.push_back({ AUTOPLAY_AUDIO, "Preferred audio",
		std::string("\xE2\x97\x80  ") + (prefs.preferred_audio == 1 ? "Original" : "Portuguese") + "  \xE2\x96\xB6" });
	// Add-on load status: a failed Torrentio manifest used to mean an
	// empty stream list with no visible reason. Display-only rows.
	for (const AddonStatus &st : stremio().addon_statuses()) {
		std::string value = st.loaded ? "Loaded" : "Failed: " + st.error;
		if (value.size() > 64) value = value.substr(0, 61) + "\xE2\x80\xA6";
		items.push_back({ ADDON_STATUS, st.name, value });
	}
	// "Test torrent": re-fetches the Torrentio manifest when it is missing,
	// then requests streams for a known title and shows one line per stage.
	{
		std::string value = "Run";
		const std::vector<std::string> &lines = stremio().torrent_test_lines();
		if (stremio().torrent_test_running()) {
			value = "Running…";
		} else if (!lines.empty()) {
			value = lines.back();
			if (value.size() > 64) value = value.substr(0, 61) + "\xE2\x80\xA6";
		}
		items.push_back({ TEST_TORRENT, "Test torrent", value });
		// The full stage-by-stage result, as display-only rows below.
		for (const std::string &line : lines) {
			std::string label = line;
			if (label.size() > 72) label = label.substr(0, 69) + "\xE2\x80\xA6";
			items.push_back({ ADDON_STATUS, label, "" });
		}
	}
	for (size_t i = 0; i < items.size() && i < items_.size(); i++) items[i].focus = items_[i].focus;
	items_.swap(items);
}

// Left / Right on "UI scale": everything resizes at once.
void SettingsScreen::step_scale(int steps) {
	const int before = theme::ui_scale_percent();
	theme::set_ui_scale(before + steps * theme::UI_SCALE_STEP);
	if (theme::ui_scale_percent() == before) return;
	fonts_.resize();
	bar_.show_toast("UI scale " + std::to_string(theme::ui_scale_percent()) + "%");
}

void SettingsScreen::build_keys() {
	keys_.clear();
	const std::string chars = "abcdefghijklmnopqrstuvwxyz0123456789";
	for (int i = 0; i < (int)chars.size(); i++) {
		const std::string c(1, chars[i]);
		keys_.push_back({ c, c, i % KEY_COLS, i / KEY_COLS, 1 });
	}
	const int last = (int)chars.size() / KEY_COLS;
	keys_.push_back({ "Delete", "", 0, last, 2 });
	keys_.push_back({ "Clear", "", 2, last, 2 });
	keys_.push_back({ "Done", "", 4, last, 2 });
	key_ = 0;
}

int SettingsScreen::key_at(int col, int row) const {
	for (int i = 0; i < (int)keys_.size(); i++) {
		const Key &k = keys_[i];
		if (k.row == row && col >= k.col && col < k.col + k.span) return i;
	}
	return -1;
}

void SettingsScreen::press_key(const Key &k) {
	if (k.label == "Delete") {
		if (!key_draft_.empty()) key_draft_.pop_back();
	} else if (k.label == "Clear") {
		key_draft_.clear();
	} else if (k.label == "Done") {
		save_key();
	} else if (key_draft_.size() < 64) {
		key_draft_ += k.text;
	}
	cursor_time_ = 0;
}

void SettingsScreen::save_key() {
	const bool cleared = key_draft_.empty();
	stremio().set_tmdb_key(key_draft_);
	editing_key_ = false;
	bar_.show_toast(cleared ? "TMDB key cleared — using the default key" : "TMDB key saved — loading TMDB rows");
}

// Numeric PIN keyboard: 1-6 / 7-9, 0, Delete / Cancel, Done (same grid
// style as the TMDB key editor, digits only).
void SettingsScreen::build_pin_keys() {
	pin_keys_.clear();
	const std::string digits = "1234567890";
	for (int i = 0; i < (int)digits.size(); i++) {
		const std::string c(1, digits[i]);
		pin_keys_.push_back({ c, c, i % KEY_COLS, i / KEY_COLS, 1 });
	}
	const int last = (int)digits.size() / KEY_COLS; // row 1
	pin_keys_.push_back({ "Delete", "", 4, last, 2 });
	pin_keys_.push_back({ "Cancel", "", 0, last + 1, 3 });
	pin_keys_.push_back({ "Done", "", 3, last + 1, 3 });
	pin_key_ = 0;
}

int SettingsScreen::pin_key_at(int col, int row) const {
	for (int i = 0; i < (int)pin_keys_.size(); i++) {
		const Key &k = pin_keys_[i];
		if (k.row == row && col >= k.col && col < k.col + k.span) return i;
	}
	return -1;
}

void SettingsScreen::press_pin_key(const Key &k) {
	if (k.label == "Delete") {
		if (!pin_draft_.empty()) pin_draft_.pop_back();
	} else if (k.label == "Cancel") {
		editing_pin_ = false;
	} else if (k.label == "Done") {
		if (pin_mode_ == PIN_EDIT) {
			save_pin();
		} else {
			apply_pending_kids_age();
		}
	} else if (pin_draft_.size() < 4) {
		pin_draft_ += k.text;
		pin_error_.clear();
	}
	cursor_time_ = 0;
}

void SettingsScreen::save_pin() {
	if (!pin_draft_.empty() && pin_draft_.size() < 4) {
		pin_error_ = "Enter 4 digits (or Done with an empty field to remove the PIN)";
		return;
	}
	const bool removed = pin_draft_.empty();
	stremio().set_profile_pin(stremio().profile_name(), pin_draft_);
	editing_pin_ = false;
	bar_.show_toast(removed ? "Profile PIN removed" : "Profile PIN set");
}

void SettingsScreen::apply_pending_kids_age() {
	// The KIDS profile is Sam; its PIN gates the age-limit change.
	if (pin_draft_ == stremio().profile_pin("Sam")) {
		stremio().set_kids_age_limit(pending_kids_age_);
		editing_pin_ = false;
		bar_.show_toast("KIDS age limit " + std::to_string(pending_kids_age_) + "+");
	} else {
		pin_error_ = "Wrong PIN";
		pin_draft_.clear();
	}
}

void SettingsScreen::cycle_kids_age(int dir) {
	// 7 -> 10 -> 13 -> 16 -> 7 (dir picks the direction).
	const int order[] = { 7, 10, 13, 16 };
	int i = 0;
	const int current = stremio().kids_age_limit();
	for (int j = 0; j < 4; j++) if (order[j] == current) i = j;
	const int next = order[(i + (dir >= 0 ? 1 : 3)) % 4];
	// A PIN on the KIDS profile gates the change: ask for it first, and
	// only apply once it checks out. No PIN: change immediately.
	if (!stremio().profile_pin("Sam").empty()) {
		pending_kids_age_ = next;
		pin_mode_ = PIN_VERIFY_KIDS_AGE;
		pin_draft_.clear();
		pin_error_.clear();
		editing_pin_ = true;
		build_pin_keys();
		return;
	}
	stremio().set_kids_age_limit(next);
}

void SettingsScreen::cycle_card_size(int dir) {
	const int size = stremio().card_size();
	stremio().set_card_size((size + (dir >= 0 ? 1 : 2)) % 3); // Compact -> Normal -> Large
}

void SettingsScreen::cycle_card_delay(int dir) {
	// Instant (0) -> 0.25 s (250) -> 0.5 s (500) -> Instant.
	const int order[] = { 0, 250, 500 };
	int i = 0;
	const int current = stremio().card_open_delay_ms();
	for (int j = 0; j < 3; j++) if (order[j] == current) i = j;
	stremio().set_card_open_delay_ms(order[(i + (dir >= 0 ? 1 : 2)) % 3]);
}

void SettingsScreen::cycle_autoplay(Action action, int dir) {
	AutoplayPrefs prefs = stremio().autoplay_prefs();
	if (action == AUTOPLAY_PRIORITY) {
		prefs.language_first = !prefs.language_first;
	} else if (action == AUTOPLAY_QUALITY) {
		// 1080p -> 720p -> Best available -> 1080p (dir picks the direction).
		const int order[] = { 1080, 720, 0 };
		int i = prefs.preferred_quality == 720 ? 1 : prefs.preferred_quality == 0 ? 2 : 0;
		i = (i + (dir >= 0 ? 1 : 2)) % 3;
		prefs.preferred_quality = order[i];
	} else if (action == AUTOPLAY_AUDIO) {
		prefs.preferred_audio = prefs.preferred_audio == 0 ? 1 : 0;
	}
	stremio().set_autoplay_prefs(prefs);
}

void SettingsScreen::activate() {
	const Action action = items_[index_].action;
	if (action == ADDON_STATUS) return; // display-only: the add-on load status
	if (action == AUTOPLAY_PRIORITY || action == AUTOPLAY_QUALITY || action == AUTOPLAY_AUDIO) {
		cycle_autoplay(action, 1);
		return;
	}
	if (action == KIDS_AGE_LIMIT) {
		cycle_kids_age(1);
		return;
	}
	if (action == CARD_SIZE) {
		cycle_card_size(1);
		return;
	}
	if (action == CARD_OPEN_DELAY) {
		cycle_card_delay(1);
		return;
	}
	if (action == PROFILE_PIN) {
		pin_mode_ = PIN_EDIT;
		pin_draft_.clear();
		pin_error_.clear();
		editing_pin_ = true;
		build_pin_keys();
		return;
	}
	if (action == TEST_TORRENT) {
		stremio().run_torrent_test();
		return;
	}
	if (action == TMDB_KEY) {
		editing_key_ = true;
		key_draft_.clear(); // fresh entry: the stored key is never shown
		build_keys();
		return;
	}
	if (action == SIGN_IN) {
		// The QR screen; a successful sign-in switches the root screen
		// back to Home via auth_rev in main().
		navigator_.push(std::unique_ptr<Screen>(new LoginScreen(fonts_)));
		return;
	}
	if (action == SIGN_OUT) {
		if (sign_out_armed_ > 0) {
			stremio().logout(); // the app switches to the sign-in screen
			return;
		}
		sign_out_armed_ = SIGN_OUT_CONFIRM_SECONDS;
	} else if (action == UI_SCALE) {
		step_scale((100 - theme::ui_scale_percent()) / theme::UI_SCALE_STEP); // Cross: back to 100%
	} else if (action == VIDEO_PLAYER) {
		avplayer_ = !avplayer_;
		VideoPlayer::select_hardware(avplayer_);
		bar_.show_toast(avplayer_ ? "Videos will use the PS4's hardware player (MP4 only)" : "Videos will use FFmpeg");
	}
}

void SettingsScreen::update(double dt, uint32_t pressed) {
	if (editing_pin_) {
		// Numeric PIN overlay: D-pad moves, × types, ○ deletes (leaves
		// the editor when the field is empty), "Done" saves / verifies.
		const Key &k = pin_keys_[pin_key_];
		if (pressed & platform::BUTTON_LEFT) {
			const int i = pin_key_at(k.col - 1, k.row);
			if (i >= 0) pin_key_ = i;
		}
		if (pressed & platform::BUTTON_RIGHT) {
			const int i = pin_key_at(k.col + k.span, k.row);
			if (i >= 0) pin_key_ = i;
		}
		if (pressed & platform::BUTTON_UP) {
			const int i = pin_key_at(k.col, k.row - 1);
			if (i >= 0) pin_key_ = i;
		}
		if (pressed & platform::BUTTON_DOWN) {
			const int i = pin_key_at(k.col, k.row + 1);
			if (i >= 0) pin_key_ = i;
		}
		if (pressed & platform::BUTTON_ACCEPT) press_pin_key(pin_keys_[pin_key_]);
		if (pressed & platform::BUTTON_BACK) {
			if (!pin_draft_.empty()) {
				pin_draft_.pop_back();
			} else {
				editing_pin_ = false; // discard the (empty) draft
			}
		}
		cursor_time_ += (float)dt;
		for (int i = 0; i < (int)pin_keys_.size(); i++) {
			pin_keys_[i].focus = ui::approach(pin_keys_[i].focus, i == pin_key_ ? 1.0f : 0.0f, dt);
		}
		return;
	}
	if (editing_key_) {
		// On-screen keyboard: D-pad moves, × types, ○ deletes (leaves the
		// editor when the field is empty), "Done" saves.
		const Key &k = keys_[key_];
		if (pressed & platform::BUTTON_LEFT) {
			const int i = key_at(k.col - 1, k.row);
			if (i >= 0) key_ = i;
		}
		if (pressed & platform::BUTTON_RIGHT) {
			const int i = key_at(k.col + k.span, k.row);
			if (i >= 0) key_ = i;
		}
		if (pressed & platform::BUTTON_UP) {
			const int i = key_at(k.col, k.row - 1);
			if (i >= 0) key_ = i;
		}
		if (pressed & platform::BUTTON_DOWN) {
			const int i = key_at(k.col, k.row + 1);
			if (i >= 0) key_ = i;
		}
		if (pressed & platform::BUTTON_ACCEPT) press_key(keys_[key_]);
		if (pressed & platform::BUTTON_BACK) {
			if (!key_draft_.empty()) {
				key_draft_.pop_back();
			} else {
				editing_key_ = false; // discard the (empty) draft
			}
		}
		cursor_time_ += (float)dt;
		for (int i = 0; i < (int)keys_.size(); i++) {
			keys_[i].focus = ui::approach(keys_[i].focus, i == key_ ? 1.0f : 0.0f, dt);
		}
		return;
	}
	if (bar_.handle_shoulders(pressed, fonts_, navigator_)) return;
	if (on_bar_) {
		if (bar_.handle_focused(pressed, fonts_, navigator_)) return;
		if (pressed & platform::BUTTON_UP) on_bar_ = false;
	} else {
		if (pressed & platform::BUTTON_UP) index_ = std::max(0, index_ - 1);
		if (pressed & platform::BUTTON_DOWN) {
			if (index_ + 1 < (int)items_.size()) {
				index_++;
			} else {
				on_bar_ = true;
			}
		}
		if (pressed & (platform::BUTTON_UP | platform::BUTTON_DOWN)) sign_out_armed_ = 0;
		if (items_[index_].action == UI_SCALE) {
			if (pressed & platform::BUTTON_LEFT) step_scale(-1);
			if (pressed & platform::BUTTON_RIGHT) step_scale(1);
		}
		const Action action = items_[index_].action;
		if (action == AUTOPLAY_PRIORITY || action == AUTOPLAY_QUALITY || action == AUTOPLAY_AUDIO) {
			if (pressed & platform::BUTTON_LEFT) cycle_autoplay(action, -1);
			if (pressed & platform::BUTTON_RIGHT) cycle_autoplay(action, 1);
		}
		if (action == KIDS_AGE_LIMIT) {
			if (pressed & platform::BUTTON_LEFT) cycle_kids_age(-1);
			if (pressed & platform::BUTTON_RIGHT) cycle_kids_age(1);
		}
		if (action == CARD_SIZE) {
			if (pressed & platform::BUTTON_LEFT) cycle_card_size(-1);
			if (pressed & platform::BUTTON_RIGHT) cycle_card_size(1);
		}
		if (action == CARD_OPEN_DELAY) {
			if (pressed & platform::BUTTON_LEFT) cycle_card_delay(-1);
			if (pressed & platform::BUTTON_RIGHT) cycle_card_delay(1);
		}
		if (pressed & platform::BUTTON_ACCEPT) activate();
	}
	if (sign_out_armed_ > 0) sign_out_armed_ -= (float)dt;
	refresh_items();
	for (int i = 0; i < (int)items_.size(); i++) {
		items_[i].focus = ui::approach(items_[i].focus, (!on_bar_ && i == index_) ? 1.0f : 0.0f, dt);
	}
	bar_.update(dt, on_bar_);
}

void SettingsScreen::draw(Renderer &r) {
	if (editing_pin_) {
		r.rect(0, 0, 1920, 1080, theme::BASE_100);
		const std::string title = pin_mode_ == PIN_VERIFY_KIDS_AGE ? "KIDS age limit" : "Profile PIN";
		r.text(fonts_.page_header, title, MARGIN_X, S(150), theme::BASE_CONTENT);
		if (pin_mode_ == PIN_VERIFY_KIDS_AGE) {
			r.text(fonts_.body, "Enter the KIDS profile's PIN to change the age limit.",
					MARGIN_X, S(160), theme::BASE_CONTENT_MUTED);
		} else {
			r.text(fonts_.body, "Enter 4 digits to lock this profile. Press Done with an empty field",
					MARGIN_X, S(160), theme::BASE_CONTENT_MUTED);
			r.text(fonts_.body, "to remove the PIN. The PIN is never shown.",
					MARGIN_X, S(190), theme::BASE_CONTENT_MUTED);
		}
		// The field: masked dots, one per typed digit.
		ui::begin_focus(r, kb_x(), field_y(), kb_w(), S(72), theme::radius_field(), 1.0f, 1.0f, theme::BASE_300);
		r.rounded_rect(kb_x(), field_y(), kb_w(), S(72), theme::radius_field(), theme::BASE_200);
		r.pop();
		const float qx = kb_x() + S(20), qy = field_y() + S(36) + S(10);
		if (pin_draft_.empty()) {
			r.text(fonts_.card_title, "Enter PIN", qx, qy, theme::BASE_CONTENT_MUTED);
		} else {
			std::string dots;
			for (size_t i = 0; i < pin_draft_.size(); i++) {
				if (i) dots += " ";
				dots += "\xE2\x80\xA2";
			}
			r.text(fonts_.card_title, dots, qx, qy, theme::BASE_CONTENT);
			if (std::fmod(cursor_time_, 1.0f) < 0.6f) {
				r.rect(qx + fonts_.card_title.measure(dots) + S(3), field_y() + S(18), S(3), S(36), theme::PRIMARY);
			}
		}
		if (!pin_error_.empty()) {
			r.text(fonts_.body, pin_error_, kb_x(), field_y() + S(92), theme::ERROR);
		}
		for (const Key &k : pin_keys_) {
			const float x = kb_x() + k.col * (key() + key_gap());
			const float ky = keys_top() + k.row * (key() + key_gap());
			const float w = k.span * key() + (k.span - 1) * key_gap();
			const float f = k.focus;
			ui::begin_focus(r, x, ky, w, key(), theme::radius_field(), f);
			r.rounded_rect(x, ky, w, key(), theme::radius_field(), mix(theme::BASE_200, theme::PRIMARY, 0.35f * f));
			Font &font = k.span > 1 ? fonts_.body : fonts_.card_title;
			r.text(font, k.label, x + (w - font.measure(k.label)) / 2, ky + key() / 2 + font.size() * 0.36f,
					theme::BASE_CONTENT);
			r.pop();
		}
		const float hint_y = keys_top() + (pin_keys_.back().row + 1) * (key() + key_gap()) + S(30);
		ui::hints(r, fonts_.small, { { "\xC3\x97", "Type" }, { "\xE2\x97\x8B", "Delete" }, { "Done", "Save" } },
				kb_x(), hint_y);
		return;
	}
	if (editing_key_) {
		r.rect(0, 0, 1920, 1080, theme::BASE_100);
		r.text(fonts_.page_header, "TMDB API key", MARGIN_X, S(150), theme::BASE_CONTENT);
		r.text(fonts_.body, "Your free key from themoviedb.org/settings/api. It unlocks the trending,",
				MARGIN_X, S(160), theme::BASE_CONTENT_MUTED);
		r.text(fonts_.body, "Top 10 and genre rows. Press Done with an empty field to clear your key.",
				MARGIN_X, S(190), theme::BASE_CONTENT_MUTED);
		// The field: the tail of the draft, so a 32-char key stays visible.
		ui::begin_focus(r, kb_x(), field_y(), kb_w(), S(72), theme::radius_field(), 1.0f, 1.0f, theme::BASE_300);
		r.rounded_rect(kb_x(), field_y(), kb_w(), S(72), theme::radius_field(), theme::BASE_200);
		r.pop();
		const float qx = kb_x() + S(20), qy = field_y() + S(36) + S(10);
		if (key_draft_.empty()) {
			r.text(fonts_.card_title, "Type your TMDB key", qx, qy, theme::BASE_CONTENT_MUTED);
		} else {
			const std::string shown = key_draft_.size() > 26 ? "\xE2\x80\xA6" + key_draft_.substr(key_draft_.size() - 25) : key_draft_;
			r.text(fonts_.card_title, shown, qx, qy, theme::BASE_CONTENT);
			if (std::fmod(cursor_time_, 1.0f) < 0.6f) {
				r.rect(qx + fonts_.card_title.measure(shown) + S(3), field_y() + S(18), S(3), S(36), theme::PRIMARY);
			}
		}
		for (const Key &k : keys_) {
			const float x = kb_x() + k.col * (key() + key_gap());
			const float ky = keys_top() + k.row * (key() + key_gap());
			const float w = k.span * key() + (k.span - 1) * key_gap();
			const float f = k.focus;
			ui::begin_focus(r, x, ky, w, key(), theme::radius_field(), f);
			r.rounded_rect(x, ky, w, key(), theme::radius_field(), mix(theme::BASE_200, theme::PRIMARY, 0.35f * f));
			Font &font = k.span > 1 ? fonts_.body : fonts_.card_title;
			r.text(font, k.label, x + (w - font.measure(k.label)) / 2, ky + key() / 2 + font.size() * 0.36f,
					theme::BASE_CONTENT);
			r.pop();
		}
		const float hint_y = keys_top() + (keys_.back().row + 1) * (key() + key_gap()) + S(30);
		ui::hints(r, fonts_.small, { { "\xC3\x97", "Type" }, { "\xE2\x97\x8B", "Delete" }, { "Done", "Save" } },
				kb_x(), hint_y);
		return;
	}
	r.rect(0, 0, 1920, S(126), theme::BASE_100);
	ui::top_bar(r, fonts_, 5, stremio().profile_name());
	r.text(fonts_.page_header, "Settings", MARGIN_X, S(150), theme::BASE_CONTENT);
	const float R = theme::radius_field();
	for (int i = 0; i < (int)items_.size(); i++) {
		const Item &item = items_[i];
		const float y = items_top() + i * (item_h() + item_gap());
		const Color tone = item.danger ? theme::ERROR : theme::PRIMARY;
		ui::begin_focus(r, MARGIN_X, y, item_w(), item_h(), R, item.focus, 1.03f, tone);
		r.rounded_rect(MARGIN_X, y, item_w(), item_h(), R, item.danger ? mix(theme::BASE_200, theme::ERROR, 0.2f) : theme::BASE_200);
		r.text(fonts_.card_title, item.label, MARGIN_X + S(28), y + item_h() / 2 + S(9), item.danger ? theme::ERROR : theme::BASE_CONTENT);
		const float vw = fonts_.body.measure(item.value);
		r.text(fonts_.body, item.value, MARGIN_X + item_w() - S(28) - vw, y + item_h() / 2 + S(8), theme::BASE_CONTENT_MUTED);
		ui::end_focus(r, MARGIN_X, y, item_w(), item_h(), R, item.focus);
	}
	const float info_y = items_top() + items_.size() * (item_h() + item_gap()) + S(40);
	r.text(fonts_.body, std::string("Stremio PS4 ") + APP_VERSION, MARGIN_X, info_y, theme::BASE_CONTENT_MUTED);
	bar_.draw(r, fonts_);
}
