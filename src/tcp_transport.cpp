#include <Arduino.h>
#include "tcp_transport.h"
#include <lwip/sockets.h>
#include <lwip/netdb.h>
#include <fcntl.h>
#include <errno.h>
#include <unistd.h>
#include <string.h>

TcpTransport::TcpTransport(int listenPort) : listenPort_(listenPort) {}

TcpTransport::~TcpTransport() {
    close();
    closeListen();
}


bool TcpTransport::begin() {
    listenSock_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSock_ < 0) return false;

    int yes = 1;
    setsockopt(listenSock_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    struct sockaddr_in addr{};
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons(listenPort_);

    if (bind(listenSock_, (struct sockaddr*)&addr, sizeof(addr)) != 0) {
        closeListen();
        return false;
    }
    if (listen(listenSock_, 1) != 0) {
        closeListen();
        return false;
    }

    // Non-blocking so waitClient() can poll without blocking forever.
    int fl = fcntl(listenSock_, F_GETFL, 0);
    fcntl(listenSock_, F_SETFL, fl | O_NONBLOCK);
    return true;
}

bool TcpTransport::waitClient(unsigned long timeoutMs) {
    if (listenSock_ < 0) return false;

    unsigned long start = millis();
    while (true) {
        fd_set rfds;
        struct timeval tv{0, 100000};      // 100 ms poll slice
        FD_ZERO(&rfds);
        FD_SET(listenSock_, &rfds);

        int r = select(listenSock_ + 1, &rfds, nullptr, nullptr, &tv);
        if (r > 0) {
            struct sockaddr_storage remote;
            socklen_t rlen = sizeof(remote);
            int s = accept(listenSock_, (struct sockaddr*)&remote, &rlen);
            if (s >= 0) {
                int flag = 1;
                setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
                sock_ = s;
                return true;
            }
            // accept failed — retry unless timeout expired
        }
        if (timeoutMs > 0 && millis() - start >= timeoutMs) return false;
    }
}

void TcpTransport::close() {
    if (sock_ >= 0) {
        closesocket(sock_);
        sock_ = -1;
    }
}

void TcpTransport::closeListen() {
    if (listenSock_ >= 0) {
        closesocket(listenSock_);
        listenSock_ = -1;
    }
}

// ---------- Internal helpers ----------

bool TcpTransport::waitReadable(unsigned long timeoutMs) {
    if (sock_ < 0) return false;
    fd_set rfds;
    struct timeval tv;
    tv.tv_sec  = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    FD_ZERO(&rfds);
    FD_SET(sock_, &rfds);
    int r = select(sock_ + 1, &rfds, nullptr, nullptr, &tv);
    return r > 0;
}

bool TcpTransport::waitWritable(unsigned long timeoutMs) {
    if (sock_ < 0) return false;
    fd_set wfds;
    struct timeval tv;
    tv.tv_sec  = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    FD_ZERO(&wfds);
    FD_SET(sock_, &wfds);
    int r = select(sock_ + 1, nullptr, &wfds, nullptr, &tv);
    return r > 0;
}


bool TcpTransport::tryAccept() {
    if (sock_ >= 0) return false;            // already have a client
    if (listenSock_ < 0) return false;

    struct sockaddr_storage remote;
    socklen_t rlen = sizeof(remote);
    int s = accept(listenSock_, (struct sockaddr*)&remote, &rlen);
    if (s < 0) return false;                 // EAGAIN — no client yet
    Serial.println("client accepted");


    int flag = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
    int fl = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, fl | O_NONBLOCK);
    sock_ = s;
    return true;
}

int TcpTransport::readByte(uint8_t& b) {
    // 1. If no client — try to accept one (non-blocking).
    if (sock_ < 0) {
        tryAccept();
        return 0;                            // no data yet
    }

    // 2. Client exists — poll for a byte.
    fd_set rfds;
    struct timeval tv{0, 0};
    FD_ZERO(&rfds);
    FD_SET(sock_, &rfds);
    int r = select(sock_ + 1, &rfds, nullptr, nullptr, &tv);
    if (r == 0) return 0;
    if (r < 0) return (errno == EINTR) ? 0 : -1;

    int got = recv(sock_, &b, 1, 0);
    if (got == 1) return 1;
    if (got == 0) { close(); return -1; }    // peer closed
    if (errno == EINTR || errno == EAGAIN) return 0;
    return -1;
}


int TcpTransport::read(uint8_t* buf, size_t size, unsigned long timeoutMs) {
     if (sock_ < 0) {
        tryAccept();
        return 0;                            // no data yet
    }
    return recv(sock_, buf, size, 0);
    //return doRead(buf, size, timeoutMs);
}

int TcpTransport::write(const uint8_t* buf, size_t size, unsigned long timeoutMs) {
    return doWrite(buf, size, timeoutMs);
}

int TcpTransport::doRead(uint8_t* buf, size_t size, unsigned long timeoutMs) {
    if (sock_ < 0) return -1;
    size_t n = 0;
    unsigned long lastProgress = millis();
    while (n < size) {
        unsigned long elapsed = millis() - lastProgress;
        if (elapsed >= timeoutMs) return (n > 0) ? (int)n : 0;
        if (!waitReadable(timeoutMs - elapsed)) {
            if (millis() - lastProgress >= timeoutMs)
                return (n > 0) ? (int)n : 0;
            continue;
        }
        int got = recv(sock_, buf + n, size - n, 0);
        if (got == 0) return -1;
        if (got < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
            return -1;
        }
        n += got;
        lastProgress = millis();
    }
    return (int)n;
}

int TcpTransport::doWrite(const uint8_t* buf, size_t size, unsigned long timeoutMs) {
    if (sock_ < 0) return -1;
    size_t n = 0;
    unsigned long lastProgress = millis();
    while (n < size) {
        unsigned long elapsed = millis() - lastProgress;
        if (elapsed >= timeoutMs) return (n > 0) ? (int)n : 0;
        if (!waitWritable(timeoutMs - elapsed)) {
            if (millis() - lastProgress >= timeoutMs)
                return (n > 0) ? (int)n : 0;
            continue;
        }
        int sent = send(sock_, buf + n, size - n, 0);
        if (sent <= 0) {
            if (sent < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
                continue;
            return -1;
        }
        n += sent;
        lastProgress = millis();
    }
    return (int)n;
}