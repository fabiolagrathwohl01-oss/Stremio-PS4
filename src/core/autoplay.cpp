#include "autoplay.h"

#include <algorithm>
#include <cctype>

namespace {

// Lower-case ASCII plus a fold for the accented letters Torrentio titles
// use ("DUBLADO", "Português", "LEGENDADO"). UTF-8 continuation bytes
// are passed through unchanged; only the lead byte is folded.
std::string fold_lower(const std::string &in) {
	std::string out;
	out.reserve(in.size());
	for (size_t i = 0; i < in.size(); i++) {
		const unsigned char c = (unsigned char)in[i];
		if (c < 0x80) {
			out += (char)tolower(c);
			continue;
		}
		// Two-byte UTF-8: C3 xx covers à-ö and ù-ÿ.
		if (c == 0xC3 && i + 1 < in.size()) {
			const unsigned char d = (unsigned char)in[i + 1];
			char folded = 0;
			if (d >= 0xA0 && d <= 0xA6) folded = 'a'; // à á â ã ä å æ -> a
			else if (d == 0xA7) folded = 'c'; // ç -> c
			else if (d >= 0xA8 && d <= 0xAB) folded = 'e'; // è é ê ë -> e
			else if (d >= 0xAC && d <= 0xAF) folded = 'i'; // ì í î ï -> i
			else if (d == 0xB1) folded = 'n'; // ñ -> n
			else if (d >= 0xB2 && d <= 0xB6) folded = 'o'; // ò ó ô õ ö -> o
			else if (d >= 0xB9 && d <= 0xBC) folded = 'u'; // ù ú û ü -> u
			else if (d == 0xBD) folded = 'y'; // ý -> y
			if (folded) {
				out += folded;
				i++;
				continue;
			}
		}
		out += (char)c;
	}
	return out;
}

bool has(const std::string &hay, const std::string &needle) { return hay.find(needle) != std::string::npos; }

// The Brazilian flag emoji (regional indicators B + R), which Torrentio
// puts in front of pt-BR releases.
bool has_br_flag(const std::string &hay) {
	return hay.find("\xF0\x9F\x87\xA7\xF0\x9F\x87\xB7") != std::string::npos;
}

std::string haystack(const StreamItem &s) {
	return fold_lower(s.name + "\n" + s.description + "\n" + s.filename);
}

// Quality order for a preferred quality: the preferred one first, then
// the nearest below it, then above it (2160p is above the PS4 software
// decoder's sweet spot, so it ranks below 720p when 1080p is preferred).
int quality_rank(int p, int preferred) {
	static const int ORDER_1080[] = { 1080, 720, 2160, 480, 360, 0 };
	static const int ORDER_720[] = { 720, 1080, 480, 2160, 360, 0 };
	static const int ORDER_BEST[] = { 2160, 1080, 720, 480, 360, 0 };
	const int *order = preferred == 720 ? ORDER_720 : preferred == 0 ? ORDER_BEST : ORDER_1080;
	for (int i = 0; i < 6; i++) {
		if (order[i] == p) return i;
	}
	return 6;
}

} // namespace

int stream_audio_rank(const StreamItem &s) {
	const std::string hay = haystack(s);
	// "Legendado" says the audio is original with pt-BR subtitles, so it
	// is checked before the bare "português" below.
	if (has(hay, "dublado") || has(hay, "dublagem") || has(hay, "dub ")) return 0;
	if (has(hay, "dual")) return 1;
	if (has(hay, "legendado") || has(hay, "leg ") || has(hay, "subtitled") || has(hay, "sub ")) return 2;
	if (has(hay, "portugu") || has(hay, "pt-br") || has(hay, "pt br") || has_br_flag(s.name + s.description)) return 0;
	return 3; // original / English / untagged
}

int stream_quality_p(const StreamItem &s) {
	const std::string hay = haystack(s);
	for (int p : { 2160, 1080, 720, 480, 360 }) {
		if (has(hay, std::to_string(p) + "p")) return p;
	}
	if (has(hay, "4k") || has(hay, "uhd")) return 2160;
	return 0;
}

std::vector<const StreamItem *> rank_streams(const std::vector<StreamItem> &streams, const AutoplayPrefs &prefs) {
	std::vector<const StreamItem *> out;
	for (const StreamItem &s : streams) {
		if (!s.playable_url().empty()) out.push_back(&s);
	}
	auto audio = [&](const StreamItem &s) {
		const int r = stream_audio_rank(s);
		if (prefs.preferred_audio == 1) { // original first: original, legendado, dual, dubbed
			return r == 3 ? 0 : r == 2 ? 1 : r == 1 ? 2 : 3;
		}
		return r;
	};
	auto seeder_rank = [](const StreamItem &s) {
		if (s.seeders >= 15) return 0;
		if (s.seeders >= 5) return 1;
		if (s.seeders >= 1) return 2;
		if (s.seeders == 0) return 3;
		return 4; // unknown: below any stream that reports seeders
	};
	// (audio, quality, seeders, -seeders) or (quality, audio, seeders,
	// -seeders); the final -seeders breaks ties numerically, and the
	// stable sort keeps add-on order inside exact ties.
	std::stable_sort(out.begin(), out.end(), [&](const StreamItem *a, const StreamItem *b) {
		const int aq = audio(*a), bq = audio(*b);
		const int ar = quality_rank(stream_quality_p(*a), prefs.preferred_quality);
		const int br = quality_rank(stream_quality_p(*b), prefs.preferred_quality);
		const int as = seeder_rank(*a), bs = seeder_rank(*b);
		if (prefs.language_first) {
			if (aq != bq) return aq < bq;
			if (ar != br) return ar < br;
		} else {
			if (ar != br) return ar < br;
			if (aq != bq) return aq < bq;
		}
		if (as != bs) return as < bs;
		return a->seeders > b->seeders;
	});
	return out;
}

const StreamItem *pick_autoplay(const std::vector<StreamItem> &streams, const AutoplayPrefs &prefs) {
	const std::vector<const StreamItem *> ranked = rank_streams(streams, prefs);
	return ranked.empty() ? nullptr : ranked[0];
}
