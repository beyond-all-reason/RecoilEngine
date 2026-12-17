/* This file is part of the Spring engine (GPL v2 or later), see LICENSE.html */

#include "SnapshotHttpServer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <thread>

#include <asio/io_context.hpp>
#include <asio/ip/tcp.hpp>
#include <asio/ip/v6_only.hpp>
#include <asio/read.hpp>
#include <asio/read_until.hpp>
#include <asio/steady_timer.hpp>
#include <asio/write.hpp>

#include "System/Log/ILog.h"


namespace {

// keep a hostile/broken peer from making the game server hang around forever
constexpr int SERVER_REQUEST_TIMEOUT_MS = 120000;
constexpr uint32_t MAX_SNAPSHOT_BYTES = 512 * 1024 * 1024;

bool StartsWith(const std::string& s, const char* pref)
{
	return (s.compare(0, std::strlen(pref), pref) == 0);
}

uint32_t ParseUint(const std::string& s, bool& ok, uint32_t defVal)
{
	size_t pos = 0;
	try {
		const unsigned long long v = std::stoull(s, &pos, 10);
		ok = (pos == s.size()) && (v <= 0xFFFFFFFFULL);
		return (uint32_t) v;
	} catch (...) {
		ok = false;
		return defVal;
	}
}

int64_t ParseInt(const std::string& s, bool& ok, int64_t defVal)
{
	size_t pos = 0;
	try {
		const long long v = std::stoll(s, &pos, 10);
		ok = (pos == s.size());
		return v;
	} catch (...) {
		ok = false;
		return defVal;
	}
}

std::string HeaderValue(const std::string& headers, const std::string& name)
{
	// header block (everything after the request/status line)
	const size_t lineEnd = headers.find("\r\n");
	if (lineEnd == std::string::npos)
		return "";

	std::string lowName = name;
	std::transform(lowName.begin(), lowName.end(), lowName.begin(), ::tolower);

	const std::string lower = [&]() {
		std::string s = headers;
		std::transform(s.begin(), s.end(), s.begin(), ::tolower);
		return s;
	}();

	size_t searchStart = lineEnd + 2;
	while (searchStart < lower.size()) {
		const size_t nl = lower.find("\r\n", searchStart);
		const size_t lineEndPos = (nl == std::string::npos) ? lower.size() : nl;

		const size_t colon = lower.find(':', searchStart);
		if (colon != std::string::npos && colon < lineEndPos) {
			if (lower.compare(searchStart, colon - searchStart, lowName) == 0) {
				size_t vStart = colon + 1;
				while (vStart < lineEndPos && (lower[vStart] == ' ' || lower[vStart] == '\t'))
					++vStart;
				return headers.substr(vStart, lineEndPos - vStart);
			}
		}
		searchStart = lineEndPos + 2;
	}

	return "";
}

struct HttpResponse {
	uint32_t code = 500;
	std::string status = "Internal Server Error";
	std::string body;
	int32_t xFrame = -1;       // snapshot frame, sent back to the joiner
	uint32_t xSize = 0;        // uncompressed size, sent back to the joiner
};

} // namespace


/*
 * Host side HTTP server
 */

struct SnapshotHttpServer::Impl
{
	// --- shared state (HTTP thread writes, GameServer thread reads) ---
	std::mutex mtx;
	bool transferStarted = false;
	std::string providerName;
	std::string providerPasswd;
	std::string joinerName;
	std::string joinerPasswd;
	bool hasUpload = false;
	bool snapshotTaken = false; // announced to the joiner; in use until transfer ends
	int activeDownloads = 0;    // GET responses currently streaming a snapshot
	Snapshot snapshot;

	// --- asio state ---
	asio::io_context io;
	std::unique_ptr<asio::ip::tcp::acceptor> acceptor;
	std::thread thread;
	std::atomic<bool> running = {false};

