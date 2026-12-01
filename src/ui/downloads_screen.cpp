// Downloads screen: lists downloads().items() and refreshes whenever
// downloads().rev changes. Offline playback opens PlayerScreen with a URL
// stream whose url is the absolute file path: the FFmpeg backend opens a
// plain path directly (ByteSource::supports() is false for it, so
// avformat_open_input gets the path itself), like any local file.
#include "downloads_screen.h"

#include "../core/downloads.h"
#include "../core/stremio.h"
#include "../platform/platform.h"
#include "player_screen.h"
#include "theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

using theme::S;

const float W = 1920, H = 1080;
const float MARGIN_X = 120;
const float VIEW_W = W - 2 * MARGIN_X;
float title_baseline() { return S(150); }
float rows_top() { return S(215); }
float row_h() { return S(96); }
float row_gap() { return S(12); }
float pitch() { return row_h() + row_gap(); }
float view_h() { return H - S(90) - rows_top(); }

std::string format_size(uint64_t bytes) {
	if (bytes >= (1024ull << 20)) {
		char buf[32];
		snprintf(buf, sizeof(buf), "%.1f GB", bytes / (double)(1024ull << 20));
		return buf;
	}
	if (bytes >= (1024ull << 10)) {
		char buf[32];
		snprintf(buf, sizeof(buf), "%.0f MB", bytes / (double)(1024ull << 10));
		return buf;
	}
	if (bytes >= 1024) {
		char buf[32];
		snprintf(buf, sizeof(buf), "%.0f KB", bytes / 1024.0);
		return buf;
	}
	return std::to_string(bytes) + " B";
}

} // namespace

DownloadsScreen::DownloadsScreen(Fonts &fonts, Navigator &nav) : fonts_(fonts), navigator_(nav) {}

void DownloadsScreen::activate() {
	const std::vector<DownloadManager::Item> &items = downloads().items();
	if (selected_ < 0 || selected_ >= (int)items.size()) return;
	const DownloadManager::Item item = items[selected_]; // copy: X may mutate the list
	switch (item.state) {
		case 2: // done: play the finished file offline
			play_offline(item.filename, item.meta_id, item.video_id, item.title);
			break;
		case 1: // downloading: cancel it
			downloads().cancel(item.key);
			toast_.show("Download cancelled");
			break;
		case 0: // queued: cancel it
			downloads().cancel(item.key);
			toast_.show("Download cancelled");
			break;
		case 3: // failed: retry from the stored stream, if it's still there
			if (downloads().retry(item.key)) {
				toast_.show("Retrying download");
			} else {
				toast_.show("Open the title again to retry the download", true);
			}
			break;
		default: break;
	}
}

void DownloadsScreen::play_offline(
		const std::string &filename, const std::string &meta_id, const std::string &video_id, const std::string &title) {
	StreamItem stream;
	stream.source = StreamItem::URL;
	stream.url = downloads().downloads_dir() + filename;
	stream.name = title;
	PlayerScreen::Args args;
	args.stream = stream;
	args.meta_id = meta_id;
	args.video_id = video_id;
	args.title = title;
	// has_meta stays false (no MetaItem is kept for a download), so the
	// player never writes a position back for the download itself; the
	// resume position still comes from the library when the title is in it
	// (PlayerScreen::player_start with these ids).
	navigator_.push(std::unique_ptr<Screen>(new PlayerScreen(fonts_, navigator_, args)));
}

void DownloadsScreen::update(double dt, uint32_t pressed) {
	if (downloads().rev != seen_rev_) {
		seen_rev_ = downloads().rev;
		const int count = (int)downloads().items().size();
		if (selected_ >= count) selected_ = std::max(0, count - 1);
	}
	toast_.update(dt);
	if (pressed & platform::BUTTON_BACK) {
		navigator_.pop();
		return;
	}
	const int count = (int)downloads().items().size();
	if (pressed & platform::BUTTON_UP) selected_ = std::max(0, selected_ - 1);
	if (pressed & platform::BUTTON_DOWN) selected_ = std::min(std::max(0, count - 1), selected_ + 1);
	if (pressed & platform::BUTTON_ACCEPT) activate();
	if (pressed & platform::BUTTON_SQUARE && count > 0 && selected_ < count) {
		const DownloadManager::Item item = downloads().items()[selected_];
		downloads().remove(item.key);
		toast_.show("Download deleted");
	}
	if (count > 0) scroll_ = ui::follow(scroll_, selected_ * pitch(), row_h(), view_h(), dt);
}

