#include "details_screen.h"

#include "../core/downloads.h"
#include "../core/stremio.h"
#include "../core/tmdb.h"
#include "../net/images.h"
#include "../platform/platform.h"
#include "player_screen.h"
#include "theme.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace {

using theme::S;

const float W = 1920, H = 1080;
const float MARGIN = 120;
float row_h() { return S(84); }
float row_gap() { return S(10); }
float play_button_y() { return S(450); }
float play_button_w() { return S(260); }
float play_button_h() { return S(64); }
// Extras blocks above the lists: the cast row (heading + S(64) circles +
// name + character) and the "Anteriormente..." block (heading + up to 3
// overview lines). Both start at S(525), just below the buttons.
float extras_top() { return S(525); }
float cast_block_h() { return S(140); }
float recap_block_h() { return S(115); }
// Add-on filter: a smaller version of the home tab bar, over the streams.
float chip_h() { return S(46); }
float chip_min_w() { return S(110); }
float box_pad() { return S(6); }
float box_h() { return chip_h() + 2 * box_pad(); }
float filter_space() { return box_h() + S(18); } // taken from the top of the streams list
float caps_w() { return S(110); } // the L1 / R1 marks after the box

// Add-ons decorate stream names with emoji; Inter (and the PS4, which has no
// font fallback) can't draw them, so drop those code points. Flags (pairs of
// regional indicators, e.g. audio languages) become their letters ("GB").
// Lines are joined with separators, and lines left with nothing readable
// (e.g. only the slashes between flags) are dropped.
std::string clean(const std::string &text) {
	std::string out, line;
	auto flush = [&]() {
		const bool readable = std::any_of(line.begin(), line.end(), [](char ch) { return isalnum((unsigned char)ch); });
		const size_t a = line.find_first_not_of(' '), b = line.find_last_not_of(' ');
		if (readable) out += (out.empty() ? "" : "  \xC2\xB7  ") + line.substr(a, b - a + 1);
		line.clear();
	};
	size_t i = 0;
	while (i < text.size()) {
		const size_t start = i;
		const uint32_t c = next_codepoint(text, i);
		if (c >= 0x1F1E6 && c <= 0x1F1FF) {
			line += (char)('A' + (c - 0x1F1E6));
			continue;
		}
		if ((c >= 0x2600 && c <= 0x27BF) || c >= 0x1F000 || c == 0xFE0F || c == 0x200D) continue;
		if (c == '\n' || c == '\r') {
			flush();
			continue;
		}
		if (c == '\t') {
			line += ' ';
			continue;
		}
		line.append(text, start, i - start);
	}
	flush();
	return out;
}

// "56 seeders", coloured by how quickly the torrent is likely to start.
void seeders_badge(int seeders, std::string &text, Color &bg) {
	if (seeders < 0) return;
	text = std::to_string(seeders) + (seeders == 1 ? " seeder" : " seeders");
	bg = seeders >= 15 ? theme::SUCCESS : seeders >= 5 ? theme::WARNING : theme::ERROR;
}

// "IMDb 9.0  2025 · 167 min" from the loaded meta (rating, year, runtime;
// series get a trailing en-dash on the year). "" when nothing is known.
std::string meta_line(const MetaItem &m, const std::string &type) {
	std::string line;
	if (m.rating > 0 && !m.rating_source.empty()) {
		char buf[16];
		snprintf(buf, sizeof(buf), "%.1f", m.rating);
		line = m.rating_source + " " + buf;
	}
	std::string rest;
	if (m.release_info.size() >= 4 && std::isdigit((unsigned char)m.release_info[0]) &&
			std::isdigit((unsigned char)m.release_info[1]) && std::isdigit((unsigned char)m.release_info[2]) &&
			std::isdigit((unsigned char)m.release_info[3])) {
		rest = m.release_info.substr(0, 4) + (type == "series" ? "\xE2\x80\x93" : "");
	}
	if (m.runtime_min > 0) {
		if (!rest.empty()) rest += " \xC2\xB7 ";
		rest += std::to_string(m.runtime_min) + " min";
	}
	if (!rest.empty()) line += (line.empty() ? "" : "  ") + rest;
	return line;
}

} // namespace

float DetailsScreen::lists_top() const {
	// "Episodes" / "Streams" titles: below the buttons, plus the cast row,
	// the "Anteriormente..." block and the "Onde assistir (BR)" block
	// when they are showing.
	if (cast_.empty() && season_overview_.empty() && watch_lines().empty()) return S(560);
	float top = extras_top() + S(15);
	if (!cast_.empty()) top += cast_block_h();
	if (!season_overview_.empty()) top += recap_block_h();
	top += watch_block_h();
	return top;
}

std::vector<std::string> DetailsScreen::watch_lines() const {
	auto join = [](const std::vector<std::string> &names) {
		std::string out;
		for (const std::string &n : names) {
			if (!out.empty()) out += ", ";
			out += n;
		}
		return out;
	};
	std::vector<std::string> lines;
	if (!watch_flatrate_.empty()) lines.push_back("Streaming: " + join(watch_flatrate_));
	if (!watch_buy_.empty()) lines.push_back("Comprar: " + join(watch_buy_));
	if (!watch_rent_.empty()) lines.push_back("Alugar: " + join(watch_rent_));
	return lines;
}

float DetailsScreen::watch_block_h() const {
	// Heading (S(26) offset) + one S(26) line per group starting at
	// S(56) + the attribution line + S(30) of breathing room.
	const size_t n = watch_lines().size();
	if (n == 0) return 0;
	return S(56) + (float)n * S(26) + S(30);
}

float DetailsScreen::list_y() const { return lists_top() + S(30); }
float DetailsScreen::list_h() const { return H - S(90) - list_y(); }

int DetailsScreen::episode_rows() const {
	// Series get the "mark whole series as watched" row at the top (row 0)
	// and the "Episódio aleatório ótimo" row at the bottom (last row);
	// the videos sit between them.
	return (int)meta_.videos.size() + (target_.type == "series" ? 2 : 0);
}

bool DetailsScreen::all_episodes_watched() const {
	if (meta_.videos.empty()) return false;
	for (const Video &v : meta_.videos) {
		if (!stremio().is_episode_watched(target_.meta_id, v.id)) return false;
	}
	return true;
}

