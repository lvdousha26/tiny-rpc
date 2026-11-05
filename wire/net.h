#ifndef TINY_RPC_NET_H
#define TINY_RPC_NET_H

/* Borrowed from socket-lab. POSIX sockets are the real target; this shim only
   keeps the same sources buildable with MinGW-w64 on Windows. */

/* The Makefile sets this on the command line. Keep this as a fallback for
   manual gcc invocations, but on glibc a definition inside a header is too
   late: <features.h> has already decided which POSIX bits to expose. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
typedef SOCKET socket_t;
#  define NET_BAD_SOCKET INVALID_SOCKET
#  define NET_SHUT_BOTH SD_BOTH
#else
#  include <sys/types.h>
#  include <sys/socket.h>
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <arpa/inet.h>
#  include <netdb.h>
#  include <unistd.h>
#  include <errno.h>
#  include <fcntl.h>
typedef int socket_t;
#  define NET_BAD_SOCKET (-1)
#  define NET_SHUT_BOTH SHUT_RDWR
#endif

#include <stddef.h>

int net_init(void);
void net_cleanup(void);
int net_close(socket_t fd);
int net_shutdown(socket_t fd);
void net_sleep_ms(int ms);

int net_last_error(void);
int net_retryable(int err);
int net_is_intr(int err);
int net_is_wouldblock(int err);
void net_strerror(int err, char *buf, size_t len);

socket_t net_listen(const char *host, unsigned short port, int backlog,
                    unsigned short *bound_port);
socket_t net_connect(const char *host, unsigned short port);
int net_set_recv_timeout(socket_t fd, int ms);
int net_set_nodelay(socket_t fd);
int net_enable_reuseaddr(socket_t fd);

#endif
