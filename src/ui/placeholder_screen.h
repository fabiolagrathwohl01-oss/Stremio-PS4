// Placeholder for menu items whose feature isn't built yet (Downloads,
// Calendar): a plain screen that says so, instead of a dead menu item.
#pragma once

#include "screen.h"

#include <string>

class PlaceholderScreen : public Screen {
public:
	PlaceholderScreen(Fonts &fonts, Navigator &nav, const std::string &title, const std::string &message);
	void update(double dt, uint32_t pressed) override;
	void draw(Renderer &r) override;

private:
	Fonts &fonts_;
	Navigator &nav_;
	std::string title_, message_;
};