DetailsScreen::DetailsScreen(Fonts &fonts, Navigator &nav, const Target &target)
	: fonts_(fonts), nav_(nav), target_(target), auto_play_(target.auto_play) {
	Stremio &s = stremio();
	if (target_.tmdb_id > 0) {
		// TMDB title: the meta comes from the card (the add-ons don't know
		// "tmdb:<id>"); the streams need the IMDb id, resolved lazily.
		MetaItem meta;
		meta.id = "tmdb:" + std::to_string(target_.tmdb_id);
		meta.type = target_.type;
		meta.name = target_.name;
		meta.poster = target_.poster;
		meta.release_info = target_.release_info;
		meta.description = target_.description;
		if (!target_.images.empty()) meta.background = target_.images[0];
		meta_ = meta;
		has_meta_ = true;
		description_ = clean(meta.description);
		streams_loading_ = true;
		streams_status_ = "Finding streams\xE2\x80\xA6";
		resolve_tmdb();
		return;
	}
	if (const LibraryItem *item = s.library_item(target_.meta_id)) {
		video_id_ = item->resume_video_id();
	} else if (target_.type != "series") {
		video_id_ = target_.meta_id; // movies: the meta id is the video id
	}
	std::weak_ptr<int> alive = alive_;
	s.request_meta(target_.type, target_.meta_id, [this, alive](bool ok, const MetaItem &meta, const std::string &error) {
		if (alive.expired()) return;
		if (ok) {
			on_meta(meta);
		} else {
			meta_error_ = error;
			// A failed meta must not leave a series stuck on "Loading
			// episodes…" forever: without the meta there is no episode
			// id, so stop with the real error.
			if (video_id_.empty()) {
				streams_loading_ = false;
				streams_status_ = "Couldn't load details: " + error;
			}
		}
	});
	if (!video_id_.empty()) {
		load_streams(video_id_);
	} else {
		streams_status_ = "Loading episodes\xE2\x80\xA6";
	}
}

// TMDB title: external_ids -> IMDb id -> the add-on meta (episodes for
// series, richer synopsis) and Torrentio streams for that IMDb id. Without
// an IMDb id there is no torrent to play: say so instead of failing.
void DetailsScreen::resolve_tmdb() {
	std::weak_ptr<int> alive = alive_;
	// fetch_imdb_id takes the Stremio type ("series"/"movie") and maps it
	// to TMDB's tv//movie/ path itself.
	tmdb().fetch_imdb_id(target_.type, target_.tmdb_id, [this, alive](bool ok, const std::string &imdb, const std::string &error) {
		if (alive.expired()) return;
		if (!ok) {
			// A transport failure, not "no torrent": show the real reason
			// instead of the generic message.
			streams_loading_ = false;
			streams_status_ = "Couldn't reach TMDB: " + error;
			return;
		}
		if (imdb.empty()) {
			streams_loading_ = false;
			streams_status_ = "Sem torrent disponível para este título.";
			return;
		}
		// The title logo for the Notflix-style header (TMDB logos).
		std::weak_ptr<int> alive_logo = alive;
		tmdb().fetch_details(target_.type, target_.tmdb_id, [this, alive_logo](bool ok2, const TmdbDetails &d, const std::string &) {
			if (alive_logo.expired() || !ok2 || d.logo_path.empty()) return;
			logo_url_ = tmdb().poster_url(d.logo_path);
		});
		std::weak_ptr<int> alive2 = alive_;
		stremio().request_meta(target_.type, imdb, [this, alive2, imdb](bool ok2, const MetaItem &meta, const std::string &) {
			if (alive2.expired()) return;
			if (ok2) {
				on_meta(meta); // drives video_id_ + load_streams, incl. episodes
			} else if (target_.type != "series") {
				video_id_ = imdb;
				load_streams(imdb);
			} else {
				streams_loading_ = false;
				streams_status_ = "Sem torrent disponível para este título.";
			}
		});
	});
}

void DetailsScreen::on_meta(const MetaItem &meta) {
	has_meta_ = true;
	meta_ = meta;
	description_ = clean(meta.description);
	if (!meta.logo.empty()) logo_url_ = meta.logo; // Cinemeta title logo
	if (!meta.name.empty()) target_.name = meta.name;
	if (!meta.release_info.empty()) target_.release_info = meta.release_info;
	if (!meta.landscape_images().empty()) target_.images = meta.landscape_images();
	episodes_list_.focus.assign(episode_rows(), 0.0f);
	if (video_id_.empty()) {
		video_id_ = meta_.direct_video_id();
		if (video_id_.empty()) {
			for (const Video &v : meta_.videos) { // first regular-season episode
				if (v.season > 0) {
					video_id_ = v.id;
					break;
				}
			}
			if (video_id_.empty() && !meta_.videos.empty()) video_id_ = meta_.videos[0].id;
		}
		if (!video_id_.empty()) load_streams(video_id_);
	}
	// Start the episode list on the current episode (row 0 is the
	// "mark whole series as watched" row for series).
	for (size_t i = 0; i < meta_.videos.size(); i++) {
		if (meta_.videos[i].id == video_id_) episodes_list_.selected = (int)i + (target_.type == "series" ? 1 : 0);
	}
	if (meta_.videos.size() > 1 && streams_.empty()) column_ = 0;
	request_extras();
}

// Cast row + previous-season recap, once the meta is loaded and the TMDB
// id is known. Cinemeta titles only carry the tt-id, so the TMDB id is
// resolved first through the same /find path the trailer uses — the logic
// is not duplicated here. No TMDB id (or no TMDB key) means no cast row
// and no recap, silently.
void DetailsScreen::request_extras() {
	if (extras_requested_) return;
	extras_requested_ = true;
	if (target_.tmdb_id > 0) {
		fetch_cast_and_season();
		return;
	}
	const std::string imdb = imdb_id_for_trailer();
	if (imdb.empty() || !stremio().tmdb_has_key()) return;
	std::weak_ptr<int> alive = alive_;
	tmdb().fetch_tmdb_id(target_.type, imdb, [this, alive](bool ok, int id, const std::string &) {
		if (alive.expired()) return;
		if (!ok || id <= 0) return;
		target_.tmdb_id = id; // cached: later presses (trailer) skip the lookup
		fetch_cast_and_season();
	});
}

