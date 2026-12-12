#pragma once

#include <cstdint>
#include <string>

namespace sf {

/// A non-blocking UDP socket. One per process is enough for this game: a server
/// talks to every client through it, a client uses it to talk to the server.
class UdpSocket {
public:
    UdpSocket() = default;
    ~UdpSocket();

    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    /// Binds to a local port. Port 0 asks the operating system for one, which
    /// is what the tests use.
    bool open(unsigned short port, std::string* error);
    void close();
    bool isOpen() const { return m_handle != kInvalidHandle; }
    unsigned short localPort() const { return m_localPort; }

    /// Sends one datagram. host is a name or a dotted address.
    bool sendTo(const std::string& host, unsigned short port, const void* data, int bytes);

    /// Receives one datagram without blocking. Returns the byte count, 0 when
    /// nothing is waiting, or -1 on a real error.
    int receiveFrom(void* data, int maxBytes, std::string* fromHost, unsigned short* fromPort);

private:
    static constexpr std::intptr_t kInvalidHandle = -1;
    std::intptr_t m_handle = kInvalidHandle;
    unsigned short m_localPort = 0;
};

/// Resolves a host name to a dotted IPv4 address. Returns false when the name
/// does not resolve.
bool resolveHost(const std::string& host, std::string* address);

} // namespace sf
