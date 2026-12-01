// Notflix-style smart autoplay with Torrentio (v1.4.0): rank the streams
// for a title and pick the best one automatically, instead of the first
// playable one.
//
// Language detection depends on the tags Torrentio returns in the stream
// title; a stream mislabelled by the add-on can be picked wrongly — the
// manual stream list on the details screen stays the override.
#pragma once

#include "models.h"

#include <string>
#include <vector>

struct AutoplayPrefs {
	bool language_first = true; // else quality first
	int preferred_quality = 1080; // 1080, 720, or 0 = best available
	int preferred_audio = 0; // 0 = Portuguese, 1 = original
};

// Audio language of a stream, from the tags in its name / description /
// filename. 0 = dubbed pt-BR, 1 = dual audio (has a pt-BR track),
// 2 = legendado (pt-BR subtitles), 3 = original / other / unknown.
int stream_audio_rank(const StreamItem &s);
// Resolution in p (2160, 1080, 720, 480, 360), 0 = not given.
int stream_quality_p(const StreamItem &s);

// Playable streams, best first under `prefs`. The remembered stream (the
// last one that actually started playing) is handled by Stremio::
// autoplay_order() puts it first when it is still in the fresh results.
std::vector<const StreamItem *> rank_streams(const std::vector<StreamItem> &streams, const AutoplayPrefs &prefs);
const StreamItem *pick_autoplay(const std::vector<StreamItem> &streams, const AutoplayPrefs &prefs);
