// Downloads (see downloads.h). One worker thread, one active download;
// the rest queue. TorrentStream::open() blocks (up to 90 s while it finds
// peers and the torrent info) and RangeReader::open() blocks while it
// learns the size, so both run on the worker thread, never the UI thread.
#include "downloads.h"

#include "../net/byte_source.h"
#include "../net/range_reader.h"
#include "../platform/platform.h"
#include "../torrent/torrent_stream.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(STREMIO_PS4)
#include <orbis/libkernel.h>
#else
#include <sys/stat.h>
#endif

#include <algorithm>
#include <cctype>

namespace {

const uint64_t CHUNK = 1024 * 1024; // 1 MiB reads, like the players
const double PROGRESS_REV_MIN_INTERVAL = 0.5; // at most 2 rev bumps/second

bool is_video_ext(const std::string &ext) {
	static const char *const EXTS[] = { ".mp4", ".mkv", ".avi", ".mov", ".webm" };
	for (const char *e : EXTS) {
		if (ext == e) return true;
	}
	return false;
}

std::string lower(std::string s) {
	for (char &c : s) c = (char)tolower((unsigned char)c);
	return s;
}

bool all_digits(const std::string &s) {
	if (s.empty()) return false;
	for (char c : s) {
		if (!isdigit((unsigned char)c)) return false;
	}
	return true;
}

// Splits on a single char, keeping empty fields.
std::vector<std::string> split(const std::string &s, char sep) {
	std::vector<std::string> out;
	size_t start = 0;
	for (;;) {
		const size_t at = s.find(sep, start);
		if (at == std::string::npos) {
			out.push_back(s.substr(start));
			return out;
		}
		out.push_back(s.substr(start, at - start));
		start = at + 1;
	}
}

uint64_t parse_u64(const std::string &s, bool &ok) {
	if (s.empty() || !std::all_of(s.begin(), s.end(), [](char c) { return isdigit((unsigned char)c); })) {
		ok = false;
		return 0;
	}
	ok = true;
	return strtoull(s.c_str(), nullptr, 10);
}

} // namespace

DownloadManager::DownloadManager() {
	load();
}

DownloadManager::~DownloadManager() {
	{
		std::lock_guard<std::mutex> lock(mutex_);
		shutdown_ = true;
		cancel_active_ = true;
		if (active_source_) active_source_->abort();
	}
	cv_.notify_all();
	if (worker_.joinable()) worker_.join();
}

std::string DownloadManager::downloads_dir() const {
	return platform::data_dir() + "downloads/";
}

std::string DownloadManager::index_path() const {
	return platform::data_dir() + "downloads.txt";
}

bool DownloadManager::file_exists(const std::string &path) {
	FILE *f = fopen(path.c_str(), "rb");
	if (!f) return false;
	fclose(f);
	return true;
}

uint64_t DownloadManager::file_size(const std::string &path) {
	FILE *f = fopen(path.c_str(), "rb");
	if (!f) return 0;
	fseek(f, 0, SEEK_END);
	const long n = ftell(f);
	fclose(f);
	return n < 0 ? 0 : (uint64_t)n;
}

std::string DownloadManager::sanitize_title(const std::string &title) {
	std::string out;
	for (char c : title) {
		const unsigned char u = (unsigned char)c;
		if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' ||
				c == '|' || u < 0x20) {
			continue;
		}
		out += c;
	}
	// Trim trailing spaces and dots (a name ending in either is awkward on
	// disk), then cap at 80 bytes without splitting a UTF-8 sequence.
	while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
	if (out.size() > 80) {
		out.resize(80);
		while (!out.empty() && ((unsigned char)out.back() & 0xC0) == 0x80) out.pop_back();
	}
	while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
	return out.empty() ? "Untitled" : out;
}

std::string DownloadManager::video_label(const std::string &video_id) {
	// Series episode "tt...:1:3" -> "S1E3".
	const std::vector<std::string> parts = split(video_id, ':');
	if (parts.size() == 3 && parts[0].rfind("tt", 0) == 0 && all_digits(parts[1]) && all_digits(parts[2])) {
		return "S" + parts[1] + "E" + parts[2];
	}
	const size_t colon = video_id.rfind(':');
	return colon == std::string::npos ? video_id : video_id.substr(colon + 1);
}

