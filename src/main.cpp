// Stremio PS4: native PS4 client (OpenOrbis homebrew), also buildable on
// desktop with SDL2 for development. See README.md.

#include "core/stremio.h"
#include "net/http.h"
#include "net/images.h"
#include "platform/platform.h"
#include "render/font.h"
#include "render/renderer.h"
#include "ui/home_screen.h"
#include "ui/login_screen.h"
#include "ui/profiles_screen.h"
#include "ui/theme.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace {

const int WIDTH = 1920, HEIGHT = 1080;
const int HTTP_WORKERS = 4;
const double REPEAT_DELAY = 0.4, REPEAT_INTERVAL = 0.12;

// Turns held buttons into "pressed this frame" events, with TV-style
// auto-repeat for the directions.
class InputRepeater {
public:
	uint32_t update(uint32_t held, double now) {
		uint32_t pressed = held & ~previous_;
		for (int bit = 0; bit < 32; bit++) {
			const uint32_t b = 1u << bit;
			if (!(platform::DIRECTIONS & b)) {
				continue;
			}
			if (pressed & b) {
				next_repeat_[bit] = now + REPEAT_DELAY;
			} else if ((held & b) && now >= next_repeat_[bit]) {
				pressed |= b;
				next_repeat_[bit] = now + REPEAT_INTERVAL;
			}
		}
		previous_ = held;
		return pressed;
	}

private:
	uint32_t previous_ = 0;
	double next_repeat_[32] = {};
};

bool load_fonts(Fonts &f) {
	auto font = [](const char *file) { return platform::asset_path(std::string("fonts/") + file); };
	// Scripts Inter lacks (subtitles and titles), tried in this order; the
	// big CJK font is opened only when a Chinese/Japanese/Korean character
	// shows up.
	std::vector<std::string> fallbacks;
	for (const char *script : { "Arabic", "Hebrew", "Devanagari", "Bengali", "Tamil", "Telugu", "Malayalam", "Kannada",
				 "Gujarati", "Gurmukhi", "Sinhala", "Thai", "Lao", "Khmer", "Myanmar", "Armenian", "Georgian", "Ethiopic" }) {
		fallbacks.push_back(platform::asset_path(std::string("fonts/NotoSans") + script + "-SemiBold.ttf"));
	}
	fallbacks.push_back(platform::asset_path("fonts/NotoSansCJKsc-Medium.ttf"));
	Font::set_fallbacks(fallbacks);
	bool ok = f.page_header.load(font("Inter-Bold.ttf"), theme::size_page_header()) &&
			f.section.load(font("Inter-SemiBold.ttf"), theme::size_section_header()) &&
			f.card_title.load(font("Inter-Medium.ttf"), theme::size_card_title()) &&
			f.body.load(font("Inter-Regular.ttf"), theme::size_body()) &&
			f.small.load(font("Inter-Regular.ttf"), theme::size_small()) &&
			f.subtitle.load(font("Inter-SemiBold.ttf"), theme::SIZE_SUBTITLE) &&
			f.display.load(font("Inter-Regular.ttf"), theme::size_display()) &&
			f.row_title.load(font("Inter-Regular.ttf"), theme::size_row_title());
	// The Notflix wordmark font (Bebas Neue, SIL OFL): Inter Bold if the
	// file is missing, so a packaging slip can't keep the app from starting.
	// The small (hero label) and large (profile picker) sizes are separate
	// Font objects, loaded once: resizing the shared wordmark every frame
	// cleared its glyph atlas and re-uploaded it, which made the home page
	// judder (see screen.h).
	auto load_wordmark = [&](Font &f, int size) {
		if (f.load(font("BebasNeue-Regular.ttf"), size)) return true;
		platform::log("wordmark font: Bebas Neue missing, using Inter Bold");
		return f.load(font("Inter-Bold.ttf"), size);
	};
	if (!load_wordmark(f.wordmark, theme::size_wordmark())) ok = false;
	if (!load_wordmark(f.wordmark_small, (int)theme::S(24))) ok = false;
	if (!load_wordmark(f.wordmark_large, theme::size_wordmark_large())) ok = false;
	return ok;
}

} // namespace

