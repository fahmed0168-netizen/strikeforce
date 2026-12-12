#include "Net/Socket.h"

#include <cstring>

#include "Core/Log.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace sf {
namespace {

#ifdef _WIN32
using SocketHandle = SOCKET;
constexpr SocketHandle kBadSocket = INVALID_SOCKET;

bool ensureWinsock() {
    static bool started = false;
    if (started) return true;
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) return false;
    started = true;
    return true;
}
#else
using SocketHandle = int;
constexpr SocketHandle kBadSocket = -1;
bool ensureWinsock() { return true; }
#endif

bool setNonBlocking(SocketHandle handle) {
#ifdef _WIN32
    u_long mode = 1;
    return ioctlsocket(handle, FIONBIO, &mode) == 0;
#else
    const int flags = fcntl(handle, F_GETFL, 0);
    return flags >= 0 && fcntl(handle, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

} // namespace

UdpSocket::~UdpSocket() { close(); }

bool UdpSocket::open(unsigned short port, std::string* error) {
    if (!ensureWinsock()) {
        if (error) *error = "network stack could not start";
        return false;
    }
    close();

    const SocketHandle handle = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (handle == kBadSocket) {
        if (error) *error = "socket could not be created";
        return false;
    }
    if (!setNonBlocking(handle)) {
        if (error) *error = "socket could not be made non-blocking";
#ifdef _WIN32
        closesocket(handle);
#else
        ::close(handle);
#endif
        return false;
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);
    if (::bind(handle, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
        if (error) *error = "port " + std::to_string(port) + " is already in use";
#ifdef _WIN32
        closesocket(handle);
#else
        ::close(handle);
#endif
        return false;
    }

    // Ask the operating system which port we actually got when 0 was requested.
    sockaddr_in bound{};
#ifdef _WIN32
    int length = sizeof(bound);
#else
    socklen_t length = sizeof(bound);
#endif
    if (getsockname(handle, reinterpret_cast<sockaddr*>(&bound), &length) == 0) {
        m_localPort = ntohs(bound.sin_port);
    } else {
        m_localPort = port;
    }
#ifdef _WIN32
    m_handle = static_cast<std::intptr_t>(handle);
#else
    m_handle = handle;
#endif
    return true;
}

void UdpSocket::close() {
    if (m_handle == kInvalidHandle) return;
#ifdef _WIN32
    closesocket(static_cast<SocketHandle>(m_handle));
#else
    ::close(static_cast<SocketHandle>(m_handle));
#endif
    m_handle = kInvalidHandle;
    m_localPort = 0;
}

bool UdpSocket::sendTo(const std::string& host, unsigned short port, const void* data, int bytes) {
    if (m_handle == kInvalidHandle || !data || bytes <= 0) return false;
    std::string address;
    if (!resolveHost(host, &address)) return false;

    sockaddr_in target{};
    target.sin_family = AF_INET;
    target.sin_port = htons(port);
    if (inet_pton(AF_INET, address.c_str(), &target.sin_addr) != 1) return false;

    const int sent = static_cast<int>(::sendto(static_cast<SocketHandle>(m_handle),
                                               static_cast<const char*>(data), bytes, 0,
                                               reinterpret_cast<const sockaddr*>(&target),
                                               sizeof(target)));
    return sent == bytes;
}

int UdpSocket::receiveFrom(void* data, int maxBytes, std::string* fromHost,
                           unsigned short* fromPort) {
    if (m_handle == kInvalidHandle || !data || maxBytes <= 0) return -1;
    sockaddr_in from{};
#ifdef _WIN32
    int length = sizeof(from);
#else
    socklen_t length = sizeof(from);
#endif
    const int received = static_cast<int>(::recvfrom(static_cast<SocketHandle>(m_handle),
                                                     static_cast<char*>(data), maxBytes, 0,
                                                     reinterpret_cast<sockaddr*>(&from), &length));
    if (received <= 0) {
        // Non-blocking sockets report "nothing waiting" as an error; treat it as
        // an empty read rather than a failure.
        return 0;
    }
    if (fromHost) {
        char buffer[64] = {0};
        inet_ntop(AF_INET, &from.sin_addr, buffer, sizeof(buffer));
        *fromHost = buffer;
    }
    if (fromPort) *fromPort = ntohs(from.sin_port);
    return received;
}

bool resolveHost(const std::string& host, std::string* address) {
    if (!address) return false;
    sockaddr_in probe{};
    if (inet_pton(AF_INET, host.c_str(), &probe.sin_addr) == 1) {
        *address = host;
        return true;
    }
    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    addrinfo* result = nullptr;
    if (getaddrinfo(host.c_str(), nullptr, &hints, &result) != 0 || !result) return false;
    const auto* found = reinterpret_cast<sockaddr_in*>(result->ai_addr);
    char buffer[64] = {0};
    inet_ntop(AF_INET, &found->sin_addr, buffer, sizeof(buffer));
    *address = buffer;
    freeaddrinfo(result);
    return !address->empty();
}

} // namespace sf