void DetailsScreen::fetch_cast_and_season() {
	fetch_watch_providers(); // same TMDB id, same "no id = nothing" rule
	fetch_episode_ratings(); // same TMDB id, series only, same rule
	std::weak_ptr<int> alive = alive_;
	tmdb().fetch_credits(target_.type, target_.tmdb_id,
			[this, alive](bool ok, const std::vector<TmdbCastMember> &cast, const std::string &) {
				if (alive.expired() || !ok) return;
				// At most 8 shown, in billing order; empty draws nothing.
				cast_.assign(cast.begin(), cast.begin() + std::min<size_t>(cast.size(), 8));
			});
	if (target_.type != "series") return;
	int highest = 0;
	for (const Video &v : meta_.videos) highest = std::max(highest, v.season);
	if (highest < 2) return;
	std::weak_ptr<int> alive2 = alive_;
	tmdb().fetch_season(target_.tmdb_id, highest - 1,
			[this, alive2](bool ok, const TmdbSeason &season, const std::string &) {
				if (alive2.expired() || !ok) return;
				// Empty overview draws nothing.
				season_overview_ = season.overview;
			});
}

// One TMDB season call per distinct season in the loaded episode list
// (specials are season 0 and fetch like any other). A failed season
// leaves its episodes without a rating — the rows simply show none.
void DetailsScreen::fetch_episode_ratings() {
	if (episode_ratings_requested_ || target_.type != "series" || target_.tmdb_id <= 0) return;
	episode_ratings_requested_ = true;
	std::vector<int> seasons;
	for (const Video &v : meta_.videos) {
		if (std::find(seasons.begin(), seasons.end(), v.season) == seasons.end()) seasons.push_back(v.season);
	}
	for (int season : seasons) {
		episode_ratings_pending_++;
		std::weak_ptr<int> alive = alive_;
		tmdb().fetch_season_episodes(target_.tmdb_id, season,
				[this, alive, season](bool ok, const std::vector<TmdbEpisode> &eps, const std::string &) {
					episode_ratings_pending_--;
					if (alive.expired() || !ok) return;
					for (const TmdbEpisode &ep : eps) episode_ratings_[{ season, ep.episode }] = ep;
				});
	}
}

std::string DetailsScreen::episode_rating_text(const Video &v) const {
	const auto it = episode_ratings_.find({ v.season, v.episode });
	if (it == episode_ratings_.end() || it->second.vote_count <= 0) return "";
	char buf[32];
	snprintf(buf, sizeof(buf), "\xE2\x98\x85 %.1f (%d voto%s)", it->second.vote_average, it->second.vote_count,
			it->second.vote_count == 1 ? "" : "s");
	return buf;
}

void DetailsScreen::play_best_unwatched_episode() {
	if (!episode_ratings_ready()) {
		toast_.show(episode_ratings_requested_ ? "Carregando avaliações TMDB\xE2\x80\xA6"
											   : "Sem avaliações TMDB para esta série");
		return;
	}
	// Highest TMDB rating among the unwatched episodes with at least
	// 5 votes; ties go to the episode with more votes. Watched state
	// is the existing one (watched_episodes.txt) — nothing new is read.
	const Video *best = nullptr;
	double best_rating = 0;
	int best_votes = 0;
	for (const Video &v : meta_.videos) {
		if (stremio().is_episode_watched(target_.meta_id, v.id)) continue;
		const auto it = episode_ratings_.find({ v.season, v.episode });
		if (it == episode_ratings_.end() || it->second.vote_count < 5) continue;
		if (!best || it->second.vote_average > best_rating ||
				(it->second.vote_average == best_rating && it->second.vote_count > best_votes)) {
			best = &v;
			best_rating = it->second.vote_average;
			best_votes = it->second.vote_count;
		}
	}
	if (!best) {
		toast_.show("Nenhum episódio não assistido com avaliação", true);
		return;
	}
	// Play it through the existing episode path: move the selection to
	// it, load its streams, and autoplay the best ranked stream once
	// they land — the same auto_play_ path the hero Play button uses.
	for (size_t i = 0; i < meta_.videos.size(); i++) {
		if (meta_.videos[i].id == best->id) episodes_list_.selected = (int)i + 1;
	}
	auto_play_ = true;
	load_streams(best->id);
	column_ = 1;
}

void DetailsScreen::fetch_watch_providers() {
	if (watch_requested_) return;
	watch_requested_ = true;
	if (target_.tmdb_id <= 0) return;
	std::weak_ptr<int> alive = alive_;
	tmdb().fetch_watch_providers(target_.type, target_.tmdb_id,
			[this, alive](bool ok, const TmdbWatchProviders &providers, const std::string &) {
				if (alive.expired() || !ok) return; // failure / no BR entry: show nothing
				watch_flatrate_ = providers.flatrate;
				watch_buy_ = providers.buy;
				watch_rent_ = providers.rent;
			});
}

void DetailsScreen::load_streams(const std::string &video_id) {
	video_id_ = video_id;
	streams_requested_ = true;
	streams_.clear();
	addons_.clear();
	visible_.clear();
	filter_ = 0;
	filter_focused_ = false;
	filter_scroll_ = 0;
	streams_list_ = ListState();
	streams_loading_ = true;
	streams_status_ = "Finding streams\xE2\x80\xA6";
	std::weak_ptr<int> alive = alive_;
	const std::string requested = video_id;
	stremio().request_streams(target_.type, video_id,
			[this, alive, requested](const std::string &, std::vector<StreamItem> &streams, const std::string &) {
				if (alive.expired() || requested != video_id_) return;
				if (!streams.empty() && std::find(addons_.begin(), addons_.end(), streams[0].addon_name) == addons_.end()) {
					addons_.push_back(streams[0].addon_name);
				}
				// Playable streams first, keeping add-on order within each group.
				std::stable_partition(streams.begin(), streams.end(), [](const StreamItem &s) { return !s.playable_url().empty(); });
				const size_t playable_before = std::count_if(streams_.begin(), streams_.end(), [](const StreamItem &s) { return !s.playable_url().empty(); });
				size_t insert_at = playable_before;
				for (StreamItem &st : streams) {
					if (!st.playable_url().empty()) streams_.insert(streams_.begin() + insert_at++, st);
					else streams_.push_back(st);
				}
				streams_list_.focus.clear();
				refilter();
				if (!streams_.empty()) streams_status_.clear();
			},
			[this, alive, requested]() {
				if (alive.expired() || requested != video_id_) return;
				streams_loading_ = false;
				if (streams_.empty()) {
					// Show the real failure (e.g. "Torrentio: network
					// error 0x…") instead of the generic hint: an empty
					// list used to look identical to "no streams exist".
					const std::string &err = stremio().last_streams_error();
					streams_status_ = err.empty()
							? "No streams found. Install a streaming add-on in Stremio to watch this."
							: "Couldn't load streams: " + err;
				}
			});
}

