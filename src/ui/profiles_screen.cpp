#include "profiles_screen.h"

#include "../core/stremio.h"
#include "../platform/platform.h"
#include "components.h"
#include "home_screen.h"
#include "theme.h"

#include <algorithm>
#include <cmath>

namespace {

using theme::S;

const float W = 1920, H = 1080;

} // namespace

ProfilesScreen::ProfilesScreen(Fonts &fonts, Navigator &nav) : fonts_(fonts), nav_(nav) {
	// Notflix's six fixed local profiles (screenshot): Perfil 1 (PRIMARY,
	// blue), Sam (KIDS, yellow), Ana (blue), Leo (green), Eva (purple),
	// Max (gold). Stored in profiles.txt as name + kids flag, like before.
	profiles_.push_back({ "Perfil 1", false, 0x2E7DE9 });
	profiles_.push_back({ "Sam", true, 0xF5B81D });
	profiles_.push_back({ "Ana", false, 0x2E7DE9 });
	profiles_.push_back({ "Leo", false, 0x2ECC71 });
	profiles_.push_back({ "Eva", false, 0x8E44AD });
	profiles_.push_back({ "Max", false, 0xF2A900 });
	std::string current = stremio().profile_name();
	if (current == "Kids") current = "Sam"; // v1.4.0 stored the KIDS profile under this name
	for (size_t i = 0; i < profiles_.size(); i++) {
		if (profiles_[i].name == current) selected_ = (int)i;
	}
}

void ProfilesScreen::open_pin_overlay(const Profile &target) {
	// Leaving a KIDS profile for a non-KIDS one asks for the KIDS
	// profile's PIN; otherwise the PIN belongs to the profile entered.
	const bool leaving_kids = stremio().is_kids_profile() && !target.kids;
	pin_profile_ = leaving_kids ? stremio().profile_name() : target.name;
	pin_prompt_ = leaving_kids ? "Enter PIN to leave Kids" : "Enter PIN for " + target.name;
	pin_target_ = target;
	pin_draft_.clear();
	pin_error_.clear();
	pin_shake_ = 0;
	pin_keys_.clear();
	const char *labels[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "Delete", "0", "Cancel" };
	for (int i = 0; i < 12; i++) pin_keys_.push_back({ labels[i], i % 3, i / 3 });
	pin_key_ = 0;
	pin_open_ = true;
}

void ProfilesScreen::switch_profile(const Profile &p) {
	stremio().set_profile(p.name, p.kids);
	nav_.replace_root(std::unique_ptr<Screen>(new HomeScreen(fonts_, nav_)));
}

void ProfilesScreen::verify_pin() {
	if (pin_draft_ == stremio().profile_pin(pin_profile_)) {
		pin_open_ = false;
		switch_profile(pin_target_);
		return;
	}
	// Wrong PIN: shake, clear the field, stay on the overlay.
	pin_error_ = "Wrong PIN";
	pin_draft_.clear();
	pin_shake_ = 0.45f;
}

void ProfilesScreen::press_pin_key(const PinKey &k) {
	if (k.label == "Delete") {
		if (!pin_draft_.empty()) pin_draft_.pop_back();
	} else if (k.label == "Cancel") {
		pin_open_ = false;
	} else if (pin_draft_.size() < 4) {
		pin_draft_ += k.label;
		pin_error_.clear();
		if (pin_draft_.size() == 4) verify_pin();
	}
}

int ProfilesScreen::pin_key_at(int col, int row) const {
	if (col < 0 || col > 2 || row < 0 || row > 3) return -1;
	return row * 3 + col;
}

