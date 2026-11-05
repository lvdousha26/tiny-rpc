#include "frame.h"

#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#  include <sys/select.h>
#  include <sys/time.h>
#endif

static int send_all(socket_t fd, const void *buf, size_t len)
{
    const unsigned char *p = (const unsigned char *)buf;
    while (len > 0) {
        size_t chunk = len > (1u << 20) ? (1u << 20) : len;
        int n = send(fd, (const char *)p, (int)chunk, 0);
        if (n > 0) { p += n; len -= (size_t)n; continue; }
        if (n == 0) return -1;
        if (net_is_intr(net_last_error())) continue;
        return -1;
    }
    return 0;
}

/* 0 = some bytes or a retryable empty read, 1 = EOF, -1 = error. */
static int recv_some(socket_t fd, void *buf, size_t len, size_t *got)
{
    *got = 0;
    if (len == 0) return 0;
    size_t chunk = len > (1u << 20) ? (1u << 20) : len;
    int n = recv(fd, (char *)buf, (int)chunk, 0);
    if (n > 0) { *got = (size_t)n; return 0; }
    if (n == 0) return 1;
    if (net_retryable(net_last_error())) return 0;
    return -1;
}

/* 0 = full, 1 = EOF, -1 = error, -2 = timed out. */
static int recv_all(socket_t fd, void *buf, size_t len)
{
    unsigned char *p = (unsigned char *)buf;
    while (len > 0) {
        size_t got = 0;
        int rc = recv_some(fd, p, len, &got);
        if (rc < 0) return -1;
        if (rc > 0) return 1;
        if (got == 0) {
            int err = net_last_error();
            if (net_is_intr(err)) continue;
            if (net_is_wouldblock(err)) return -2;
            return -1;
        }
        p += got;
        len -= got;
    }
    return 0;
}

static int io_to_rpc(int rc, int eof_value)
{
    if (rc == 0) return RPC_IO_OK;
    if (rc == -2) return RPC_IO_TIMEOUT;
    if (rc == 1) return eof_value;
    return RPC_IO_ERR;
}

int rpc_read_message(socket_t fd, rpc_message_t *out, int timeout_ms)
{
    rpc_message_init(out);
    fd_set rfds;
    struct timeval tv;
    struct timeval *wait = NULL;
    if (timeout_ms >= 0) {
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;
        wait = &tv;
    }

    FD_ZERO(&rfds);
    FD_SET(fd, &rfds);
    int ready = select((int)(fd + 1), &rfds, NULL, NULL, wait);
    if (ready == 0) return RPC_IO_TIMEOUT;
    if (ready < 0)
        return net_retryable(net_last_error()) ? RPC_IO_TIMEOUT : RPC_IO_ERR;

    if (timeout_ms > 0) net_set_recv_timeout(fd, timeout_ms);

    unsigned char header[RPC_HEADER_LEN];
    int rc = recv_all(fd, header, sizeof header);
    if (rc != 0) {
        if (timeout_ms > 0) net_set_recv_timeout(fd, 0);
        return io_to_rpc(rc, RPC_IO_EOF);
    }
    if (rpc_header_decode(header, out) != 0) {
        if (timeout_ms > 0) net_set_recv_timeout(fd, 0);
        return RPC_IO_BAD_MSG;
    }

    if (out->body_len > 0) {
        out->body = (unsigned char *)malloc(out->body_len);
        if (out->body == NULL) {
            if (timeout_ms > 0) net_set_recv_timeout(fd, 0);
            return RPC_IO_ERR;
        }
        rc = recv_all(fd, out->body, out->body_len);
        if (rc != 0) {
            rpc_message_free(out);
            if (timeout_ms > 0) net_set_recv_timeout(fd, 0);
            /* EOF halfway through a body is a truncated message, not a clean close. */
            return io_to_rpc(rc, RPC_IO_ERR);
        }
    }

    if (timeout_ms > 0) net_set_recv_timeout(fd, 0);
    return RPC_IO_OK;
}

int rpc_write_message(socket_t fd, const rpc_message_t *m)
{
    if (m->body_len > RPC_MAX_BODY) return RPC_IO_ERR;
    size_t total = RPC_HEADER_LEN + m->body_len;
    unsigned char *packet = (unsigned char *)malloc(total);
    if (packet == NULL) return RPC_IO_ERR;

    rpc_header_encode(m, packet);
    if (m->body_len > 0) memcpy(packet + RPC_HEADER_LEN, m->body, m->body_len);
    int rc = send_all(fd, packet, total);
    free(packet);
    return rc == 0 ? RPC_IO_OK : RPC_IO_ERR;
}