void DetailsScreen::set_filter(int filter) {
	if (filter == filter_) return;
	filter_ = filter;
	streams_list_ = ListState();
	refilter();
}

void DetailsScreen::refilter() {
	visible_.clear();
	const std::string *addon = filter_ > 0 && filter_ <= (int)addons_.size() ? &addons_[filter_ - 1] : nullptr;
	for (size_t i = 0; i < streams_.size(); i++) {
		if (!addon || streams_[i].addon_name == *addon) visible_.push_back((int)i);
	}
	streams_list_.focus.resize(visible_.size(), 0.0f);
	streams_list_.selected = std::max(0, std::min((int)visible_.size() - 1, streams_list_.selected));
}

std::vector<float> DetailsScreen::filter_widths() {
	std::vector<float> w;
	w.push_back(std::max(chip_min_w(), ui::chip_width(fonts_.body, "All")));
	for (const std::string &a : addons_) w.push_back(std::max(chip_min_w(), ui::chip_width(fonts_.body, clean(a))));
	return w;
}

void DetailsScreen::play(const StreamItem &stream, const std::vector<StreamItem> &fallbacks) {
	if (stream.playable_url().empty()) {
		toast_.show(stream.unsupported_reason(), true);
		return;
	}
	PlayerScreen::Args args;
	args.stream = stream;
	args.fallbacks = fallbacks; // autoplay: next ranked streams if this one fails to start
	args.meta_id = target_.meta_id;
	args.type = target_.type;
	args.video_id = video_id_;
	args.title = target_.name;
	if (has_meta_) {
		args.has_meta = true;
		args.meta = meta_;
		if (const Video *v = meta_.find_video(video_id_)) {
			if (target_.type == "series") args.subtitle = MetaItem::video_label(*v);
		}
	}
	nav_.push(std::unique_ptr<Screen>(new PlayerScreen(fonts_, nav_, args)));
}

void DetailsScreen::play_first() {
	if (streams_loading_) {
		toast_.show("Finding streams\xE2\x80\xA6");
		return;
	}
	// Smart autoplay: the ranked order (remembered working stream first,
	// then pt-BR audio, preferred quality, seeders). The first two after
	// the pick are the fallbacks if it fails to start; the manual stream
	// list below stays the override.
	const std::vector<StreamItem> ordered = stremio().autoplay_order(target_.meta_id, video_id_, streams_);
	if (ordered.empty()) {
		toast_.show("No playable streams yet", true);
		return;
	}
	std::vector<StreamItem> fallbacks;
	for (size_t i = 1; i < ordered.size() && fallbacks.size() < 2; i++) fallbacks.push_back(ordered[i]);
	play(ordered[0], fallbacks);
}

std::string DetailsScreen::download_label() const {
	const DownloadManager::Item *it = downloads().find(target_.meta_id, video_id_);
	if (!it) return "Download";
	if (it->state == 2) return "\xE2\x9C\x93 Downloaded";
	if (it->state == 3) return "Download failed";
	if (it->total_bytes == 0) return "Downloading \xE2\x80\xA6";
	return "Downloading " + std::to_string(it->downloaded_bytes * 100 / it->total_bytes) + "%";
}

void DetailsScreen::start_download() {
	if (streams_loading_ || streams_.empty()) {
		toast_.show("Streams still loading \xE2\x80\x94 try again in a moment");
		return;
	}
	if (const DownloadManager::Item *it = downloads().find(target_.meta_id, video_id_)) {
		if (it->state == 2) {
			toast_.show("Already downloaded \xE2\x80\x94 see Downloads");
			return;
		}
		if (it->state == 0 || it->state == 1) {
			toast_.show("Download already in progress");
			return;
		}
		// state 3 (error): fall through and retry.
	}
	// Best ranked stream for the selected video, like Play.
	const std::vector<StreamItem> ordered = stremio().autoplay_order(target_.meta_id, video_id_, streams_);
	if (ordered.empty()) {
		toast_.show("No playable streams yet", true);
		return;
	}
	std::string title = target_.name;
	if (target_.type == "series") {
		if (const Video *v = meta_.find_video(video_id_)) title += " \xE2\x80\x94 " + MetaItem::video_label(*v);
	}
	downloads().start(target_.meta_id, video_id_, title, ordered[0]);
}

std::string DetailsScreen::imdb_id_for_trailer() const {
	if (target_.meta_id.rfind("tt", 0) == 0) return target_.meta_id;
	const size_t colon = video_id_.find(':');
	const std::string head = colon == std::string::npos ? video_id_ : video_id_.substr(0, colon);
	if (head.rfind("tt", 0) == 0) return head;
	return "";
}

void DetailsScreen::play_trailer() {
	if (!trailer_url_.empty()) {
		StreamItem stream;
		stream.source = StreamItem::URL;
		stream.url = trailer_url_;
		stream.name = trailer_name_.empty() ? target_.name + " — Trailer" : trailer_name_;
		stream.addon_name = "YouTube";
		PlayerScreen::Args args;
		args.stream = stream;
		args.type = target_.type;
		args.title = target_.name;
		// meta_id/video_id stay empty and has_meta false: no resume, no
		// library write-back — the trailer must not touch the feature's
		// saved position.
		nav_.push(std::unique_ptr<Screen>(new PlayerScreen(fonts_, nav_, args)));
		return;
	}
	if (trailer_loading_) {
		toast_.show("Loading trailer…");
		return;
	}
	if (target_.tmdb_id <= 0) {
		// Cinemeta title (tt-id only): the trailer needs a TMDB id, so
		// resolve it from the IMDb id first — without this the button
		// could never work on any title opened from a Cinemeta row.
		const std::string imdb = imdb_id_for_trailer();
		if (imdb.empty()) {
			toast_.show("No trailer for this title", true);
			return;
		}
		if (!stremio().tmdb_has_key()) {
			toast_.show("Add a TMDB key in Settings to watch trailers", true);
			return;
		}
		trailer_loading_ = true;
		std::weak_ptr<int> alive = alive_;
		tmdb().fetch_tmdb_id(target_.type, imdb, [this, alive](bool ok, int id, const std::string &error) {
			trailer_loading_ = false;
			if (alive.expired()) return;
			if (!ok) {
				toast_.show("Trailer: " + error, true);
				return;
			}
			if (id <= 0) {
				toast_.show("No trailer for this title", true);
				return;
			}
			target_.tmdb_id = id; // cached: later presses skip the lookup
			play_trailer();
		});
		return;
	}
	if (!stremio().tmdb_has_key()) {
		toast_.show("Add a TMDB key in Settings to watch trailers", true);
		return;
	}
	trailer_loading_ = true;
	std::weak_ptr<int> alive = alive_;
	tmdb().fetch_trailer(target_.type, target_.tmdb_id, [this, alive](bool ok, const std::string &url,
			const std::string &name, const std::string &error) {
		trailer_loading_ = false;
		if (alive.expired()) return;
		if (!ok) {
			toast_.show("Trailer: " + error, true);
			return;
		}
		trailer_url_ = url;
		trailer_name_ = name;
		play_trailer(); // cached now: plays immediately
	});
}