	// session handler: one per accepted connection
	struct Session : std::enable_shared_from_this<Session>
	{
		Impl& owner;
		asio::ip::tcp::socket socket;
		asio::steady_timer deadline;
		std::vector<uint8_t> inBuffer;
		std::vector<uint8_t> outBuffer;
		bool countedDownload = false;

		void ReleaseDownload()
		{
			if (!countedDownload)
				return;
			countedDownload = false;
			std::lock_guard<std::mutex> lock(owner.mtx);
			if (owner.activeDownloads > 0)
				--owner.activeDownloads;
		}

		Session(Impl& o, asio::ip::tcp::socket&& s)
			: owner(o), socket(std::move(s)), deadline(o.io) {
			inBuffer.reserve(65536);
		}

		void Start()
		{
			LOG_L(L_DEBUG, "[SnapshotHttpServer] connection from %s", socket.remote_endpoint().address().to_string().c_str());
			deadline.expires_after(std::chrono::milliseconds(SERVER_REQUEST_TIMEOUT_MS));
			deadline.async_wait([self = shared_from_this()](const asio::error_code& e) {
				if (e != asio::error::operation_aborted)
					self->socket.cancel();
			});
			ReadHeaders();
		}

		void ReadHeaders()
		{
			asio::async_read_until(socket, asio::dynamic_buffer(inBuffer), "\r\n\r\n",
				[self = shared_from_this()](const asio::error_code& e, size_t n) {
					if (e) {
						self->deadline.cancel();
						return;
					}
					self->HandleRequest(n);
				});
		}

		void HandleRequest(size_t headerEnd)
		{
			const std::string headerText(reinterpret_cast<const char*>(inBuffer.data()), headerEnd);

			// request line: "METHOD /path HTTP/1.1"
			const size_t eol = headerText.find("\r\n");
			const std::string requestLine = headerText.substr(0, eol);
			const size_t sp1 = requestLine.find(' ');
			const size_t sp2 = (sp1 == std::string::npos) ? std::string::npos : requestLine.find(' ', sp1 + 1);

			if (sp1 == std::string::npos || sp2 == std::string::npos) {
				Respond({400, "Bad Request", ""});
				return;
			}

			const std::string method = requestLine.substr(0, sp1);
			const std::string path = requestLine.substr(sp1 + 1, sp2 - sp1 - 1);

			const std::string name = HeaderValue(headerText, "X-Spring-Name");
			const std::string passwd = HeaderValue(headerText, "X-Spring-Password");

			if (method == "POST" && path == "/snapshot") {
				bool lenOk = false;
				const uint32_t contentLength = ParseUint(HeaderValue(headerText, "Content-Length"), lenOk, 0);
				if (!lenOk || contentLength == 0 || contentLength > MAX_SNAPSHOT_BYTES) {
					Respond({400, "Bad Request", ""});
					return;
				}

				bool authOk = false;
				{
					std::lock_guard<std::mutex> lock(owner.mtx);
					authOk = owner.transferStarted && (name == owner.providerName) && (passwd == owner.providerPasswd);
				}
				if (!authOk) {
					LOG_L(L_WARNING, "[SnapshotHttpServer] POST /snapshot auth failed (name=\"%s\", transfer=%d)", name.c_str(), (int) owner.transferStarted);
					Respond({403, "Forbidden", ""});
					return;
				}

				const size_t buffered = inBuffer.size() - headerEnd;
if (buffered < contentLength) {
				inBuffer.resize(headerEnd + contentLength);
				asio::async_read(socket, asio::buffer(inBuffer.data() + headerEnd + buffered, contentLength - buffered),
					[self = shared_from_this(), headerEnd, contentLength, name, passwd](const asio::error_code& e, size_t) {
						if (e) {
							self->deadline.cancel();
							return;
						}
						self->StoreSnapshot(headerEnd, contentLength);
					});
				return;
			}

				// body already buffered
				StoreSnapshot(headerEnd, contentLength);
				return;
			}

			if (method == "GET" && path == "/snapshot") {
				bool authOk = false;
				Snapshot snap;
				{
					std::lock_guard<std::mutex> lock(owner.mtx);
					authOk = owner.transferStarted && (name == owner.joinerName) && (passwd == owner.joinerPasswd);
					if (authOk) {
						snap = owner.snapshot;
						if (snap.valid()) {
							++owner.activeDownloads;
							countedDownload = true;
						}
					}
				}
				if (!authOk) {
					LOG_L(L_WARNING, "[SnapshotHttpServer] GET /snapshot auth failed (name=\"%s\", transfer=%d)", name.c_str(), (int) owner.transferStarted);
					Respond({403, "Forbidden", ""});
					return;
				}
				if (!snap.valid()) {
					LOG_L(L_WARNING, "[SnapshotHttpServer] GET /snapshot before any upload");
					Respond({404, "Not Found", ""});
					return;
				}

				std::string body(reinterpret_cast<const char*>(snap.compressed.data()), snap.compressed.size());
				HttpResponse resp;
				resp.code = 200;
				resp.status = "OK";
				resp.body = std::move(body);
				resp.xFrame = snap.frameNum;
				resp.xSize = snap.uncompressedSize;
				Respond(std::move(resp));
				return;
			}

			Respond({404, "Not Found", ""});
		}

