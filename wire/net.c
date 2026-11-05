#include "net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  include <windows.h>
#else
#  include <signal.h>
#  include <sys/time.h>
#  include <time.h>
#endif

int net_init(void)
{
#ifdef _WIN32
    WSADATA data;
    return WSAStartup(MAKEWORD(2, 2), &data) == 0 ? 0 : -1;
#else
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = SIG_IGN;
    sigemptyset(&sa.sa_mask);
    return sigaction(SIGPIPE, &sa, NULL) == 0 ? 0 : -1;
#endif
}

void net_cleanup(void)
{
#ifdef _WIN32
    WSACleanup();
#endif
}

int net_close(socket_t fd)
{
#ifdef _WIN32
    return closesocket(fd) == 0 ? 0 : -1;
#else
    return close(fd) == 0 ? 0 : -1;
#endif
}

int net_shutdown(socket_t fd)
{
    return shutdown(fd, NET_SHUT_BOTH) == 0 ? 0 : -1;
}

void net_sleep_ms(int ms)
{
    if (ms <= 0) return;
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec ts;
    ts.tv_sec = (time_t)(ms / 1000);
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
#endif
}

int net_last_error(void)
{
#ifdef _WIN32
    return WSAGetLastError();
#else
    return errno;
#endif
}

int net_retryable(int err)
{
#ifdef _WIN32
    return err == WSAEINTR || err == WSAEWOULDBLOCK || err == WSAEINPROGRESS;
#else
    return err == EINTR || err == EAGAIN || err == EWOULDBLOCK;
#endif
}

int net_is_intr(int err)
{
#ifdef _WIN32
    return err == WSAEINTR;
#else
    return err == EINTR;
#endif
}

int net_is_wouldblock(int err)
{
#ifdef _WIN32
    return err == WSAEWOULDBLOCK;
#else
    return err == EAGAIN || err == EWOULDBLOCK;
#endif
}

void net_strerror(int err, char *buf, size_t len)
{
    if (len == 0) return;
    buf[0] = '\0';
#ifdef _WIN32
    DWORD n = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                             NULL, (DWORD)err, 0, buf, (DWORD)len, NULL);
    if (n == 0) snprintf(buf, len, "winsock error %d", err);
    else while (n > 0 && (buf[n - 1] == '\r' || buf[n - 1] == '\n')) buf[--n] = '\0';
#else
    snprintf(buf, len, "%s", strerror(err));
#endif
}

int net_enable_reuseaddr(socket_t fd)
{
    int on = 1;
    return setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&on, sizeof on) == 0 ? 0 : -1;
}

int net_set_nodelay(socket_t fd)
{
    int on = 1;
    return setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, (const char *)&on, sizeof on) == 0 ? 0 : -1;
}

int net_set_recv_timeout(socket_t fd, int ms)
{
#ifdef _WIN32
    DWORD value = (DWORD)ms;
    return setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char *)&value,
                      sizeof value) == 0 ? 0 : -1;
#else
    struct timeval tv;
    tv.tv_sec = ms / 1000;
    tv.tv_usec = (ms % 1000) * 1000;
    return setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) == 0 ? 0 : -1;
#endif
}

socket_t net_listen(const char *host, unsigned short port, int backlog,
                    unsigned short *bound_port)
{
    char service[16];
    struct addrinfo hints, *list = NULL, *it;
    socket_t fd = NET_BAD_SOCKET;

    snprintf(service, sizeof service, "%u", (unsigned)port);
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    if (getaddrinfo(host, service, &hints, &list) != 0) return NET_BAD_SOCKET;

    for (it = list; it != NULL; it = it->ai_next) {
        fd = socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd == NET_BAD_SOCKET) continue;
        net_enable_reuseaddr(fd);
        if (bind(fd, it->ai_addr, (socklen_t)it->ai_addrlen) == 0 &&
            listen(fd, backlog) == 0) break;
        net_close(fd);
        fd = NET_BAD_SOCKET;
    }
    if (fd != NET_BAD_SOCKET && bound_port != NULL) {
        struct sockaddr_in addr;
        socklen_t addrlen = sizeof addr;
        *bound_port = port;
        if (getsockname(fd, (struct sockaddr *)&addr, &addrlen) == 0)
            *bound_port = ntohs(addr.sin_port);
    }
    freeaddrinfo(list);
    return fd;
}

socket_t net_connect(const char *host, unsigned short port)
{
    char service[16];
    struct addrinfo hints, *list = NULL, *it;
    socket_t fd = NET_BAD_SOCKET;

    snprintf(service, sizeof service, "%u", (unsigned)port);
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host ? host : "127.0.0.1", service, &hints, &list) != 0)
        return NET_BAD_SOCKET;

    for (it = list; it != NULL; it = it->ai_next) {
        fd = socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd == NET_BAD_SOCKET) continue;
        net_set_nodelay(fd);
        if (connect(fd, it->ai_addr, (socklen_t)it->ai_addrlen) == 0) break;
        net_close(fd);
        fd = NET_BAD_SOCKET;
    }
    freeaddrinfo(list);
    return fd;
}