std::string DownloadManager::extension_for(const StreamItem &stream) {
	const std::string &name = stream.filename;
	const size_t dot = name.rfind('.');
	if (dot != std::string::npos && dot + 1 < name.size()) {
		const std::string ext = lower(name.substr(dot));
		if (is_video_ext(ext)) return ext;
	}
	return ".mp4";
}

std::string DownloadManager::unique_filename(const std::string &base) const {
	const std::string dir = downloads_dir();
	if (!file_exists(dir + base)) return base;
	const size_t dot = base.rfind('.');
	const std::string stem = dot == std::string::npos ? base : base.substr(0, dot);
	const std::string ext = dot == std::string::npos ? "" : base.substr(dot);
	for (int i = 2;; i++) {
		const std::string cand = stem + " (" + std::to_string(i) + ")" + ext;
		if (!file_exists(dir + cand)) return cand;
	}
}

// --- persistence ---------------------------------------------------------------

void DownloadManager::save_locked() {
	std::string text;
	for (const Item &it : items_) {
		std::string title = it.title;
		for (char &c : title) {
			if (c == '\t' || c == '\n' || c == '\r') c = ' ';
		}
		text += it.meta_id + "\t" + it.video_id + "\t" + title + "\t" + it.filename + "\t" +
				std::to_string(it.total_bytes) + "\t" + std::to_string(it.downloaded_bytes) + "\t" +
				std::to_string(it.state) + "\n";
	}
	platform::write_file(index_path(), text);
}

void DownloadManager::load() {
	std::string text;
	if (!platform::read_file(index_path(), text)) return;
	bool any_queued = false;
	for (const std::string &line : split(text, '\n')) {
		if (line.empty()) continue;
		const std::vector<std::string> f = split(line, '\t');
		if (f.size() != 7) continue;
		bool ok = false;
		Item it;
		it.meta_id = f[0];
		it.video_id = f[1];
		it.title = f[2];
		it.filename = f[3];
		it.total_bytes = parse_u64(f[4], ok);
		if (!ok) continue;
		it.downloaded_bytes = parse_u64(f[5], ok);
		if (!ok) continue;
		const uint64_t state = parse_u64(f[6], ok);
		if (!ok || state > 3) continue;
		it.state = (int)state;
		it.key = make_key(it.meta_id, it.video_id);
		if (it.filename.empty() || it.meta_id.empty() || it.video_id.empty()) continue;
		const std::string path = downloads_dir() + it.filename;
		if (it.state == 2) {
			// A finished download whose file is gone is not a download.
			if (!file_exists(path)) continue;
			it.downloaded_bytes = it.total_bytes > 0 ? it.total_bytes : file_size(path);
		} else if (it.state == 1) {
			// The app died mid-download: the partial file can't be resumed,
			// so it goes, and the record stays as Failed for a clean retry.
			platform::remove_file(path);
			it.state = 3;
			it.error = "Download interrupted";
			it.downloaded_bytes = 0;
			it.total_bytes = 0;
		} else if (it.state == 0) {
			any_queued = true;
		}
		items_.push_back(it);
	}
	if (any_queued) kick_worker_locked();
}

// --- public API ----------------------------------------------------------------

void DownloadManager::start(
		const std::string &meta_id, const std::string &video_id, const std::string &title, const StreamItem &stream) {
	if (meta_id.empty() || video_id.empty()) return;
	const std::string key = make_key(meta_id, video_id);
	std::lock_guard<std::mutex> lock(mutex_);
	for (Item &it : items_) {
		if (it.key != key) continue;
		if (it.state == 3) { // failed: re-queue it (same file name; the partial file is gone)
			it.state = 0;
			it.error.clear();
			it.downloaded_bytes = 0;
			it.total_bytes = 0;
			it.stream = stream;
			bump_rev_locked();
			save_locked();
			kick_worker_locked();
		}
		return; // queued, downloading or done: a no-op
	}
	if (!dir_ready_) {
		dir_ready_ = true;
		const std::string dir = downloads_dir();
#if defined(STREMIO_PS4)
		sceKernelMkdir(dir.c_str(), 0777); // fine if it exists
#else
		mkdir(dir.c_str(), 0777); // fine if it exists
#endif
	}
	const std::string base = sanitize_title(title) + " - " + video_label(video_id) + extension_for(stream);
	Item it;
	it.key = key;
	it.meta_id = meta_id;
	it.video_id = video_id;
	it.title = title;
	it.filename = unique_filename(base);
	it.stream = stream;
	items_.push_back(it);
	bump_rev_locked();
	save_locked();
	kick_worker_locked();
}

