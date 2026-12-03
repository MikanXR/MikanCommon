#pragma once

#include <cstdint>
#include <string>

// A plain TCP client for the socket check: it connects to a port on this
// machine, and sends and receives without blocking, so the check can poll the
// server under test between calls. The server has no thread of its own.
class LoopbackClient
{
public:
	explicit LoopbackClient(uint16_t port);
	~LoopbackClient();

	LoopbackClient(const LoopbackClient&)= delete;
	LoopbackClient& operator=(const LoopbackClient&)= delete;

	bool isConnected() const { return m_bConnected; }

	// Sends every byte of the text. False when the connection failed.
	bool sendText(const std::string& text);

	// Appends whatever bytes have arrived to outText. False once the server
	// has closed the connection or it failed.
	bool receiveAvailable(std::string& outText);

	void close();

private:
	// Wide enough for a SOCKET on Windows and a file descriptor elsewhere
	uintptr_t m_socket= 0;
	bool m_bConnected= false;
	bool m_bWinsockStarted= false;
};
