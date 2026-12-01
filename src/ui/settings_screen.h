// Settings tab: account (sign out), UI scale, video player choice, build info.
#pragma once

#include "screen.h"
#include "tab_bar.h"

#include <string>
#include <vector>

class SettingsScreen : public Screen {
public:
	SettingsScreen(Fonts &fonts, Navigator &nav);
	void update(double dt, uint32_t pressed) override;
	void draw(Renderer &r) override;

private:
	enum Action { SIGN_OUT, SIGN_IN, UI_SCALE, VIDEO_PLAYER, TMDB_KEY, PROFILE_PIN, KIDS_AGE_LIMIT, CARD_SIZE, CARD_OPEN_DELAY, AUTOPLAY_PRIORITY, AUTOPLAY_QUALITY, AUTOPLAY_AUDIO, ADDON_STATUS, TEST_TORRENT };
	struct Item {
		Action action;
		std::string label, value;
		bool danger = false; // daisyUI btn-error look (sign-out confirmation)
		float focus = 0;
	};
	void refresh_items();
	void activate();
	void step_scale(int steps);
	void cycle_autoplay(Action action, int dir); // LEFT/RIGHT (or ×) on an autoplay item
	void cycle_kids_age(int dir); // LEFT/RIGHT (or ×); gated on the KIDS PIN when set
	void cycle_card_size(int dir);
	void cycle_card_delay(int dir);

	// TMDB API key editor: an on-screen keyboard overlay (a-z, 0-9, like
	// the search keyboard). "Done" saves, ○ deletes (and leaves the editor
	// when the field is empty). Saving "" clears the custom key, falling
	// back to the embedded default.
	struct Key {
		std::string label, text;
		int col, row, span;
		float focus = 0;
	};
	void build_keys();
	int key_at(int col, int row) const;
	void press_key(const Key &k);
	void save_key();

	// Profile PIN editor / verifier (v1.4.5): the same Key grid, numeric
	// keys only (0-9, Delete, Cancel, Done). Editing saves 4 digits for
	// the current profile via set_profile_pin (empty + Done removes it);
	// verifying gates a KIDS age-limit change on the KIDS profile's PIN.
	enum PinMode { PIN_EDIT, PIN_VERIFY_KIDS_AGE };
	void build_pin_keys();
	int pin_key_at(int col, int row) const;
	void press_pin_key(const Key &k);
	void save_pin();
	void apply_pending_kids_age();

	Fonts &fonts_;
	Navigator &navigator_;
	tabs::TabBar bar_{ tabs::SETTINGS };
	std::vector<Item> items_;
	int index_ = 0;
	bool on_bar_ = false;
	float sign_out_armed_ = 0; // seconds left to confirm sign-out
	bool avplayer_ = false;

	bool editing_key_ = false;
	std::string key_draft_;
	std::vector<Key> keys_;
	int key_ = 0;
	float cursor_time_ = 0;

	bool editing_pin_ = false;
	PinMode pin_mode_ = PIN_EDIT;
	std::string pin_draft_;
	std::string pin_error_;
	std::vector<Key> pin_keys_;
	int pin_key_ = 0;
	int pending_kids_age_ = 7; // age limit to apply once the PIN checks out
};