void DownloadManager::cancel(const std::string &key) {
	std::lock_guard<std::mutex> lock(mutex_);
	for (size_t i = 0; i < items_.size(); i++) {
		if (items_[i].key != key) continue;
		if (items_[i].state == 1) {
			// Active: abort now; the worker finalises it as Cancelled.
			cancel_active_ = true;
			if (active_source_) active_source_->abort();
		} else if (items_[i].state == 0) {
			items_.erase(items_.begin() + (int)i);
			bump_rev_locked();
			save_locked();
		}
		return; // done / failed: nothing to cancel
	}
}

void DownloadManager::remove(const std::string &key) {
	std::lock_guard<std::mutex> lock(mutex_);
	for (size_t i = 0; i < items_.size(); i++) {
		if (items_[i].key != key) continue;
		if (items_[i].state == 1) {
			// Active: claim it for deletion and abort; the worker erases
			// the record and deletes the partial file when it unwinds.
			dropped_.insert(key);
			cancel_active_ = true;
			if (active_source_) active_source_->abort();
			return;
		}
		platform::remove_file(downloads_dir() + items_[i].filename);
		items_.erase(items_.begin() + (int)i);
		bump_rev_locked();
		save_locked();
		return;
	}
}

bool DownloadManager::retry(const std::string &key) {
	std::lock_guard<std::mutex> lock(mutex_);
	for (Item &it : items_) {
		if (it.key != key) continue;
		if (it.state != 3) return false;
		// The stream was never persisted: after a restart there is nothing
		// to retry from.
		if (it.stream.playable_url().empty() && it.stream.info_hash.empty() && it.stream.url.empty()) return false;
		it.state = 0;
		it.error.clear();
		it.downloaded_bytes = 0;
		it.total_bytes = 0;
		bump_rev_locked();
		save_locked();
		kick_worker_locked();
		return true;
	}
	return false;
}

const DownloadManager::Item *DownloadManager::find(const std::string &meta_id, const std::string &video_id) const {
	const std::string key = make_key(meta_id, video_id);
	std::lock_guard<std::mutex> lock(mutex_);
	for (const Item &it : items_) {
		if (it.key == key) return &it;
	}
	return nullptr;
}

void DownloadManager::bump_rev_locked() {
	rev++;
}

void DownloadManager::kick_worker_locked() {
	if (!worker_started_) {
		worker_started_ = true;
		worker_ = std::thread([this] { worker_loop(); });
		return;
	}
	cv_.notify_all();
}

// --- worker --------------------------------------------------------------------

void DownloadManager::update_progress(const std::string &key, uint64_t total, uint64_t downloaded) {
	std::lock_guard<std::mutex> lock(mutex_);
	for (Item &it : items_) {
		if (it.key != key) continue;
		it.total_bytes = total;
		it.downloaded_bytes = downloaded;
		const double now = platform::now();
		if (now - last_progress_rev_ >= PROGRESS_REV_MIN_INTERVAL) {
			last_progress_rev_ = now;
			bump_rev_locked();
			save_locked();
		}
		return;
	}
}

void DownloadManager::worker_loop() {
	for (;;) {
		Item job;
		{
			std::unique_lock<std::mutex> lock(mutex_);
			cv_.wait(lock, [this] {
				if (shutdown_) return true;
				for (const Item &it : items_) {
					if (it.state == 0) return true;
				}
				return false;
			});
			if (shutdown_) return;
			bool found = false;
			for (Item &it : items_) {
				if (it.state == 0) {
					job = it; // copy: items_ may reallocate while we work
					it.state = 1;
					it.error.clear();
					it.downloaded_bytes = 0;
					it.total_bytes = 0;
					found = true;
					break;
				}
			}
			if (!found) continue;
			cancel_active_ = false;
			active_key_ = job.key;
			bump_rev_locked();
			save_locked();
		}

		const Outcome r = run_download(job);

		{
			std::lock_guard<std::mutex> lock(mutex_);
			active_key_.clear();
			if (dropped_.count(job.key)) {
				dropped_.erase(job.key);
				platform::remove_file(downloads_dir() + job.filename);
				for (size_t i = 0; i < items_.size(); i++) {
					if (items_[i].key == job.key) items_.erase(items_.begin() + (int)i);
				}
				bump_rev_locked();
				save_locked();
				continue;
			}
			for (Item &it : items_) {
				if (it.key != job.key) continue;
				if (r.cancelled) {
					it.state = 3;
					it.error = "Cancelled";
					it.downloaded_bytes = 0;
					it.total_bytes = 0;
				} else if (r.ok) {
					it.state = 2;
					it.total_bytes = r.total;
					it.downloaded_bytes = r.downloaded;
					it.error.clear();
				} else {
					it.state = 3;
					it.error = r.error.empty() ? "Download failed" : r.error;
					it.downloaded_bytes = 0;
					it.total_bytes = 0;
				}
				break;
			}
			bump_rev_locked();
			save_locked();
		}
	}
}

