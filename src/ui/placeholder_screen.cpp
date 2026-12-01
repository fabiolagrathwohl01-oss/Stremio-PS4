#include "placeholder_screen.h"

#include "../platform/platform.h"
#include "components.h"
#include "theme.h"

namespace {

using theme::S;

const float W = 1920, H = 1080;

} // namespace

PlaceholderScreen::PlaceholderScreen(Fonts &fonts, Navigator &nav, const std::string &title, const std::string &message)
	: fonts_(fonts), nav_(nav), title_(title), message_(message) {}

void PlaceholderScreen::update(double dt, uint32_t pressed) {
	(void)dt;
	if (pressed & platform::BUTTON_BACK) nav_.pop();
}

void PlaceholderScreen::draw(Renderer &r) {
	r.text(fonts_.page_header, title_, S(120), S(200), theme::BASE_CONTENT);
	r.text(fonts_.body, message_, S(120), S(260), theme::BASE_CONTENT_MUTED);
	ui::hints(r, fonts_.small, { { "\xE2\x97\x8B", "Back" } }, S(120), H - S(40));
}