void DetailsScreen::toggle_library() {
	Stremio &s = stremio();
	if (s.in_library(target_.meta_id)) {
		s.remove_from_library(target_.meta_id);
		toast_.show("Removed from your library");
		return;
	}
	MetaItem meta = meta_;
	if (!has_meta_) { // not loaded (yet): what the card showed
		meta.id = target_.meta_id;
		meta.type = target_.type;
		meta.name = target_.name;
		meta.poster = target_.poster;
	}
	s.add_to_library(meta);
	toast_.show("Added to your library");
}

void DetailsScreen::update(double dt, uint32_t pressed) {
	if (pressed & platform::BUTTON_BACK) {
		nav_.pop();
		return;
	}
	// Hero / expanded-card Play: once the streams have landed, play the
	// best ranked one (smart autoplay) or toast when there is none.
	if (auto_play_ && streams_requested_ && !streams_loading_) {
		auto_play_ = false;
		play_first();
		return;
	}
	if (pressed & platform::BUTTON_TRIANGLE) toggle_library();
	if (play_focused_) {
		if (pressed & platform::BUTTON_LEFT) button_ = (button_ + 3) % 4;
		if (pressed & platform::BUTTON_RIGHT) button_ = (button_ + 1) % 4;
		if (pressed & platform::BUTTON_DOWN) play_focused_ = false;
		if (pressed & platform::BUTTON_ACCEPT) {
			if (button_ == 0) play_first();
			else if (button_ == 1) toggle_library();
			else if (button_ == 2) play_trailer();
			else start_download();
		}
		// Still animate below; skip list navigation while on the buttons.
		play_focus_ = ui::approach(play_focus_, 1.0f, dt);
		filter_focus_.resize((int)addons_.size() + 1, 0.0f);
		toast_.update(dt);
		return;
	}
	play_focus_ = ui::approach(play_focus_, 0.0f, dt);
	const bool has_episodes = has_meta_ && meta_.videos.size() > 1;
	if (!has_episodes) column_ = 1;
	const int filters = (int)addons_.size() + 1;
	if (!has_filter()) filter_focused_ = false;
	// L1 / R1 switch the add-on filter from anywhere, like the tabs on home.
	if (has_filter() && (pressed & (platform::BUTTON_L1 | platform::BUTTON_R1))) {
		set_filter((filter_ + ((pressed & platform::BUTTON_R1) ? 1 : -1) + filters) % filters);
	}
	if (filter_focused_) {
		if (pressed & platform::BUTTON_LEFT) {
			if (filter_ > 0) set_filter(filter_ - 1);
			else if (has_episodes) {
				column_ = 0;
				filter_focused_ = false;
			}
		}
		if ((pressed & platform::BUTTON_RIGHT) && filter_ < filters - 1) set_filter(filter_ + 1);
		if ((pressed & (platform::BUTTON_DOWN | platform::BUTTON_ACCEPT)) && !visible_.empty()) filter_focused_ = false;
	} else {
		ListState &list = column_ == 0 ? episodes_list_ : streams_list_;
		const int count = column_ == 0 ? episode_rows() : (int)visible_.size();
		if (pressed & platform::BUTTON_UP) {
			if (column_ == 1 && list.selected == 0 && has_filter()) filter_focused_ = true;
			else if (list.selected == 0) play_focused_ = true;
			list.selected = std::max(0, list.selected - 1);
		}
		if (pressed & platform::BUTTON_DOWN) list.selected = std::max(0, std::min(count - 1, list.selected + 1));
		if ((pressed & platform::BUTTON_LEFT) && has_episodes) column_ = 0;
		if ((pressed & platform::BUTTON_RIGHT) && !streams_.empty()) column_ = 1;
		if (pressed & platform::BUTTON_ACCEPT) {
			if (column_ == 0 && count > 0) {
				if (target_.type == "series" && episodes_list_.selected == 0) {
					// Row 0: mark the whole series as watched (muted and
					// inert once every episode is already watched).
					if (!all_episodes_watched()) {
						std::vector<std::string> ids;
						for (const Video &v : meta_.videos) ids.push_back(v.id);
						stremio().mark_series_watched(target_.meta_id, ids);
						toast_.show("Series marked as watched");
					}
				} else if (target_.type == "series" && episodes_list_.selected == episode_rows() - 1) {
					// Last row: "Episódio aleatório ótimo" — the
					// highest-rated unwatched episode (TMDB, 5+ votes).
					play_best_unwatched_episode();
				} else {
					const int vi = episodes_list_.selected - (target_.type == "series" ? 1 : 0);
					const std::string id = meta_.videos[vi].id;
					if (id != video_id_) load_streams(id);
					column_ = 1;
				}
			} else if (column_ == 1 && count > 0) {
				play(streams_[visible_[streams_list_.selected]]);
			}
		}
	}
	// Animations.
	for (int c = 0; c < 2; c++) {
		ListState &l = c == 0 ? episodes_list_ : streams_list_;
		for (size_t i = 0; i < l.focus.size(); i++) {
			const bool focused = c == column_ && (int)i == l.selected && !(c == 1 && filter_focused_);
			l.focus[i] = ui::approach(l.focus[i], focused ? 1.0f : 0.0f, dt);
		}
		const float view = c == 1 && has_filter() ? list_h() - filter_space() : list_h();
		l.scroll = ui::follow(l.scroll, l.selected * (row_h() + row_gap()), row_h(), view, dt);
	}
	filter_focus_.resize(filters, 0.0f);
	for (int i = 0; i < filters; i++) {
		filter_focus_[i] = ui::approach(filter_focus_[i], (filter_focused_ && i == filter_) ? 1.0f : 0.0f, dt);
	}
	if (has_filter()) { // keep the current chip inside the box when they overflow it
		const std::vector<float> w = filter_widths();
		float start = 0;
		for (int i = 0; i < filter_; i++) start += w[i];
		const float sx = has_episodes ? MARGIN + S(560) + S(48) : MARGIN;
		const float view = W - MARGIN - sx - caps_w() - 2 * box_pad();
		filter_scroll_ = ui::follow(filter_scroll_, start, w[filter_], view, dt);
	}
	toast_.update(dt);
}

