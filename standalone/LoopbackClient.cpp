#include "LoopbackClient.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "Ws2_32.lib")
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#define INVALID_SOCKET (-1)
#define SOCKET int
#define closesocket(s) ::close(s)
#endif

#include <cerrno>

LoopbackClient::LoopbackClient(uint16_t port)
{
#if defined(_WIN32)
	WSADATA wsaData;
	if (::WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
		return;
	m_bWinsockStarted= true;
#endif

	SOCKET client= ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (client == INVALID_SOCKET)
		return;

	sockaddr_in addr{};
	addr.sin_family= AF_INET;
	addr.sin_addr.s_addr= htonl(INADDR_LOOPBACK);
	addr.sin_port= htons(port);

	// The connect blocks: the listener's backlog takes it before the server polls
	if (::connect(client, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0)
	{
		closesocket(client);
		return;
	}

#if defined(_WIN32)
	u_long mode= 1;
	::ioctlsocket(client, FIONBIO, &mode);
#else
	const int flags= ::fcntl(client, F_GETFL, 0);
	::fcntl(client, F_SETFL, flags | O_NONBLOCK);
#endif

	m_socket= static_cast<uintptr_t>(client);
	m_bConnected= true;
}

LoopbackClient::~LoopbackClient()
{
	close();

#if defined(_WIN32)
	if (m_bWinsockStarted)
		::WSACleanup();
#endif
}

void LoopbackClient::close()
{
	if (m_bConnected)
	{
		closesocket(static_cast<SOCKET>(m_socket));
		m_bConnected= false;
	}
}

bool LoopbackClient::sendText(const std::string& text)
{
	if (!m_bConnected)
		return false;

	// A few bytes into an empty loopback send buffer go out in one call
	const int sent=
		static_cast<int>(::send(static_cast<SOCKET>(m_socket), text.c_str(), static_cast<int>(text.size()), 0));
	return sent == static_cast<int>(text.size());
}

bool LoopbackClient::receiveAvailable(std::string& outText)
{
	if (!m_bConnected)
		return false;

	char buffer[256];
	while (true)
	{
		const int received=
			static_cast<int>(::recv(static_cast<SOCKET>(m_socket), buffer, static_cast<int>(sizeof(buffer)), 0));
		if (received > 0)
		{
			outText.append(buffer, static_cast<size_t>(received));
			continue;
		}

		if (received == 0)
			return false;

#if defined(_WIN32)
		return ::WSAGetLastError() == WSAEWOULDBLOCK;
#else
		return errno == EWOULDBLOCK || errno == EAGAIN;
#endif
	}
}
