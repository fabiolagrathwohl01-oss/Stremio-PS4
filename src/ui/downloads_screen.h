// Downloads screen (replaces the Downloads placeholder): the queued /
// downloading / finished / failed downloads, with offline playback of the
// finished ones. Up/Down moves, X plays a finished download offline,
// cancels a downloading (or queued) one, or retries a failed one; Square
// deletes the focused row's file and record; O goes back.
#pragma once

#include "components.h"
#include "screen.h"

#include <string>

class DownloadsScreen : public Screen {
public:
	DownloadsScreen(Fonts &fonts, Navigator &nav);
	void update(double dt, uint32_t pressed) override;
	void draw(Renderer &r) override;

private:
	void activate(); // X on the focused row
	void play_offline(const std::string &filename, const std::string &meta_id, const std::string &video_id,
			const std::string &title);

	Fonts &fonts_;
	Navigator &navigator_;
	int selected_ = 0;
	float scroll_ = 0;
	int seen_rev_ = -1;
	ui::Toast toast_;
};