		void StoreSnapshot(size_t headerEnd, uint32_t contentLength)
		{
			bool sizeOk = false;
			const int64_t frameNum = ParseInt(HeaderValue(std::string(reinterpret_cast<const char*>(inBuffer.data()), headerEnd), "X-Spring-Frame"), sizeOk, -1);
			bool uncompOk = false;
			const uint32_t uncompressedSize = ParseUint(HeaderValue(std::string(reinterpret_cast<const char*>(inBuffer.data()), headerEnd), "X-Spring-Size"), uncompOk, 0);
			bool crcOk = false;
			const uint32_t crc32 = ParseUint(HeaderValue(std::string(reinterpret_cast<const char*>(inBuffer.data()), headerEnd), "X-Spring-Crc32"), crcOk, 0);

			if (frameNum < 0 || !uncompOk || !crcOk) {
				Respond({400, "Bad Request", ""});
				return;
			}

			{
				std::lock_guard<std::mutex> lock(owner.mtx);

				// Do not replace a snapshot that is currently being downloaded
				// or has already been announced to the joiner.
				if (owner.activeDownloads > 0 || owner.snapshotTaken) {
					LOG_L(L_WARNING, "[SnapshotHttpServer] rejecting new snapshot while previous one is downloading (%d) or announced (%d)",
						owner.activeDownloads, (int) owner.snapshotTaken);
					Respond({409, "Conflict", ""});
					return;
				}

				// A new snapshot always deletes the old one.
				owner.snapshot = Snapshot();
				owner.snapshot.frameNum = (int32_t) frameNum;
				owner.snapshot.uncompressedSize = uncompressedSize;
				owner.snapshot.crc32 = crc32;
				owner.snapshot.compressed.assign(inBuffer.data() + headerEnd, inBuffer.data() + headerEnd + contentLength);
				owner.hasUpload = true;
				owner.snapshotTaken = false;
			}

			LOG("[SnapshotHttpServer] stored midgame snapshot at frame %d (%u bytes) from provider", (int) frameNum, contentLength);
			Respond({200, "OK", ""});
		}

		void Respond(HttpResponse&& resp)
		{
			std::string head = "HTTP/1.1 " + std::to_string(resp.code) + " " + resp.status + "\r\n";
			head += "Content-Length: " + std::to_string(resp.body.size()) + "\r\n";
			if (resp.xFrame >= 0)
				head += "X-Spring-Frame: " + std::to_string(resp.xFrame) + "\r\n";
			head += "Connection: close\r\n";
			head += "Server: RecoilEngine\r\n";
			head += "\r\n";

			outBuffer.clear();
			outBuffer.insert(outBuffer.end(), head.begin(), head.end());
			outBuffer.insert(outBuffer.end(), resp.body.begin(), resp.body.end());

			asio::async_write(socket, asio::buffer(outBuffer),
				[self = shared_from_this()](const asio::error_code& e, size_t) {
					self->deadline.cancel();
					self->ReleaseDownload();
					self->socket.close();
				});
		}
	};