void DetailsScreen::draw_list(Renderer &r, ListState &list, const std::vector<ListRow> &rows, int active, float x,
		float y, float w, float h) {
	const float R = theme::radius_field(), pad = S(22);
	for (size_t i = 0; i < rows.size(); i++) {
		const float ry = y + i * (row_h() + row_gap()) - list.scroll;
		if (ry < y - S(6) || ry + row_h() > y + h + S(6)) continue; // only whole rows (the hint line is below)
		const ListRow &row = rows[i];
		const float f = i < list.focus.size() ? list.focus[i] : 0.0f;
		ui::begin_focus(r, x, ry, w, row_h(), R, f, 1.03f);
		r.rounded_rect(x, ry, w, row_h(), R, mix(theme::BASE_200, theme::PRIMARY, 0.35f * f));
		float tx = x + pad;
		if ((int)i == active) { // e.g. the episode whose streams are listed
			ui::status(r, tx + S(6), ry + row_h() / 2);
			tx += S(26);
		}
		float tw = w - (tx - x) - pad;
		const Color title = row.muted ? theme::BASE_CONTENT_MUTED : theme::BASE_CONTENT;
		if (!row.badge.empty()) { // right end of the first line
			const float bw = ui::badge_width(fonts_.small, row.badge), bh = ui::badge_height(fonts_.small);
			const float by = (row.line2.empty() ? ry + row_h() / 2 : ry + S(36) - fonts_.card_title.size() * 0.36f) - bh / 2;
			ui::badge(r, fonts_.small, row.badge, x + w - pad - bw, by, row.badge_bg, theme::BASE_100);
			tw -= bw + S(16);
		}
		if (!row.note.empty()) {
			const float nw = fonts_.body.measure(row.note);
			r.text(fonts_.body, row.note, tx + tw - nw, row.line2.empty() ? ry + row_h() / 2 + S(8) : ry + S(36),
					theme::BASE_CONTENT_MUTED);
			tw -= nw + S(20);
		}
		if (!row.line2.empty()) {
			r.text(fonts_.card_title, fonts_.card_title.ellipsize(row.line1, tw), tx, ry + S(36), title);
			r.text(fonts_.body, fonts_.body.ellipsize(row.line2, w - (tx - x) - pad), tx, ry + S(66), theme::BASE_CONTENT_MUTED);
		} else {
			r.text(fonts_.card_title, fonts_.card_title.ellipsize(row.line1, tw), tx, ry + row_h() / 2 + S(9), title);
		}
		ui::end_focus(r, x, ry, w, row_h(), R, f);
	}
}

void DetailsScreen::draw_filter(Renderer &r, float x, float y, float w) {
	const std::vector<float> widths = filter_widths();
	float total = 0;
	for (float cw : widths) total += cw;
	const float box_w = std::min(total + 2 * box_pad(), w - caps_w());
	const float scroll = total + 2 * box_pad() > box_w ? filter_scroll_ : 0;
	r.rounded_rect(x, y, box_w, box_h(), theme::radius_selector(), theme::BASE_200);
	// The focused chip last, so its ring isn't covered by its neighbours.
	for (int pass = 0; pass < 2; pass++) {
		float cx = x + box_pad() - scroll;
		for (size_t i = 0; i < widths.size(); i++) {
			const float f = i < filter_focus_.size() ? filter_focus_[i] : 0.0f;
			const bool inside = cx >= x + box_pad() - 1 && cx + widths[i] <= x + box_w - box_pad() + 1; // only whole chips
			if (inside && (pass == 0) != (f > 0.5f)) {
				const std::string label = i == 0 ? "All" : clean(addons_[i - 1]);
				ui::chip(r, fonts_.body, label, cx, y + box_pad(), widths[i], chip_h(), (int)i == filter_, f, theme::BASE_200);
			}
			cx += widths[i];
		}
	}
	const float hy = y + box_h() / 2 + fonts_.small.size() * 0.36f;
	const float kx = x + box_w + S(18);
	ui::kbd(r, fonts_.small, "R1", kx + ui::kbd_width(fonts_.small, "L1") + S(8), hy);
	ui::kbd(r, fonts_.small, "L1", kx, hy);
}