void DownloadsScreen::draw(Renderer &r) {
	const std::vector<DownloadManager::Item> &items = downloads().items();

	// Header band (covers rows scrolled under it): top bar and title.
	r.rect(0, 0, W, rows_top() - S(24), theme::BASE_100);
	ui::top_bar(r, fonts_, 3, stremio().profile_name());
	r.text(fonts_.page_header, "Downloads", MARGIN_X, title_baseline(), theme::BASE_CONTENT);

	if (items.empty()) {
		r.text(fonts_.body, "No downloads yet \xE2\x80\x94 use Download on a title's details screen.", MARGIN_X,
				rows_top() + S(40), theme::BASE_CONTENT_MUTED);
	} else {
		for (int i = 0; i < (int)items.size(); i++) {
			const DownloadManager::Item &it = items[i];
			const float y = rows_top() + i * pitch() - scroll_;
			if (y > H - S(80) || y + row_h() < rows_top()) continue;
			const bool focused = i == selected_;
			// Focused row: a red plate behind it, like a focus ring.
			if (focused) r.rounded_rect(MARGIN_X - S(4), y - S(4), VIEW_W + S(8), row_h() + S(8), theme::radius_field(), theme::PRIMARY);
			r.rounded_rect(MARGIN_X, y, VIEW_W, row_h(), theme::radius_field(),
					focused ? theme::BASE_300 : theme::BASE_200);
			r.text(fonts_.card_title, fonts_.card_title.ellipsize(it.title, S(1050)), MARGIN_X + S(24), y + S(38),
					theme::BASE_CONTENT);
			r.text(fonts_.small, fonts_.small.ellipsize(it.filename, S(1050)), MARGIN_X + S(24), y + S(70),
					theme::BASE_CONTENT_MUTED);
			// Right side: the state, and a progress bar while downloading.
			const float rx = W - MARGIN_X - S(24);
			std::string state;
			switch (it.state) {
				case 0: state = "Queued"; break;
				case 1:
					state = it.total_bytes > 0
							? "Downloading " + std::to_string(it.downloaded_bytes * 100 / it.total_bytes) + "%"
							: "Downloading \xE2\x80\xA6";
					break;
				case 2: state = "Done \xC2\xB7 " + format_size(it.total_bytes); break;
				case 3: state = "Failed: " + it.error; break;
				default: break;
			}
			const float state_w = fonts_.body.measure(state);
			// The error is long: ellipsize it to the right-hand column.
			const std::string shown = state_w > S(560) ? fonts_.body.ellipsize(state, S(560)) : state;
			r.text(fonts_.body, shown, rx - fonts_.body.measure(shown), y + S(38),
					it.state == 3 ? theme::ERROR : theme::BASE_CONTENT);
			if (it.state == 1 && it.total_bytes > 0) {
				ui::progress(r, rx - S(560), y + S(62), S(560), S(8),
						(float)((double)it.downloaded_bytes / (double)it.total_bytes));
			} else if (it.state == 1) {
				// Unknown total (still finding peers): an indeterminate bar.
				ui::progress(r, rx - S(560), y + S(62), S(560), S(8), 0.0f);
			}
		}
	}

	// Hints: the X action depends on the focused row.
	std::string cross = "Play";
	if (!items.empty() && selected_ < (int)items.size()) {
		switch (items[selected_].state) {
			case 0:
			case 1: cross = "Cancel"; break;
			case 2: cross = "Play"; break;
			case 3: cross = "Retry"; break;
			default: break;
		}
	}
	ui::hints(r, fonts_.small,
			{ { "\xC3\x97", cross }, { "Square", "Delete" }, { "\xE2\x97\x8B", "Back" } }, MARGIN_X, H - S(40));
	toast_.draw(r, fonts_.body, W / 2, S(100));
}