	void Accept()
	{
		acceptor->async_accept([this](const asio::error_code& e, asio::ip::tcp::socket socket) {
			if (!e) {
				std::make_shared<Session>(*this, std::move(socket))->Start();
			}
			if (running)
				Accept();
		});
	}
};


SnapshotHttpServer::SnapshotHttpServer()
{
	impl = std::make_unique<Impl>();
}

SnapshotHttpServer::~SnapshotHttpServer()
{
	Stop();
}

bool SnapshotHttpServer::Start(const std::string& hostIP, int port)
{
	if (impl->running)
		return true;

	try {
		asio::error_code ec;

		// always bind every interface: the clients dial the address the game
		// server advertised to them (lobby/advertised IP), which may differ
		// from the local myClientSetup->hostIP (e.g. NAT'd dedicated hosts).
		// prefer a dual-stack IPv6 socket (accepts both IPv6 and IPv4-mapped
		// connections), falling back to IPv4-only when IPv6 is unavailable.
		asio::ip::tcp protocol = asio::ip::tcp::v6();
		asio::ip::address anyAddr = asio::ip::address_v6::any();

		impl->acceptor = std::make_unique<asio::ip::tcp::acceptor>(impl->io);
		impl->acceptor->open(protocol, ec);
		if (ec) {
			protocol = asio::ip::tcp::v4();
			anyAddr  = asio::ip::address_v4::any();
			impl->acceptor->open(protocol, ec);
		}
		if (ec)
			throw std::runtime_error("open failed: " + ec.message());

		if (anyAddr.is_v6()) {
			// dual-stack socket: a v4-mapped address in a "connect to IPv4"
			// client resolves onto the same listener (like the UDP game server,
			// which may bind either ::1 or 0.0.0.0 depending on the host cfg)
			impl->acceptor->set_option(asio::ip::v6_only(false), ec);
			if (ec)
				LOG_L(L_WARNING, "[SnapshotHttpServer] IPV6_V6ONLY clear failed (%s), IPv4-only clients may be unable to connect", ec.message().c_str());
		}

		// allow rebinding quickly after a crash/restart (like the UDP listener)
		impl->acceptor->set_option(asio::ip::tcp::acceptor::reuse_address(true), ec);
		impl->acceptor->bind(asio::ip::tcp::endpoint(anyAddr, (unsigned short) port), ec);
		if (ec)
			throw std::runtime_error("bind on " + anyAddr.to_string() + ":" + std::to_string(port) + " failed: " + ec.message());

		impl->acceptor->listen(asio::socket_base::max_listen_connections, ec);
		if (ec)
			throw std::runtime_error("listen failed: " + ec.message());

		impl->running = true;
		impl->thread = std::thread([this]() { impl->io.run(); });
		impl->Accept();

		LOG("[SnapshotHttpServer] listening on %s:%d for midgame join transfers", anyAddr.to_string().c_str(), port);
		return true;
	} catch (const std::exception& ex) {
		LOG_L(L_ERROR, "[SnapshotHttpServer] failed to start: %s (midgame joins will fall back to full replay)", ex.what());
		impl->acceptor.reset();
		return false;
	}
}

void SnapshotHttpServer::Stop()
{
	if (!impl->running)
		return;

	impl->running = false;
	impl->io.stop();
	if (impl->thread.joinable())
		impl->thread.join();
	impl->acceptor.reset();
}

