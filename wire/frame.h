#ifndef TINY_RPC_FRAME_H
#define TINY_RPC_FRAME_H

#include "net.h"
#include "protocol.h"

enum {
    RPC_IO_OK = 0,
    RPC_IO_EOF = 1,
    RPC_IO_ERR = -1,
    RPC_IO_TIMEOUT = -2,
    RPC_IO_BAD_MSG = -3
};

/* Reads one complete message. A negative timeout_ms waits indefinitely for
   the header; a positive one also bounds the body read via SO_RCVTIMEO. */
int rpc_read_message(socket_t fd, rpc_message_t *out, int timeout_ms);

/* Header and body are copied into one buffer and sent with a single write
   loop, so a reply never gets split into a Nagle-delayed pair of segments. */
int rpc_write_message(socket_t fd, const rpc_message_t *m);

#endif
