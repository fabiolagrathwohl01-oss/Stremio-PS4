// Shared UI types: fonts and the screen interface.
#pragma once

#include "../render/font.h"
#include "../render/renderer.h"
#include "theme.h"

#include <cstdint>
#include <memory>

struct Fonts {
	Font page_header; // bold
	Font section;     // semibold
	Font card_title;  // medium
	Font body;        // regular
	Font small;       // regular (controller hints, details)
	Font subtitle;    // semibold, large (video subtitles)
	Font wordmark;    // Bebas Neue (Notflix-style condensed wordmark); falls
	                  // back to Inter Bold when the file is missing
	// Same face at fixed sizes, so drawing never resizes a shared font:
	// Font::set_size() clears the glyph atlas, and resizing the wordmark
	// every frame (hero label 24 <-> top bar 56) re-uploaded the whole
	// 1024x1024 atlas twice a frame — the home page's judder ("tremida").
	Font wordmark_small; // Bebas Neue at the hero label size (S(24))
	Font wordmark_large; // Bebas Neue at the profile-picker size (S(76))
	Font display;     // regular, huge ("Who's watching?")
	Font row_title;   // regular (row titles, like Notflix's "Popular")

	// Sizes for the current UI scale (subtitles keep theirs).
	void resize() {
		page_header.set_size(theme::size_page_header());
		section.set_size(theme::size_section_header());
		card_title.set_size(theme::size_card_title());
		body.set_size(theme::size_body());
		small.set_size(theme::size_small());
		wordmark.set_size(theme::size_wordmark());
		wordmark_small.set_size((int)theme::S(24));
		wordmark_large.set_size(theme::size_wordmark_large());
		display.set_size(theme::size_display());
		row_title.set_size(theme::size_row_title());
	}
};

class Screen {
public:
	virtual ~Screen() = default;
	// `pressed` = platform::Button flags pressed this frame (with auto-repeat).
	virtual void update(double dt, uint32_t pressed) = 0;
	virtual void draw(Renderer &r) = 0;
};

// Screen stack: Home -> Details -> Player. Changes are applied after the
// current frame, so a screen may pop itself from its own update().
class Navigator {
public:
	virtual ~Navigator() = default;
	virtual void push(std::unique_ptr<Screen> screen) = 0;
	virtual void pop() = 0;
	// Replaces the bottom screen (switching tabs) and drops everything above.
	virtual void replace_root(std::unique_ptr<Screen> screen) = 0;
};