void DetailsScreen::draw(Renderer &r) {
	// Backdrop full-bleed, faded into the canvas at the bottom (Netflix
	// header) and darkened at the top so the title stays readable.
	const Texture &art = images::first(target_.images);
	if (art.valid()) {
		r.image_cover(art, 0, 0, W, H);
		r.vertical_fade(0, H * 0.35f, W, H * 0.65f, theme::BASE_100, 0.0f, 1.0f);
		r.vertical_fade(0, 0, W, S(280), theme::BASE_100, 0.85f, 0.0f);
	}

	float y = S(110);
	// Notflix-style header: the title logo (TMDB / Cinemeta) or the text
	// title, the metadata line with the rating source in yellow (like the
	// expanded card), genres and up to three lines of synopsis.
	Texture no_logo;
	const Texture &logo = logo_url_.empty() ? no_logo : images::get(logo_url_);
	if (logo.valid()) {
		const float lh = S(120);
		const float aspect = (float)logo.picture_width() / (float)std::max(1, logo.height);
		float lw = lh * aspect;
		if (lw > S(680)) lw = S(680);
		r.image_stretch(logo, MARGIN, y, lw, lw / aspect);
	} else {
		r.text(fonts_.page_header, fonts_.page_header.ellipsize(target_.name, W - 2 * MARGIN), MARGIN, y + S(60),
				theme::BASE_CONTENT);
	}
	y = S(270);
	const std::string line = meta_line(meta_, target_.type);
	if (!line.empty()) {
		// The rating part (source + value) is drawn in two colours; the
		// rest of the line is one colour, so split at the double space.
		const size_t split = line.find("  ");
		float lx = MARGIN;
		if (split != std::string::npos) {
			const std::string head = line.substr(0, split), tail = line.substr(split + 2);
			const size_t sp = head.find(' ');
			if (sp != std::string::npos) {
				lx += r.text(fonts_.body, head.substr(0, sp), lx, y, theme::WARNING);
				lx += r.text(fonts_.body, head.substr(sp), lx, y, theme::BASE_CONTENT);
			} else {
				lx += r.text(fonts_.body, head, lx, y, theme::BASE_CONTENT);
			}
			r.text(fonts_.body, "  " + tail, lx, y, theme::BASE_CONTENT);
		} else {
			r.text(fonts_.body, line, lx, y, theme::BASE_CONTENT);
		}
	}
	y = S(300);
	if (!meta_.genres.empty()) {
		r.text(fonts_.body, fonts_.body.ellipsize(meta_.genres, S(1150)), MARGIN, y, theme::BASE_CONTENT_MUTED);
	}
	y = S(340);
	if (!meta_error_.empty() && !has_meta_) {
		r.text(fonts_.body, "Couldn't load details: " + meta_error_, MARGIN, y, theme::ERROR);
		y += S(30);
	}
	for (const std::string &ln : fonts_.body.wrap(description_, S(1150), 3)) {
		r.text(fonts_.body, ln, MARGIN, y, theme::BASE_CONTENT);
		y += S(30);
	}

	// Buttons, first in the focus order (Up from the lists): white Play,
	// dark "+ My list" (or "✓ In library" when saved), dark "▶ Trailer",
	// dark Download (label follows the download state for this video).
	{
		const float by = play_button_y();
		const bool saved = stremio().in_library(target_.meta_id);
		const std::string my_label = saved ? "\xE2\x9C\x93 In library" : "+ My list";
		const float my_w = fonts_.card_title.measure(my_label) + S(48);
		const std::string tr_label = trailer_loading_ ? "Loading trailer\xE2\x80\xA6" : "\xE2\x96\xB6 Trailer";
		const float tr_w = fonts_.card_title.measure(tr_label) + S(48);
		const std::string dl_label = download_label();
		const float dl_w = fonts_.card_title.measure(dl_label) + S(48);
		const float bx0 = MARGIN, bx1 = MARGIN + play_button_w() + S(20), bx2 = bx1 + my_w + S(20),
				bx3 = bx2 + tr_w + S(20);
		const float f0 = button_ == 0 ? play_focus_ : 0.0f;
		const float f1 = button_ == 1 ? play_focus_ : 0.0f;
		const float f2 = button_ == 2 ? play_focus_ : 0.0f;
		const float f3 = button_ == 3 ? play_focus_ : 0.0f;
		ui::begin_focus(r, bx0, by, play_button_w(), play_button_h(), theme::radius_field(), f0, 1.03f);
		r.rounded_rect(bx0, by, play_button_w(), play_button_h(), theme::radius_field(), theme::BASE_CONTENT);
		const std::string play_label = streams_loading_ ? "Finding streams\xE2\x80\xA6" : "Play";
		r.text(fonts_.card_title, play_label, bx0 + (play_button_w() - fonts_.card_title.measure(play_label)) / 2,
				by + play_button_h() / 2 + S(9), theme::BASE_100);
		ui::end_focus(r, bx0, by, play_button_w(), play_button_h(), theme::radius_field(), f0);
		ui::begin_focus(r, bx1, by, my_w, play_button_h(), theme::radius_field(), f1, 1.03f, theme::SECONDARY);
		r.rounded_rect(bx1, by, my_w, play_button_h(), theme::radius_field(), theme::BASE_300);
		r.text(fonts_.card_title, my_label, bx1 + (my_w - fonts_.card_title.measure(my_label)) / 2,
				by + play_button_h() / 2 + S(9), theme::BASE_CONTENT);
		ui::end_focus(r, bx1, by, my_w, play_button_h(), theme::radius_field(), f1);
		ui::begin_focus(r, bx2, by, tr_w, play_button_h(), theme::radius_field(), f2, 1.03f, theme::SECONDARY);
		r.rounded_rect(bx2, by, tr_w, play_button_h(), theme::radius_field(), theme::BASE_300);
		r.text(fonts_.card_title, tr_label, bx2 + (tr_w - fonts_.card_title.measure(tr_label)) / 2,
				by + play_button_h() / 2 + S(9), theme::BASE_CONTENT);
		ui::end_focus(r, bx2, by, tr_w, play_button_h(), theme::radius_field(), f2);
		ui::begin_focus(r, bx3, by, dl_w, play_button_h(), theme::radius_field(), f3, 1.03f, theme::SECONDARY);
		r.rounded_rect(bx3, by, dl_w, play_button_h(), theme::radius_field(), theme::BASE_300);
		r.text(fonts_.card_title, dl_label, bx3 + (dl_w - fonts_.card_title.measure(dl_label)) / 2,
				by + play_button_h() / 2 + S(9), theme::BASE_CONTENT);
		ui::end_focus(r, bx3, by, dl_w, play_button_h(), theme::radius_field(), f3);
	}

	// Cast row ("Elenco") and the previous-season recap ("Anteriormente..."),
	// both below the buttons and above the lists; either draws nothing when
	// its fetch failed or came back empty.
	{
		float y = extras_top();
		if (!cast_.empty()) {
			r.text(fonts_.section, "Elenco", MARGIN, y + S(26), theme::BASE_CONTENT);
			const float cell = S(200); // 8 members fit in the full width
			const float dia = S(64);
			const float circle_y = y + S(36);
			for (size_t i = 0; i < cast_.size() && i < 8; i++) {
				const TmdbCastMember &m = cast_[i];
				const float cx = MARGIN + (float)i * cell + (cell - dia) / 2;
				bool photo = false;
				if (!m.profile_path.empty()) {
					const Texture &t = images::get(tmdb().poster_url(m.profile_path));
					if (t.valid()) {
						r.image_cover(t, cx, circle_y, dia, dia);
						r.round_corners(cx, circle_y, dia, dia, dia / 2, theme::BASE_100);
						photo = true;
					}
				}
				if (!photo) ui::avatar(r, fonts_.body, m.name, cx, circle_y, dia);
				// Name and character, centred on the cell, in small text.
				const std::string name = fonts_.small.ellipsize(clean(m.name), cell);
				r.text(fonts_.small, name, MARGIN + (float)i * cell + (cell - fonts_.small.measure(name)) / 2,
						circle_y + dia + S(20), theme::BASE_CONTENT);
				const std::string character = fonts_.small.ellipsize(clean(m.character), cell);
				r.text(fonts_.small, character,
						MARGIN + (float)i * cell + (cell - fonts_.small.measure(character)) / 2,
						circle_y + dia + S(40), theme::BASE_CONTENT_MUTED);
			}
			y += cast_block_h();
		}
		if (!season_overview_.empty()) {
			r.text(fonts_.section, "Anteriormente...", MARGIN, y + S(26), theme::BASE_CONTENT);
			int ln = 0;
			for (const std::string &line : fonts_.body.wrap(season_overview_, W - 2 * MARGIN, 3)) {
				r.text(fonts_.body, line, MARGIN, y + S(56) + (float)ln * S(26), theme::BASE_CONTENT_MUTED);
				ln++;
			}
			y += recap_block_h();
		}
		// "Onde assistir (BR)": provider names from TMDB (JustWatch data),
		// one line per group; nothing at all when TMDB has no BR entry.
		// Text names only — no provider logos are fetched.
		const std::vector<std::string> watch = watch_lines();
		if (!watch.empty()) {
			r.text(fonts_.section, "Onde assistir (BR)", MARGIN, y + S(26), theme::BASE_CONTENT);
			for (size_t i = 0; i < watch.size(); i++) {
				r.text(fonts_.body, fonts_.body.ellipsize(watch[i], W - 2 * MARGIN), MARGIN,
						y + S(56) + (float)i * S(26), theme::BASE_CONTENT_MUTED);
			}
			r.text(fonts_.small, "Dados: JustWatch via TMDB", MARGIN, y + S(56) + (float)watch.size() * S(26),
					theme::BASE_CONTENT_MUTED);
			y += watch_block_h();
		}
	}

	const bool has_episodes = has_meta_ && meta_.videos.size() > 1;
	float streams_x = MARGIN;
	if (has_episodes) {
		const float ew = S(560);
		// The ratings come from TMDB: name the source in the section
		// title once the first season has answered, so no score stands
		// without its source.
		r.text(fonts_.section, episode_ratings_.empty() ? "Episodes" : "Episodes \xC2\xB7 avaliações TMDB", MARGIN,
				lists_top(), theme::BASE_CONTENT);
		std::vector<ListRow> rows;
		int active = -1;
		if (target_.type == "series") {
			// Row 0: mark the whole series as watched; muted once every
			// episode is already watched.
			const bool all = all_episodes_watched();
			rows.push_back({ all ? "\xE2\x9C\x93 Series watched" : "\xE2\x9C\x93 Mark whole series as watched", "", all });
		}
		for (size_t i = 0; i < meta_.videos.size(); i++) {
			const bool watched = stremio().is_episode_watched(target_.meta_id, meta_.videos[i].id);
			ListRow row{ (watched ? "\xE2\x9C\x93 " : "") + clean(MetaItem::video_label(meta_.videos[i])) };
			// TMDB rating at the right end of the row ("" = TMDB has no
			// votes for this episode); the ✓ tick is still the existing
			// per-episode watched state (watched_episodes.txt).
			row.note = episode_rating_text(meta_.videos[i]);
			rows.push_back(row);
			if (meta_.videos[i].id == video_id_) active = (int)i + (target_.type == "series" ? 1 : 0);
		}
		if (target_.type == "series") {
			// Last row: the highest-rated unwatched episode (TMDB, 5+
			// votes), played through the existing episode path.
			rows.push_back({ "\xE2\x98\x85 Episódio aleatório ótimo",
					"O melhor episódio não assistido (TMDB, 5+ votos)" });
		}
		draw_list(r, episodes_list_, rows, active, MARGIN, list_y(), ew, list_h());
		streams_x = MARGIN + ew + S(48);
	}

	std::string title = "Streams";
	if (has_meta_ && target_.type == "series") {
		if (const Video *v = meta_.find_video(video_id_)) title += "  \xC2\xB7  " + clean(MetaItem::video_label(*v));
	}
	const float sw = W - MARGIN - streams_x;
	r.text(fonts_.section, fonts_.section.ellipsize(title, sw), streams_x, lists_top(), theme::BASE_CONTENT);
	if (!streams_status_.empty()) {
		r.text(fonts_.body, streams_status_, streams_x, lists_top() + S(60), theme::BASE_CONTENT_MUTED);
	}
	float streams_y = list_y(), streams_h = list_h();
	if (has_filter()) {
		draw_filter(r, streams_x, list_y(), sw);
		streams_y += filter_space();
		streams_h -= filter_space();
	}
	std::vector<ListRow> rows;
	for (int i : visible_) {
		const StreamItem &s = streams_[i];
		const bool playable = !s.playable_url().empty();
		// Add-ons often start the name with their own name ("Torrentio\n1080p").
		std::string name = s.name;
		if (name.rfind(s.addon_name, 0) == 0) name.erase(0, s.addon_name.size());
		ListRow row{ clean(s.addon_name + "\n" + name), clean(playable ? s.details() : s.unsupported_reason()), !playable };
		if (playable) {
			seeders_badge(s.seeders, row.badge, row.badge_bg);
			row.note = clean(s.size_label);
		}
		rows.push_back(row);
	}
	draw_list(r, streams_list_, rows, -1, streams_x, streams_y, sw, streams_h);

	// Diagnostics: the stream count and stage, so an empty list is
	// diagnosable on the PS4 — "links don't appear" is either 0 received,
	// the add-on never loaded, or the exact fetch error (shown above).
	if (streams_requested_) {
		const Stremio &s = stremio();
		std::string diag;
		if (!s.stream_addon_loaded()) {
			diag = "Torrentio add-on not loaded — see Settings > Test torrent";
		} else if (streams_loading_) {
			diag = "Torrentio: loading streams…";
		} else {
			diag = "Torrentio: " + std::to_string(s.last_streams_received()) + " streams received · " +
					std::to_string(s.last_streams_playable()) + " playable";
			if (s.last_streams_received() == 0 && s.last_streams_error().empty())
				diag += " — the add-on returned nothing";
		}
		r.text(fonts_.small, diag, MARGIN, H - S(70), theme::BASE_CONTENT_MUTED);
	}

	const bool saved = stremio().in_library(target_.meta_id);
	// The three buttons above the lists are reached with Up from the top
	// of a list — say so, or the Trailer button is undiscoverable.
	std::vector<ui::Hint> hints = { { "\xC3\x97", filter_focused_ ? "Show streams" : column_ == 0 ? "Episode" : "Play" },
		{ "\xE2\x96\xB3", saved ? "Remove from library" : "Add to library" }, { "\xE2\x97\x8B", "Back" } };
	if (!play_focused_) hints.push_back({ "\xE2\x86\x91", "Buttons" });
	ui::hints(r, fonts_.small, hints, MARGIN, H - S(40));
	toast_.draw(r, fonts_.body, W / 2, H - S(120));
}
