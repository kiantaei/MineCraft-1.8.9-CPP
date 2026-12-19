// MineCraft-CPP: cross-platform blocking TCP socket (Winsock2 / POSIX)
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace mcpp {

class TcpSocket {
public:
    TcpSocket() = default;
    ~TcpSocket();
    TcpSocket(const TcpSocket&) = delete;
    TcpSocket& operator=(const TcpSocket&) = delete;

    // Connects with a timeout (seconds). Returns false on failure.
    bool connect(const std::string& host, uint16_t port, int timeoutSec = 10);

    // Sends exactly len bytes; returns false on error/disconnect.
    bool sendAll(const uint8_t* data, size_t len);

    // Waits up to timeoutMs for any data; returns:
    //   >0 number of bytes read into buf (buf capacity capBytes)
    //    0 timeout expired
    //   -1 error or orderly close
    int recvSome(uint8_t* buf, size_t capBytes, int timeoutMs);

    void close();
    bool isOpen() const { return fd >= 0; }

    void setNoDelay(bool on);

private:
    long long fd = -1; // SOCKET on Windows, fd elsewhere
};

} // namespace mcpp