int main() {
	if (!platform::init(WIDTH, HEIGHT)) {
		platform::log("platform init failed");
		return 1;
	}
	Renderer renderer;
	static Fonts fonts; // large (glyph atlases); keep off the stack
	// Staged start-up, one named stage at a time: a failure used to fall
	// into an infinite loop that presented a black screen forever (the
	// "freezes at start-up, then I have to close everything" bug). Now a
	// graphics/font failure exits cleanly with the stage in the log, and a
	// network failure is retried (the PS4's network may not be up yet at a
	// cold boot) and then shown on screen with a retry option.
	const char *fail_stage = nullptr;
	if (!renderer.init(WIDTH, HEIGHT)) {
		fail_stage = "graphics (shaders)";
	} else {
		theme::load_ui_scale();
		if (!load_fonts(fonts)) {
			fail_stage = "fonts";
		}
	}
	platform::log("renderer+fonts: %s", fail_stage ? fail_stage : "ok");
	if (!fail_stage) {
		// The network may not be up yet at a cold boot: retry a few times
		// with a second between tries before giving up.
		bool http_ok = http::init(HTTP_WORKERS);
		for (int tries = 0; !http_ok && tries < 5; tries++) {
			platform::log("network init failed, retry %d/5", tries + 1);
			const double until = platform::now() + 1.0;
			uint32_t held;
			while (platform::now() < until) {
				platform::poll(held);
				platform::present();
			}
			http_ok = http::init(HTTP_WORKERS);
		}
		if (!http_ok) fail_stage = "network";
		platform::log("http: %s", http_ok ? "ok" : "failed");
	}
	if (fail_stage) {
		platform::log("startup failed: %s", fail_stage);
		if (std::strcmp(fail_stage, "network") != 0) {
			return 1; // no UI is possible without graphics or fonts
		}
		// Network only: the renderer and fonts are up, so show the error
		// and let the user retry (X) or quit cleanly (O) instead of a
		// frozen black screen.
		InputRepeater input;
		uint32_t held = 0;
		bool retry = false;
		while (platform::poll(held) && !platform::should_quit()) {
			const double now = platform::now();
			const uint32_t pressed = input.update(held, now);
			if (pressed & platform::BUTTON_BACK) return 1;
			if (pressed & platform::BUTTON_ACCEPT) {
				if (http::init(HTTP_WORKERS)) {
					retry = true;
					break;
				}
			}
			renderer.begin_frame(theme::BASE_100);
			renderer.text(fonts.page_header, "Couldn't start the network", 120, 300, theme::BASE_CONTENT);
			renderer.text(fonts.body, "Check the PS4's internet connection, then press X to retry or O to quit.",
					120, 360, theme::BASE_CONTENT_MUTED);
			renderer.end_frame();
			platform::present();
		}
		if (!retry) return 1;
		platform::log("network init recovered after retry");
	}

	Stremio &s = stremio();
	s.init();
#if defined(STREMIO_DEV)
	if (!s.logged_in() && getenv("STREMIO_PS4_DEMO")) {
		s.start_demo();
	}
#endif
	platform::log("Stremio PS4 %s", APP_VERSION);
	platform::log("ready");

	// Screen stack: sign-in or Home at the bottom (switched whenever the session
	// changes), with Details and Player pushed on top.
	struct Stack : Navigator {
		std::vector<std::unique_ptr<Screen>> screens;
		std::vector<std::unique_ptr<Screen>> to_push;
		int to_pop = 0;
		std::unique_ptr<Screen> new_root;
		void push(std::unique_ptr<Screen> screen) override { to_push.push_back(std::move(screen)); }
		void pop() override { to_pop++; }
		void replace_root(std::unique_ptr<Screen> screen) override { new_root = std::move(screen); }
		void apply() {
			if (new_root) {
				while (!screens.empty()) screens.pop_back();
				screens.push_back(std::move(new_root));
			}
			for (; to_pop > 0 && screens.size() > 1; to_pop--) screens.pop_back();
			to_pop = 0;
			for (auto &s : to_push) screens.push_back(std::move(s));
			to_push.clear();
		}
		void clear() {
			new_root.reset();
			to_push.clear();
			to_pop = 0;
			while (!screens.empty()) screens.pop_back(); // top first
		}
	} stack;
	int seen_auth_rev = -1;
	int frames = 0;
	InputRepeater input;
	double last = platform::now();
	uint32_t held = 0;
	while (platform::poll(held) && !platform::should_quit()) {
		const double now = platform::now();
		const double dt = std::min(now - last, 0.1);
		last = now;

		http::poll();
		images::update();
		s.update(dt);
		if (s.auth_rev != seen_auth_rev) {
			seen_auth_rev = s.auth_rev;
			stack.clear(); // destroy old screens first (stops link polling / playback)
			if (s.logged_in()) {
				stack.screens.push_back(std::unique_ptr<Screen>(new HomeScreen(fonts, stack)));
				s.refresh();
			} else {
				// Signed out: the public catalog (Popcorn style) instead of
				// the sign-in screen. Signing in is still available from
				// Settings; a successful QR sign-in switches back here via
				// auth_rev and lands on the logged-in Home above.
				if (!s.public_mode()) s.start_public_catalog();
				// First launch: "Who's watching?" before the Home screen.
				if (s.needs_profile_pick()) {
					stack.screens.push_back(std::unique_ptr<Screen>(new ProfilesScreen(fonts, stack)));
				} else {
					stack.screens.push_back(std::unique_ptr<Screen>(new HomeScreen(fonts, stack)));
				}
			}
		}

		Screen &top = *stack.screens.back();
		top.update(dt, input.update(held, now));
		renderer.begin_frame(theme::BASE_100);
		top.draw(renderer);
		renderer.end_frame();
		platform::present();
		stack.apply();
		if (++frames == 1) platform::log("first frame drawn");
	}
#if !defined(STREMIO_PS4)
	std::quick_exit(0);
#endif
	return 0;
}
