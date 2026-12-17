/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#ifndef SNAPSHOT_HTTP_SERVER_H
#define SNAPSHOT_HTTP_SERVER_H

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>


/**
 * @brief HTTP transport for midgame join snapshots
 *
 * The host (dedicated server, or whoever hosts the game server) listens on
 * TCP on the same port number as the game's UDP listener and serves one
 * purpose: moving the compressed game state from the elected provider to the
 * joining client outside of the UDP game stream.
 *
 * Flow:
 *   provider --(POST /snapshot)--> host  -> cached (state, frameNum)
 *   host     --(UDP SAVEGAME_READY)--> joiner (download is ready)
 *   joiner   --(GET /snapshot)--> host  -> cached state, then applies it
 *
 * Every request is authenticated with the same name/password that the
 * providers and joiners use to authenticate against the UDP game server
 * (the MyPasswd value from script.txt, checked server-side against the
 * player registry of the game server).
 */
class SnapshotHttpServer
{
public:
	struct Snapshot {
		int32_t frameNum = -1;      ///< client frame the snapshot holds the state after
		uint32_t uncompressedSize = 0;
		uint32_t crc32 = 0;
		std::vector<uint8_t> compressed;

		bool valid() const { return (frameNum >= 0) && !compressed.empty(); }
	};

	SnapshotHttpServer();
	~SnapshotHttpServer();

	// host side: bind the TCP listener (same port as the UDP game server)
	bool Start(const std::string& hostIP, int port);
	void Stop();

	// called on the GameServer thread when a snapshot transfer starts/ends.
	// The HTTP thread only accepts uploads from / downloads to the two
	// participants of the currently elected transfer. A new transfer clears
	// any cached snapshot; returns false if an old snapshot is still being
	// downloaded.
	bool BeginTransfer(const std::string& providerName, const std::string& providerPasswd,
	                   const std::string& joinerName, const std::string& joinerPasswd);
	void EndTransfer();

	// called on the GameServer thread: drains an uploaded snapshot (returns
	// false if the provider has not uploaded anything since the last drain)
	bool TakeSnapshot(Snapshot& out);

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};


/**
 * @brief Minimal HTTP client for the midgame snapshot transport
 *
 * Blocking helpers used by the provider (After compressing, uploads the
 * snapshot) and by the joiner (downloads the cached snapshot when notified
 * over UDP that it is ready). Each call spins its own io_context and enforces
 * a deadline, so it can run safely on the compression worker thread, the
 * game thread, or any engine thread.
 */
namespace SnapshotHttpClient {

	/// uploads the compressed snapshot; returns true on HTTP 200
	bool PostSnapshot(const std::string& hostIP, int port,
	                  const std::string& name, const std::string& passwd,
	                  int32_t frameNum, uint32_t uncompressedSize, uint32_t crc32,
	                  const std::vector<uint8_t>& compressed, int timeoutMs);

	/// downloads the cached snapshot; returns true on HTTP 200 + fills \c out
	bool GetSnapshot(const std::string& hostIP, int port,
	                 const std::string& name, const std::string& passwd,
	                 std::vector<uint8_t>& out, int timeoutMs);

	/// background-download state for the joiner. The renderer polls \c phase
	/// and \c bytesReceived every frame to show download progress and the
	/// "applying game state" screen while the game thread eventually applies
	/// the snapshot.
	struct SnapshotDownload {
		enum Phase : uint8_t {
			DOWNLOADING = 0, ///< HTTP GET in flight (bytesReceived/totalBytes stream in)
			DONE        = 1, ///< \c data holds the full body, ready to apply
			FAILED      = 2, ///< connect/read/format error or deadline exceeded
		};
		std::atomic<Phase> phase{ DOWNLOADING };
		std::atomic<uint32_t> bytesReceived{ 0 };
		std::atomic<uint32_t> totalBytes{ 0 };
		std::vector<uint8_t> data; ///< valid once phase == DONE
	};

	/// Non-blocking (from the game thread's point of view): runs the GET on the
	/// calling worker thread and reports progress through \c dl. Spins its own
	/// io_context like the upload, so it is safe on a thread-pool worker.
	void GetSnapshotAsync(std::shared_ptr<SnapshotDownload> dl,
	                      const std::string& hostIP, int port,
	                      const std::string& name, const std::string& passwd,
	                      int timeoutMs);

	/// HTTP timeout for snapshot transfers; bounds a hung socket so the worker
	/// thread can never block the game's shutdown for longer than this
	static constexpr int SNAPSHOT_HTTP_TIMEOUT_MS = 60000;
}

#endif // SNAPSHOT_HTTP_SERVER_H