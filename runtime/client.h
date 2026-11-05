#ifndef TINY_RPC_CLIENT_H
#define TINY_RPC_CLIENT_H

#include "wire/buffer.h"
#include "wire/net.h"

#include <pthread.h>

typedef struct {
    socket_t fd;
    pthread_mutex_t lock;   /* one connection, one in-flight synchronous call */
    uint32_t next_id;
} rpc_client_t;

typedef struct {
    uint32_t method_id;
    const unsigned char *body;
    uint32_t body_len;
} rpc_request_t;

typedef struct {
    int32_t status;
    unsigned char *body;    /* caller owns it */
    uint32_t body_len;
} rpc_reply_t;

enum {
    RPC_CALL_OK = 0,
    RPC_CALL_IO = -1,
    RPC_CALL_TIMEOUT = -2,
    RPC_CALL_PROTOCOL = -3,
    RPC_CALL_BAD_ID = -4
};

int rpc_client_connect(rpc_client_t *c, const char *addr, unsigned short port);
void rpc_client_close(rpc_client_t *c);

/* On success *resp owns a malloc'd buffer (may be NULL for an empty reply). */
int rpc_call(rpc_client_t *c, uint32_t method_id,
             const unsigned char *req, uint32_t req_len,
             unsigned char **resp, uint32_t *resp_len, int32_t *status,
             int timeout_ms);

void rpc_reply_free(rpc_reply_t *r);

/* Send n requests before reading any reply, then match responses back to
   requests by request_id. This is where the id field earns its place. */
int rpc_pipeline(rpc_client_t *c, const rpc_request_t *reqs, int n,
                 rpc_reply_t *replies, int timeout_ms);

#endif
