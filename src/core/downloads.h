// Downloads: save a stream to <data dir>/downloads/ on a worker thread,
// one at a time, and play the finished files offline. Torrent streams go
// through the existing TorrentStream engine (magnet -> pieces -> file);
// direct http(s) streams go through RangeReader (1 MiB ranged reads).
// Nothing here touches add-ons, trackers or DHT code beyond driving the
// existing TorrentStream as a byte source.
//
// The index lives in <data dir>/downloads.txt (one line per item, fields
// separated by TABs); the StreamItem itself is kept in memory only, so a
// failed download can only be retried from this screen until the app
// restarts.
#pragma once

#include "../core/models.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

class DownloadManager {
public:
	struct Item {
		std::string key, meta_id, video_id, title, filename;
		uint64_t total_bytes = 0, downloaded_bytes = 0;
		int state = 0; // 0 queued, 1 downloading, 2 done, 3 error
		std::string error;
		// The stream this download runs (or ran) from: in memory only, never
		// persisted, so retry() only works while the app runs.
		StreamItem stream;
	};

	DownloadManager(); // reloads the index (downloads.txt)
	~DownloadManager();

	// Queues a download. A no-op when an item with this key is already
	// queued, downloading or done; a failed item is re-queued instead.
	void start(const std::string &meta_id, const std::string &video_id, const std::string &title,
			const StreamItem &stream);
	// Aborts an active download and deletes the partial file (the record
	// stays as Failed/Cancelled so it can be retried); drops a queued item.
	void cancel(const std::string &key);
	// Deletes the file (finished or partial) and its record. Aborts an
	// active download first.
	void remove(const std::string &key);
	// Re-queues a failed item from its stored stream. False when there is
	// no item, it isn't failed, or the stream is gone (e.g. after a
	// restart: only the metadata was persisted).
	bool retry(const std::string &key);

	const std::vector<Item> &items() const { return items_; }
	const Item *find(const std::string &meta_id, const std::string &video_id) const;
	std::string downloads_dir() const; // absolute directory path, trailing '/'
	int rev = 0; // bumped on state changes and on progress (at most 2/second)

private:
	struct Outcome {
		bool ok = false, cancelled = false;
		uint64_t total = 0, downloaded = 0;
		std::string error;
	};

	void load();
	void save_locked(); // mutex_ held
	void bump_rev_locked(); // mutex_ held
	void kick_worker_locked(); // mutex_ held
	void worker_loop();
	Outcome run_download(const Item &job);
	void update_progress(const std::string &key, uint64_t total, uint64_t downloaded);

	static std::string make_key(const std::string &meta_id, const std::string &video_id) {
		return meta_id + "\n" + video_id;
	}
	static std::string sanitize_title(const std::string &title);
	static std::string video_label(const std::string &video_id);
	static std::string extension_for(const StreamItem &stream);
	std::string unique_filename(const std::string &base) const;
	static bool file_exists(const std::string &path);
	static uint64_t file_size(const std::string &path);

	std::string index_path() const;

	std::vector<Item> items_;
	bool dir_ready_ = false;
	mutable std::mutex mutex_;
	std::condition_variable cv_;
	std::thread worker_;
	bool worker_started_ = false, shutdown_ = false;
	// The download in flight, for cancel()/remove() to abort promptly.
	class ByteSource *active_source_ = nullptr; // guarded by mutex_
	std::string active_key_; // guarded by mutex_
	std::atomic<bool> cancel_active_{ false };
	std::set<std::string> dropped_; // keys remove() already claimed; guarded by mutex_
	double last_progress_rev_ = 0; // guarded by mutex_
};

DownloadManager &downloads();
