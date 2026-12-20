//*****************************************************************************
// NtlNetEventsMac.cpp - Winsock event notification for the client's network code (macOS only)
//
// CNtlClientNet has two back ends and both rely on Winsock's "tell me when the socket is ready" calls:
//   * event based   WSAEventSelect + WSAWaitForMultipleEvents + WSAEnumNetworkEvents
//   * message based WSAAsyncSelect (a window message per event)
// Both are served by one watcher thread that poll()s the registered sockets and turns readiness into Winsock events:
//   FD_CONNECT   a socket that was connecting is connected now (or failed: error code in iErrorCode[FD_CONNECT_BIT])
//   FD_READ      data (or an end of stream) can be read
//   FD_WRITE     the socket became writable (after connecting, and again whenever it goes from full to writable)
//   FD_CLOSE     the peer closed or reset the connection
// Registration usually happens before connect(), like on Windows: a socket that is neither connected nor failing
// is idle and reports nothing.
//*****************************************************************************
#if defined(__APPLE__)

#include "macos_shim/win32_client.h"

#include <poll.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/socket.h>
#include <netinet/in.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace
{
	struct sWsaEvent
	{
		std::mutex					lock;
		std::condition_variable		signal;
		bool						signaled = false;
	};

	struct sWatch
	{
		SOCKET		socket = -1;
		sWsaEvent*	event = NULL;			// event based
		HWND		window = NULL;			// message based
		UINT		message = 0;
		long		mask = 0;
		long		pending = 0;			// events not yet picked up by WSAEnumNetworkEvents
		int			errors[10] = {};
		bool		connected = false;
		bool		wasWritable = false;
		bool		closeReported = false;
		std::chrono::steady_clock::time_point registeredAt = std::chrono::steady_clock::now();
	};

	// never destroyed: the watcher thread keeps using them while the process exits, and a destroyed mutex / map crashed it there
	std::mutex&					g_watchLock = *new std::mutex;
	std::map<SOCKET, sWatch>&	g_watches = *new std::map<SOCKET, sWatch>;
	std::thread*				g_watcher = NULL;
	int							g_wakePipe[2] = { -1, -1 };

	void SignalEvent(sWsaEvent* event)
	{
		std::lock_guard<std::mutex> guard(event->lock);
		event->signaled = true;
		event->signal.notify_all();
	}

	void Raise(sWatch& watch, long flag, int bit, int error)
	{
		static const bool trace = getenv("OPENDBO_TRACE") != NULL;
		if (trace)
			fprintf(stderr, "[OpenDBO] socket %d event 0x%02lx error %d (mask 0x%02lx)\n", (int)watch.socket, flag, error, watch.mask);
		if (!(watch.mask & flag))
			return;
		watch.pending |= flag;
		watch.errors[bit] = error;
		if (watch.event)
			SignalEvent(watch.event);
		if (watch.window)
			PostMessageA(watch.window, watch.message, (WPARAM)watch.socket, (LPARAM)((error << 16) | flag));
	}

	void Examine(sWatch& watch, short revents)
	{
		int socketError = 0;
		socklen_t length = sizeof(socketError);
		getsockopt(watch.socket, SOL_SOCKET, SO_ERROR, &socketError, &length);

		if (!watch.connected)
		{
			// Callers store the handle that Connect() returns only after WSAEventSelect() has been called; a connect to
			// a local server completes within microseconds, so the first event is held back a moment (Windows' event
			// delivery is that slow in practice) to keep it from overtaking that bookkeeping.
			if (std::chrono::steady_clock::now() - watch.registeredAt < std::chrono::milliseconds(30))
				return;

			struct sockaddr_storage peer;
			socklen_t peerLength = sizeof(peer);
			if (getpeername(watch.socket, (struct sockaddr*)&peer, &peerLength) == 0)
			{
				watch.connected = true;
				Raise(watch, FD_CONNECT, FD_CONNECT_BIT, 0);
				Raise(watch, FD_WRITE, FD_WRITE_BIT, 0);
				watch.wasWritable = true;
			}
			else if (socketError != 0)
			{
				watch.closeReported = true;
				Raise(watch, FD_CONNECT, FD_CONNECT_BIT, socketError);		// the connect attempt failed
			}
			return;		// still connecting, or not connecting yet
		}

		if (watch.closeReported)
			return;

		if (revents & (POLLIN | POLLHUP))
		{
			char probe;
			ssize_t received = recv(watch.socket, &probe, 1, MSG_PEEK | MSG_DONTWAIT);
			if (received > 0)
			{
				if (watch.window || !(watch.pending & FD_READ))		// event based: an unread notification is still waiting, do not repeat it
					Raise(watch, FD_READ, FD_READ_BIT, 0);
			}
			else if (received == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR))
			{
				watch.closeReported = true;
				Raise(watch, FD_READ, FD_READ_BIT, 0);					// Winsock reports the end of stream as a final read ...
				Raise(watch, FD_CLOSE, FD_CLOSE_BIT, received == 0 ? 0 : errno);	// ... followed by the close
			}
		}
		else if (revents & POLLERR)
		{
			watch.closeReported = true;
			Raise(watch, FD_CLOSE, FD_CLOSE_BIT, socketError ? socketError : ECONNRESET);
		}

		bool writable = (revents & POLLOUT) != 0;
		if (writable && !watch.wasWritable)
			Raise(watch, FD_WRITE, FD_WRITE_BIT, 0);
		watch.wasWritable = writable;
	}

	void WatcherLoop()
	{
		for (;;)
		{
			std::vector<struct pollfd> descriptors;
			{
				std::lock_guard<std::mutex> guard(g_watchLock);
				descriptors.push_back({ g_wakePipe[0], POLLIN, 0 });
				for (auto& entry : g_watches)
					descriptors.push_back({ entry.first, (short)(POLLIN | POLLOUT), 0 });
			}

			if (poll(descriptors.data(), (nfds_t)descriptors.size(), 20) < 0 && errno != EINTR)
				continue;

			if (descriptors[0].revents & POLLIN)
			{
				char drain[64];
				while (read(g_wakePipe[0], drain, sizeof(drain)) > 0) {}
			}

			std::lock_guard<std::mutex> guard(g_watchLock);
			for (size_t index = 1; index < descriptors.size(); ++index)
			{
				auto found = g_watches.find(descriptors[index].fd);
				if (found != g_watches.end())
					Examine(found->second, descriptors[index].revents);
			}
		}
	}

	void EnsureWatcher()
	{
		if (g_watcher)
			return;
		if (pipe(g_wakePipe) == 0)
		{
			fcntl(g_wakePipe[0], F_SETFL, O_NONBLOCK);
			fcntl(g_wakePipe[1], F_SETFL, O_NONBLOCK);
		}
		g_watcher = new std::thread(WatcherLoop);
		g_watcher->detach();
	}

	void Wake()
	{
		char byte = 1;
		if (g_wakePipe[1] >= 0)
			(void)!write(g_wakePipe[1], &byte, 1);
	}
}