bool SnapshotHttpServer::BeginTransfer(const std::string& providerName, const std::string& providerPasswd,
                                       const std::string& joinerName, const std::string& joinerPasswd)
{
	std::lock_guard<std::mutex> lock(impl->mtx);

	if (!impl->running) {
		LOG_L(L_WARNING, "[SnapshotHttpServer] refused snapshot transfer: HTTP server is not running");
		return false;
	}

	if (impl->activeDownloads > 0) {
		LOG_L(L_WARNING, "[SnapshotHttpServer] refusing new snapshot transfer while %d download(s) are in progress", impl->activeDownloads);
		return false;
	}

	// A new snapshot always deletes the old one.
	impl->snapshot = Snapshot();
	impl->providerName = providerName;
	impl->providerPasswd = providerPasswd;
	impl->joinerName = joinerName;
	impl->joinerPasswd = joinerPasswd;
	impl->transferStarted = true;
	impl->hasUpload = false;
	impl->snapshotTaken = false;
	return true;
}

void SnapshotHttpServer::EndTransfer()
{
	{
		std::lock_guard<std::mutex> lock(impl->mtx);
		impl->transferStarted = false;
		impl->providerName.clear();
		impl->providerPasswd.clear();
		impl->joinerName.clear();
		impl->joinerPasswd.clear();
		impl->hasUpload = false;
		impl->snapshotTaken = false;
		impl->snapshot = Snapshot();
	}
}

bool SnapshotHttpServer::TakeSnapshot(Snapshot& out)
{
	std::lock_guard<std::mutex> lock(impl->mtx);

	if (!impl->hasUpload)
		return false;

	out = impl->snapshot;
	impl->hasUpload = false;
	impl->snapshotTaken = true;
	return out.valid();
}


/*
 * Client side helper (provider POST / joiner GET)
 */

namespace {

struct ClientGate {
	bool ok = false;
	std::vector<uint8_t> buf;
};

// runs setup() on io; on timeout the in-flight socket operation is actively
// cancelled before io stops, so a hung server never leaves a worker blocked
template <typename F>
bool RunWithDeadline(asio::io_context& io, asio::ip::tcp::socket& socket, int timeoutMs, const F& setup)
{
	bool timedOut = false;
	asio::steady_timer timer(io);
	timer.expires_after(std::chrono::milliseconds(timeoutMs));
	timer.async_wait([&](const asio::error_code& e) {
		if (e == asio::error::operation_aborted)
			return;
		timedOut = true;
		socket.cancel();
		io.stop();
	});

	setup();
	io.run();
	return !timedOut;
}

bool ResolveEndpoint(asio::io_context& io, const std::string& hostIP, int port, asio::ip::tcp::endpoint& ep)
{
	asio::error_code ec;
	asio::ip::tcp::resolver resolver(io);
	asio::ip::tcp::resolver::results_type results =  resolver.resolve(hostIP, std::to_string(port), ec);
	if (ec || results.empty())
		return false;
	// the server accepts connections on the IPv4 loopback/all interfaces, but
	// "localhost" may resolve to an IPv6 address first; prefer an IPv4 endpoint
	for (const auto& entry: results) {
		const auto addr = entry.endpoint().address();
		if (!addr.is_v4())
			continue;
		ep = entry.endpoint();
		return true;
	}
	ep = results.begin()->endpoint();
	return true;
}

std::string BuildHeaders(const std::string& name, const std::string& passwd, size_t contentLength, int32_t frameNum, uint32_t uncompressedSize, uint32_t crc32)
{
	std::string h = "Host: localhost\r\n";
	h += "User-Agent: RecoilEngine\r\n";
	h += "X-Spring-Name: " + name + "\r\n";
	h += "X-Spring-Password: " + passwd + "\r\n";
	h += "Content-Length: " + std::to_string(contentLength) + "\r\n";
	if (frameNum >= 0) {
		h += "X-Spring-Frame: " + std::to_string(frameNum) + "\r\n";
		h += "X-Spring-Size: " + std::to_string(uncompressedSize) + "\r\n";
		h += "X-Spring-Crc32: " + std::to_string(crc32) + "\r\n";
	}
	h += "Connection: close\r\n";
	return h;
}

// parses the response headers for a 200 + the Content-Length
bool ParseResponseHeaders(const std::vector<uint8_t>& buf, size_t& headerEnd, uint32_t& contentLength)
{
	std::string hs(reinterpret_cast<const char*>(buf.data()), buf.size());
	const size_t he = hs.find("\r\n\r\n");
	if (he == std::string::npos)
		return false;
	headerEnd = he + 4;

	const size_t eol = hs.find("\r\n");
	if (eol == std::string::npos)
		return false;

	// status line: "HTTP/1.1 200 OK"
	const std::string statusLine = hs.substr(0, eol);
	const size_t sp = statusLine.find(' ');
	if (sp == std::string::npos)
		return false;

	const std::string codeStr = statusLine.substr(sp + 1, 3);
	if (codeStr != "200")
		return false;

	bool ok = false;
	contentLength = ParseUint(HeaderValue(hs, "Content-Length"), ok, 0);
	return ok;
}

} // namespace

