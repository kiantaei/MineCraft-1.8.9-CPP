#include "socket.h"
#include "../core/log.h"

#if defined(_WIN32)
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #pragma comment(lib, "ws2_32.lib")
    using socket_t = SOCKET;
    #define MCPP_BAD_SOCKET INVALID_SOCKET
#else
    #include <arpa/inet.h>
    #include <errno.h>
    #include <fcntl.h>
    #include <netdb.h>
    #include <netinet/in.h>
    #include <netinet/tcp.h>
    #include <poll.h>
    #include <sys/socket.h>
    #include <sys/types.h>
    #include <unistd.h>
    using socket_t = int;
    #define MCPP_BAD_SOCKET (-1)
#endif

namespace mcpp {

namespace {
#if defined(_WIN32)
    void initWinsock() {
        static bool done = false;
        if (!done) {
            WSADATA wsa{};
            WSAStartup(MAKEWORD(2, 2), &wsa);
            done = true;
        }
    }
    int lastError() { return WSAGetLastError(); }
    void closeFd(long long fd) { ::closesocket(SOCKET(fd)); }
#else
    void initWinsock() {}
    [[maybe_unused]] int lastError() { return errno; }
    void closeFd(long long fd) { ::close(int(fd)); }
#endif
} // namespace

TcpSocket::~TcpSocket() { close(); }

bool TcpSocket::connect(const std::string& host, uint16_t port, int timeoutSec) {
    close();
    initWinsock();

    char portStr[16];
    std::snprintf(portStr, sizeof(portStr), "%u", unsigned(port));

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    addrinfo* result = nullptr;
    int rc = getaddrinfo(host.c_str(), portStr, &hints, &result);
    if (rc != 0 || !result) {
        LOG_ERROR("DNS resolution failed for %s: %d", host.c_str(), rc);
        return false;
    }

    for (addrinfo* ai = result; ai; ai = ai->ai_next) {
        socket_t s = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s == MCPP_BAD_SOCKET) continue;

        // non-blocking connect
#if defined(_WIN32)
        u_long mode = 1;
        ioctlsocket(s, FIONBIO, &mode);
#else
        int flags = fcntl(s, F_GETFL, 0);
        fcntl(s, F_SETFL, flags | O_NONBLOCK);
#endif
        rc = ::connect(s, ai->ai_addr, socklen_t(ai->ai_addrlen));
        bool connected = (rc == 0);
        if (!connected) {
            pollfd pfd{s, POLLOUT, 0};
#if defined(_WIN32)
            int pr = ::WSAPoll(&pfd, 1, timeoutSec * 1000);
#else
            int pr = ::poll(&pfd, 1, timeoutSec * 1000);
#endif
            if (pr > 0) {
                int err = 0;
                socklen_t len = sizeof(err);
                getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len);
                connected = (err == 0);
            }
        }
        if (!connected) {
            closeFd(s);
            continue;
        }

        // back to blocking
#if defined(_WIN32)
        u_long blocking = 0;
        ioctlsocket(s, FIONBIO, &blocking);
#else
        int flags2 = fcntl(s, F_GETFL, 0);
        fcntl(s, F_SETFL, flags2 & ~O_NONBLOCK);
#endif
        int nd = 1;
        setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nd), sizeof(nd));

        fd = static_cast<long long>(s);
        break;
    }
    freeaddrinfo(result);
    return fd != -1;
}

bool TcpSocket::sendAll(const uint8_t* data, size_t len) {
    if (fd < 0) return false;
    size_t sent = 0;
    while (sent < len) {
#if defined(_WIN32)
        int n = ::send(socket_t(fd), reinterpret_cast<const char*>(data + sent),
                       int(len - sent), 0);
#else
        ssize_t n = ::send(fd, data + sent, len - sent, MSG_NOSIGNAL);
#endif
        if (n <= 0) return false;
        sent += size_t(n);
    }
    return true;
}

int TcpSocket::recvSome(uint8_t* buf, size_t capBytes, int timeoutMs) {
    if (fd < 0) return -1;
    pollfd pfd{};
#if defined(_WIN32)
    pfd.fd = socket_t(fd);
    pfd.events = POLLIN;
    int pr = ::WSAPoll(&pfd, 1, timeoutMs);
#else
    pfd.fd = fd;
    pfd.events = POLLIN;
    int pr = ::poll(&pfd, 1, timeoutMs);
#endif
    if (pr == 0) return 0;
    if (pr < 0) return -1;
#if defined(_WIN32)
    int n = ::recv(socket_t(fd), reinterpret_cast<char*>(buf), int(capBytes), 0);
#else
    ssize_t n = ::recv(fd, buf, capBytes, 0);
#endif
    if (n <= 0) return -1;
    return int(n);
}

void TcpSocket::close() {
    if (fd >= 0) {
        closeFd(fd);
        fd = -1;
    }
}

void TcpSocket::setNoDelay(bool on) {
    if (fd < 0) return;
    int nd = on ? 1 : 0;
    socket_t s = socket_t(fd);
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nd), sizeof(nd));
}

} // namespace mcpp