WSAEVENT WSACreateEvent(void)					{ return new sWsaEvent; }
BOOL WSACloseEvent(WSAEVENT event)
{
	{
		// the watcher thread may still hold this event: detach it before it is freed
		std::lock_guard<std::mutex> guard(g_watchLock);
		for (auto& entry : g_watches)
			if (entry.second.event == static_cast<sWsaEvent*>(event))
				entry.second.event = nullptr;
	}
	delete static_cast<sWsaEvent*>(event);
	return TRUE;
}
BOOL WSASetEvent(WSAEVENT event)				{ SignalEvent(static_cast<sWsaEvent*>(event)); return TRUE; }
BOOL WSAResetEvent(WSAEVENT event)
{
	sWsaEvent* object = static_cast<sWsaEvent*>(event);
	std::lock_guard<std::mutex> guard(object->lock);
	object->signaled = false;
	return TRUE;
}

int WSAEventSelect(SOCKET socket, WSAEVENT event, long networkEvents)
{
	EnsureWatcher();
	{
		std::lock_guard<std::mutex> guard(g_watchLock);
		if (networkEvents == 0)
		{
			g_watches.erase(socket);
		}
		else
		{
			sWatch watch;
			watch.socket = socket;
			watch.event = static_cast<sWsaEvent*>(event);
			watch.mask = networkEvents;
			g_watches[socket] = watch;
		}
	}
	fcntl(socket, F_SETFL, fcntl(socket, F_GETFL, 0) | O_NONBLOCK);		// both calls make the socket non-blocking
	Wake();
	return 0;
}

int WSAAsyncSelect(SOCKET socket, HWND window, UINT message, long networkEvents)
{
	if (getenv("OPENDBO_TRACE"))
		fprintf(stderr, "[OpenDBO] WSAAsyncSelect socket %d window %p message 0x%x mask 0x%lx\n", (int)socket, (void*)window, message, networkEvents);
	EnsureWatcher();
	{
		std::lock_guard<std::mutex> guard(g_watchLock);
		if (networkEvents == 0)
		{
			g_watches.erase(socket);
		}
		else
		{
			sWatch watch;
			watch.socket = socket;
			watch.window = window;
			watch.message = message;
			watch.mask = networkEvents;
			g_watches[socket] = watch;
		}
	}
	fcntl(socket, F_SETFL, fcntl(socket, F_GETFL, 0) | O_NONBLOCK);
	Wake();
	return 0;
}

int WSAEnumNetworkEvents(SOCKET socket, WSAEVENT event, LPWSANETWORKEVENTS networkEvents)
{
	if (!networkEvents)
		return -1;
	memset(networkEvents, 0, sizeof(*networkEvents));
	{
		std::lock_guard<std::mutex> guard(g_watchLock);
		auto found = g_watches.find(socket);
		if (found != g_watches.end())
		{
			networkEvents->lNetworkEvents = found->second.pending;
			memcpy(networkEvents->iErrorCode, found->second.errors, sizeof(networkEvents->iErrorCode));
			if (getenv("OPENDBO_TRACE") && found->second.pending)
				fprintf(stderr, "[OpenDBO] enum socket %d -> events 0x%02lx\n", (int)socket, found->second.pending);
			found->second.pending = 0;
		}
	}
	if (event)
		WSAResetEvent(event);
	return 0;
}

DWORD WSAWaitForMultipleEvents(DWORD count, const WSAEVENT* events, BOOL waitAll, DWORD timeoutMilliseconds, BOOL)
{
	if (count == 0 || !events)
		return WSA_WAIT_FAILED;

	auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMilliseconds);
	for (;;)
	{
		DWORD ready = 0;
		DWORD firstReady = WSA_WAIT_FAILED;
		for (DWORD index = 0; index < count; ++index)
		{
			sWsaEvent* object = static_cast<sWsaEvent*>(events[index]);
			std::lock_guard<std::mutex> guard(object->lock);
			if (object->signaled)
			{
				++ready;
				if (firstReady == WSA_WAIT_FAILED) firstReady = index;
			}
		}
		if (waitAll ? ready == count : ready > 0)
			return WSA_WAIT_EVENT_0 + firstReady;
		if (timeoutMilliseconds != 0xFFFFFFFFu && std::chrono::steady_clock::now() >= deadline)
			return WSA_WAIT_TIMEOUT;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
}

#endif // __APPLE__