namespace SnapshotHttpClient {

bool PostSnapshot(const std::string& hostIP, int port,
                  const std::string& name, const std::string& passwd,
                  int32_t frameNum, uint32_t uncompressedSize, uint32_t crc32,
                  const std::vector<uint8_t>& compressed, int timeoutMs)
{
	asio::io_context io;
	asio::ip::tcp::endpoint ep;
	if (!ResolveEndpoint(io, hostIP, port, ep)) {
		LOG_L(L_ERROR, "[SnapshotHttpClient::%s] cannot resolve host \"%s\"", __func__, hostIP.c_str());
		return false;
	}

	ClientGate gate;
	asio::ip::tcp::socket socket(io);

	const std::string headers = BuildHeaders(name, passwd, compressed.size(), frameNum, uncompressedSize, crc32);
	const std::string request = "POST /snapshot HTTP/1.1\r\n" + headers + "\r\n";

	std::vector<uint8_t> wire;
	wire.reserve(request.size() + compressed.size());
	wire.insert(wire.end(), request.begin(), request.end());
	wire.insert(wire.end(), compressed.begin(), compressed.end());

	LOG("[SnapshotHttpClient::%s] uploading %u-byte snapshot (frame %d, %u raw) to %s:%d",
		__func__, (uint32_t) compressed.size(), (int) frameNum, uncompressedSize, hostIP.c_str(), port);

	RunWithDeadline(io, socket, timeoutMs, [&]() {
		socket.async_connect(ep, [&](const asio::error_code& ec) {
			if (ec) {
				LOG_L(L_ERROR, "[SnapshotHttpClient::%s] connect to %s:%d failed: %s", __func__, hostIP.c_str(), port, ec.message().c_str());
				io.stop();
				return;
			}
			asio::async_write(socket, asio::buffer(wire), [&](const asio::error_code& e2, size_t) {
				if (e2) {
					LOG_L(L_ERROR, "[SnapshotHttpClient::%s] write failed: %s", __func__, e2.message().c_str());
					io.stop();
					return;
				}
				gate.buf.clear();
				asio::async_read_until(socket, asio::dynamic_buffer(gate.buf), "\r\n\r\n",
					[&](const asio::error_code& e3, size_t) {
						if (e3) {
							LOG_L(L_ERROR, "[SnapshotHttpClient::%s] no response headers from host: %s", __func__, e3.message().c_str());
							io.stop();
							return;
						}
						size_t headerEnd = 0;
						uint32_t contentLength = 0;
						if (!ParseResponseHeaders(gate.buf, headerEnd, contentLength)) {
							LOG_L(L_ERROR, "[SnapshotHttpClient::%s] unexpected response from host:\n%s", __func__, std::string(reinterpret_cast<const char*>(gate.buf.data()), std::min<size_t>(gate.buf.size(), 256)).c_str());
							io.stop();
							return;
						}
						// drain the (tiny) response body so the peer can close cleanly
						const size_t have = gate.buf.size() - headerEnd;
						if (have < contentLength) {
							gate.buf.resize(headerEnd + contentLength);
							asio::async_read(socket, asio::buffer(gate.buf.data() + headerEnd + have, contentLength - have),
								[&](const asio::error_code& e4, size_t) {
									gate.ok = !e4;
									io.stop();
								});
						} else {
							gate.ok = true;
							io.stop();
						}
					});
			});
		});
	});

	return gate.ok;
}

bool GetSnapshotImpl(const std::string& hostIP, int port,
                     const std::string& name, const std::string& passwd,
                     std::vector<uint8_t>& out, int timeoutMs,
                     const std::function<void(size_t haveBytes, size_t totalBytes)>& progressCb)
{
	asio::io_context io;
	asio::ip::tcp::endpoint ep;
	if (!ResolveEndpoint(io, hostIP, port, ep)) {
		LOG_L(L_ERROR, "[SnapshotHttpClient::%s] cannot resolve host \"%s\"", __func__, hostIP.c_str());
		return false;
	}

	ClientGate gate;
	asio::ip::tcp::socket socket(io);

	const std::string headers = BuildHeaders(name, passwd, 0, -1, 0, 0);
	const std::string request = "GET /snapshot HTTP/1.1\r\n" + headers + "\r\n";

	RunWithDeadline(io, socket, timeoutMs, [&]() {
		auto retryTimer = std::make_shared<asio::steady_timer>(io);
		auto connectTries = std::make_shared<int>(0);
		auto tryConnect = std::make_shared<std::function<void(const asio::error_code&)>>();
		*tryConnect = [&, retryTimer, connectTries, tryConnect](const asio::error_code& ec) {
			if (ec) {
				if (++*connectTries < 20) {
					LOG("[SnapshotHttpClient::%s] connect to %s:%d failed (%s) - attempt %d, retrying", __func__, hostIP.c_str(), port, ec.message().c_str(), *connectTries);
					retryTimer->expires_after(std::chrono::milliseconds(300));
					retryTimer->async_wait([&, tryConnect](const asio::error_code& te) {
						if (te)
							return;
						socket.async_connect(ep, *tryConnect);
					});
					return;
				}
				LOG_L(L_ERROR, "[SnapshotHttpClient::%s] connect to %s:%d failed: %s", __func__, hostIP.c_str(), port, ec.message().c_str());
				io.stop();
				return;
			}
			LOG("[SnapshotHttpClient::%s] connected to %s:%d", __func__, hostIP.c_str(), port);
			asio::async_write(socket, asio::buffer(request), [&](const asio::error_code& e2, size_t) {
				if (e2) {
					LOG_L(L_ERROR, "[SnapshotHttpClient::%s] write failed: %s", __func__, e2.message().c_str());
					io.stop();
					return;
				}
				gate.buf.reserve(2 * 1024 * 1024);
				asio::async_read_until(socket, asio::dynamic_buffer(gate.buf), "\r\n\r\n",
					[&](const asio::error_code& e3, size_t) {
						if (e3) {
							LOG_L(L_ERROR, "[SnapshotHttpClient::%s] no response headers from host: %s", __func__, e3.message().c_str());
							io.stop();
							return;
						}
						size_t headerEnd = 0;
						uint32_t contentLength = 0;
						if (!ParseResponseHeaders(gate.buf, headerEnd, contentLength) || contentLength > MAX_SNAPSHOT_BYTES) {
							LOG_L(L_ERROR, "[SnapshotHttpClient::%s] unexpected response from host:\n%s", __func__, std::string(reinterpret_cast<const char*>(gate.buf.data()), std::min<size_t>(gate.buf.size(), 256)).c_str());
							io.stop();
							return;
						}

						if (progressCb)
							progressCb(std::min<size_t>(gate.buf.size(), headerEnd + contentLength) - headerEnd, contentLength);

						// read the body in bounded chunks so progress is
						// reported continuously for large snapshots. The chunk
						// state lives in shared_ptrs: the recursive read loop
						// outlives the read_until completion handler's frame,
						// so nothing here may reference that frame's locals.
						//
						// The full body buffer is sized up-front and each read
						// targets the exact next offset: async_read_some may
						// return fewer bytes than requested, and any slack in
						// an incrementally-grown buffer would end up in the
						// final slice (corrupting the snapshot CRC). body->received
						// is the *actual* byte count filled so far.
						struct BodyRead {
							size_t headerEnd = 0;
							uint32_t contentLength = 0;
							size_t received = 0;
						};
						auto body = std::make_shared<BodyRead>();
						body->headerEnd = headerEnd;
						body->contentLength = contentLength;
						// the read_until call may have pulled body bytes in
						// along with the headers, they are already in the buffer
						body->received = (gate.buf.size() > headerEnd) ? (gate.buf.size() - headerEnd) : 0;
						// pre-allocate exactly the raw body; subsequent reads
						// write at [headerEnd + received, ...) with no slack
						gate.buf.resize(headerEnd + contentLength);

						std::shared_ptr<std::function<void()>> readBody = std::make_shared<std::function<void()>>();
						*readBody = [&gate, &socket, &io, body, readBody, progressCb]() {
							const size_t remain = body->contentLength - body->received;
							if (remain == 0) {
								gate.ok = true;
								io.stop();
								return;
							}
							const size_t chunk = std::min<size_t>(remain, 64 * 1024);
							socket.async_read_some(asio::buffer(gate.buf.data() + body->headerEnd + body->received, chunk),
								[&gate, &socket, &io, body, readBody, progressCb](const asio::error_code& e4, size_t n) {
									if (e4) {
										io.stop();
										return;
									}
									body->received += n;
									if (progressCb)
										progressCb(body->received, body->contentLength);
									(*readBody)();
								});
						};
						(*readBody)();
					});
			});
		};
		socket.async_connect(ep, *tryConnect);
	});

	if (gate.ok) {
		size_t headerEnd = 0;
		uint32_t contentLength = 0;
		if (!ParseResponseHeaders(gate.buf, headerEnd, contentLength) || headerEnd + contentLength > gate.buf.size())
			return false;
		out.assign(gate.buf.begin() + headerEnd, gate.buf.begin() + headerEnd + contentLength);
	}
	return gate.ok;
}

bool GetSnapshot(const std::string& hostIP, int port,
                 const std::string& name, const std::string& passwd,
                 std::vector<uint8_t>& out, int timeoutMs)
{
	return GetSnapshotImpl(hostIP, port, name, passwd, out, timeoutMs, nullptr);
}

void GetSnapshotAsync(std::shared_ptr<SnapshotDownload> dl,
                      const std::string& hostIP, int port,
                      const std::string& name, const std::string& passwd,
                      int timeoutMs)
{
	std::function<void(size_t, size_t)> progressCb = [dl](size_t haveBytes, size_t totalBytes) {
		dl->totalBytes.store((uint32_t) totalBytes, std::memory_order_relaxed);
		dl->bytesReceived.store((uint32_t) haveBytes, std::memory_order_relaxed);
	};

	dl->totalBytes.store(0, std::memory_order_relaxed);
	dl->bytesReceived.store(0, std::memory_order_relaxed);

	const bool ok = GetSnapshotImpl(hostIP, port, name, passwd, dl->data, timeoutMs, progressCb);

	dl->phase.store(ok ? SnapshotDownload::DONE : SnapshotDownload::FAILED, std::memory_order_release);
}

} // namespace SnapshotHttpClient