DownloadManager::Outcome DownloadManager::run_download(const Item &job) {
	Outcome r;
	const std::string path = downloads_dir() + job.filename;

	// Pick the byte source. Only the two shapes the app already plays are
	// downloadable: torrents (via the existing engine) and direct http(s)
	// files (via ranged reads). A YouTube watch page is not a file, and
	// http::get caps whole bodies at 32 MiB, so neither is attempted.
	std::unique_ptr<ByteSource> src;
	if (job.stream.source == StreamItem::TORRENT) {
		const std::string magnet = job.stream.playable_url();
		if (magnet.empty()) {
			r.error = "Torrent: invalid info-hash";
			return r;
		}
		src.reset(new TorrentStream(magnet));
	} else if (job.stream.source == StreamItem::URL &&
			(job.stream.url.rfind("http://", 0) == 0 || job.stream.url.rfind("https://", 0) == 0)) {
		src.reset(new RangeReader(job.stream.url, job.stream.request_headers));
	} else if (job.stream.source == StreamItem::YOUTUBE) {
		r.error = "YouTube links can't be downloaded directly";
		return r;
	} else {
		r.error = "This stream can't be downloaded";
		return r;
	}

	{
		std::lock_guard<std::mutex> lock(mutex_);
		active_source_ = src.get();
	}
	// open() blocks: TorrentStream waits for peers + the torrent info
	// (up to 90 s), RangeReader waits for the size. abort() (from
	// cancel()/remove()) wakes both.
	if (!src->open()) {
		std::lock_guard<std::mutex> lock(mutex_);
		active_source_ = nullptr;
		if (cancel_active_) r.cancelled = true;
		else r.error = src->error().empty() ? "Couldn't open the stream" : src->error();
		return r;
	}
	uint64_t total = src->size(); // 0 = unknown (torrent size is known once open() returns)
	update_progress(job.key, total, 0);

	FILE *f = fopen(path.c_str(), "wb");
	if (!f) {
		{
			std::lock_guard<std::mutex> lock(mutex_);
			active_source_ = nullptr;
		}
		r.error = "Couldn't create the file";
		return r;
	}
	std::vector<uint8_t> buf((size_t)CHUNK);
	uint64_t pos = 0;
	for (;;) {
		if (cancel_active_) {
			r.cancelled = true;
			break;
		}
		if (total > 0 && pos >= total) break;
		const uint64_t want = total > 0 ? std::min<uint64_t>(CHUNK, total - pos) : CHUNK;
		const int n = src->read(pos, buf.data(), (int)want);
		if (n < 0) {
			if (cancel_active_) r.cancelled = true;
			else r.error = src->error().empty() ? "The download stopped" : src->error();
			break;
		}
		if (n == 0) {
			// End of the file: with a known total, short of it means the
			// source ended early.
			if (total > 0 && pos < total) r.error = "The download ended early";
			break;
		}
		if (fwrite(buf.data(), 1, (size_t)n, f) != (size_t)n) {
			r.error = "Couldn't write to the file";
			break;
		}
		pos += (uint64_t)n;
		if (total == 0) { // unknown total: learn it if the source knows it now
			const uint64_t known = src->size();
			if (known > 0) total = known;
		}
		update_progress(job.key, total, pos);
	}
	fclose(f);
	{
		std::lock_guard<std::mutex> lock(mutex_);
		active_source_ = nullptr;
	}
	if (r.cancelled || !r.error.empty()) {
		platform::remove_file(path); // a later retry starts clean
		return r;
	}
	r.ok = true;
	r.downloaded = pos;
	r.total = total > 0 ? total : file_size(path);
	return r;
}

DownloadManager &downloads() {
	static DownloadManager instance;
	return instance;
}