void ProfilesScreen::update(double dt, uint32_t pressed) {
	if (pin_open_) {
		// Numeric PIN overlay: D-pad moves, × types, ○ cancels.
		const PinKey &k = pin_keys_[pin_key_];
		if (pressed & platform::BUTTON_LEFT) {
			const int i = pin_key_at(k.col - 1, k.row);
			if (i >= 0) pin_key_ = i;
		}
		if (pressed & platform::BUTTON_RIGHT) {
			const int i = pin_key_at(k.col + 1, k.row);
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
		if (pressed & platform::BUTTON_BACK) pin_open_ = false;
		if (pin_shake_ > 0) pin_shake_ = std::max(0.0f, pin_shake_ - (float)dt);
		for (size_t i = 0; i < pin_keys_.size(); i++) {
			pin_keys_[i].focus = ui::approach(pin_keys_[i].focus, (int)i == pin_key_ ? 1.0f : 0.0f, dt);
		}
		return;
	}
	if (pressed & platform::BUTTON_LEFT) selected_ = std::max(0, selected_ - 1);
	if (pressed & platform::BUTTON_RIGHT) selected_ = std::min((int)profiles_.size() - 1, selected_ + 1);
	if (pressed & platform::BUTTON_BACK) {
		if (stremio().needs_profile_pick()) return; // first launch: pick one to continue
		nav_.pop();
		return;
	}
	if (pressed & platform::BUTTON_ACCEPT) {
		const Profile &p = profiles_[selected_];
		// A PIN on the profile being entered — or on the KIDS profile
		// being left — gates the switch; without a PIN it is instant.
		const bool leaving_kids = stremio().is_kids_profile() && !p.kids;
		const std::string pin_name = leaving_kids ? stremio().profile_name() : p.name;
		if (!stremio().profile_pin(pin_name).empty()) {
			open_pin_overlay(p);
		} else {
			switch_profile(p);
		}
		return;
	}
	for (size_t i = 0; i < profiles_.size(); i++) {
		profiles_[i].focus = ui::approach(profiles_[i].focus, (int)i == selected_ ? 1.0f : 0.0f, dt);
	}
}

void ProfilesScreen::draw(Renderer &r) {
	// Red wordmark, centred (Bebas Neue, larger than the top-bar wordmark).
	// Its own Font (wordmark_large): resizing the shared wordmark here
	// and back cleared its glyph atlas every frame (see screen.h).
	const std::string word = "STREMIO";
	const float ww = fonts_.wordmark_large.measure(word);
	r.text(fonts_.wordmark_large, word, (W - ww) / 2, S(150), theme::PRIMARY);

	// Huge light title (Notflix's is regular weight, not bold).
	const std::string title = "Who's watching?";
	const float tw = fonts_.display.measure(title);
	r.text(fonts_.display, title, (W - tw) / 2, S(280), theme::BASE_CONTENT);
	const std::string sub = "Select a profile to continue";
	const float sw = fonts_.body.measure(sub);
	r.text(fonts_.body, sub, (W - sw) / 2, S(330), theme::BASE_CONTENT_MUTED);

	const float d = S(150), gap = S(90);
	const float total = profiles_.size() * d + (profiles_.size() - 1) * gap;
	float x = (W - total) / 2;
	const float cy = S(460);
	for (size_t i = 0; i < profiles_.size(); i++) {
		const Profile &p = profiles_[i];
		const float f = p.focus;
		// Thin dark ring around every circle; the focused one gets a thin
		// white ring instead (Notflix), not a solid white disc behind it.
		if (f > 0.02f) {
			r.rounded_rect(x - S(6), cy - S(6), d + S(12), d + S(12), (d + S(12)) / 2, theme::BASE_CONTENT.with_alpha(f));
		} else {
			r.rounded_rect(x - S(2), cy - S(2), d + S(4), d + S(4), (d + S(4)) / 2, theme::BASE_300);
		}
		r.rounded_rect(x, cy, d, d, d / 2, rgb(p.color));
		if (p.kids) {
			// KIDS in white condensed capitals inside the yellow circle
			// (wordmark_small: the same face at the hero-label size).
			const std::string k = "KIDS";
			const float kw = fonts_.wordmark_small.measure(k);
			r.text(fonts_.wordmark_small, k, x + (d - kw) / 2, cy + d / 2 + fonts_.wordmark_small.size() * 0.36f,
					theme::BASE_CONTENT);
		} else {
			const std::string initial = p.name.substr(0, 1);
			const float iw = fonts_.display.measure(initial);
			r.text(fonts_.display, initial, x + (d - iw) / 2, cy + d / 2 + fonts_.display.size() * 0.36f,
					theme::BASE_CONTENT);
		}
		const std::string name = p.name;
		if (p.kids) {
			// "Sam KIDS": the name in white, "KIDS" in small red capitals
			// right after it, like Notflix's.
			const std::string kids = "KIDS";
			const float nw = fonts_.body.measure(name);
			const float kw = fonts_.small.measure(kids);
			const float total_w = nw + S(10) + kw;
			float nx = x + (d - total_w) / 2;
			nx += r.text(fonts_.body, name, nx, cy + d + S(44), theme::BASE_CONTENT);
			r.text(fonts_.small, kids, nx + S(10), cy + d + S(44), theme::PRIMARY);
		} else {
			const float nw = fonts_.body.measure(name);
			r.text(fonts_.body, name, x + (d - nw) / 2, cy + d + S(44), theme::BASE_CONTENT);
		}
		if (i == 0) {
			// "PRIMARY" in yellow under the first profile, with a small
			// yellow star badge at the circle's bottom-right edge.
			const std::string primary = "PRIMARY";
			const float pw = fonts_.small.measure(primary);
			r.text(fonts_.small, primary, x + (d - pw) / 2, cy + d + S(76), theme::WARNING);
			const float sd = S(30), sx = x + d - S(6) - sd / 2, sy = cy + d - S(6) - sd / 2;
			r.rounded_rect(sx, sy, sd, sd, sd / 2, theme::WARNING);
			const std::string star = "\xE2\x98\x85";
			const float stw = fonts_.small.measure(star);
			r.text(fonts_.small, star, sx + (sd - stw) / 2, sy + sd / 2 + fonts_.small.size() * 0.36f, theme::BASE_CONTENT);
		}
		x += d + gap;
	}

	const std::string hint = "Hold to manage profile";
	const float hw = fonts_.small.measure(hint);
	r.text(fonts_.small, hint, (W - hw) / 2, H - S(80), theme::BASE_CONTENT_MUTED);

	if (!pin_open_) return;
	// PIN entry overlay: dimmed picker behind, centred panel, 4 masked
	// digits, numeric keys in the Settings/search keyboard style.
	r.rect(0, 0, W, H, theme::BASE_100.with_alpha(0.85f));
	const float pw = S(560), ph = S(640);
	const float px = (W - pw) / 2, py = (H - ph) / 2;
	float shake_x = 0;
	if (pin_shake_ > 0) shake_x = std::sin(pin_shake_ * 50.0f) * S(10) * (pin_shake_ / 0.45f);
	r.rounded_rect(px + shake_x, py, pw, ph, theme::radius_box(), theme::BASE_200);
	const float tw2 = fonts_.section.measure(pin_prompt_);
	r.text(fonts_.section, pin_prompt_, px + (pw - tw2) / 2, py + S(120), theme::BASE_CONTENT);
	// Masked digits: filled dot per typed digit, hollow dot per missing one.
	const std::string filled = "\xE2\x80\xA2", empty = "\xE2\x97\x8B";
	const float dot_w = fonts_.display.measure(filled);
	const float dots_w = 4 * dot_w + 3 * S(24);
	float dx = px + (pw - dots_w) / 2;
	for (int i = 0; i < 4; i++) {
		const std::string &dot = i < (int)pin_draft_.size() ? filled : empty;
		r.text(fonts_.display, dot, dx, py + S(220), i < (int)pin_draft_.size() ? theme::BASE_CONTENT : theme::BASE_CONTENT_MUTED);
		dx += dot_w + S(24);
	}
	if (!pin_error_.empty()) {
		const float ew = fonts_.body.measure(pin_error_);
		r.text(fonts_.body, pin_error_, px + (pw - ew) / 2, py + S(270), theme::ERROR);
	}
	const float ksize = S(72), kgap = S(12);
	const float kw = 3 * ksize + 2 * kgap;
	const float kx = px + (pw - kw) / 2, ky = py + S(320);
	for (const PinKey &k : pin_keys_) {
		const float x = kx + k.col * (ksize + kgap);
		const float ky2 = ky + k.row * (ksize + kgap);
		const float f = k.focus;
		ui::begin_focus(r, x, ky2, ksize, ksize, theme::radius_field(), f);
		r.rounded_rect(x, ky2, ksize, ksize, theme::radius_field(), mix(theme::BASE_200, theme::PRIMARY, 0.35f * f));
		Font &font = k.label.size() > 1 ? fonts_.small : fonts_.card_title;
		r.text(font, k.label, x + (ksize - font.measure(k.label)) / 2, ky2 + ksize / 2 + font.size() * 0.36f,
				theme::BASE_CONTENT);
		r.pop();
	}
	ui::hints(r, fonts_.small, { { "\xC3\x97", "Type" }, { "\xE2\x97\x8B", "Cancel" } },
			px + (pw - ui::hints_width(fonts_.small, { { "\xC3\x97", "Type" }, { "\xE2\x97\x8B", "Cancel" } })) / 2,
			py + ph - S(30));
}
