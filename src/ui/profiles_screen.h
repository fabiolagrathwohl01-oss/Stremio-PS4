// "Who's watching?" (Notflix): six fixed local profiles, stored in
// profiles.txt. Shown on first launch and when the profile in the top bar
// is selected. No account sync.
#pragma once

#include "screen.h"

#include <string>
#include <vector>

class ProfilesScreen : public Screen {
public:
	ProfilesScreen(Fonts &fonts, Navigator &nav);
	void update(double dt, uint32_t pressed) override;
	void draw(Renderer &r) override;

private:
	struct Profile {
		std::string name;
		bool kids;
		uint32_t color; // avatar circle
		float focus = 0;
	};
	std::vector<Profile> profiles_;
	int selected_ = 0;

	// PIN gate (v1.4.5): a profile with a PIN set only switches after the
	// right 4 digits, and leaving a KIDS profile for a non-KIDS one asks
	// for the KIDS profile's PIN first (when one is set).
	struct PinKey {
		std::string label;
		int col, row;
		float focus = 0;
	};
	void open_pin_overlay(const Profile &target);
	void switch_profile(const Profile &target);
	void verify_pin();
	void press_pin_key(const PinKey &k);
	int pin_key_at(int col, int row) const;

	bool pin_open_ = false;
	std::string pin_profile_; // profile whose PIN is being asked for
	std::string pin_prompt_;
	Profile pin_target_; // profile to switch to once the PIN checks out
	std::string pin_draft_;
	std::string pin_error_;
	float pin_shake_ = 0;
	std::vector<PinKey> pin_keys_;
	int pin_key_ = 0;

	Fonts &fonts_;
	Navigator &nav_;
};
