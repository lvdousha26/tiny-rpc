#include "client.h"

#include "wire/frame.h"
#include "wire/protocol.h"

#include <stdlib.h>
#include <string.h>

int rpc_client_connect(rpc_client_t *c, const char *addr, unsigned short port)
{
    if (c == NULL) return -1;
    c->fd = NET_BAD_SOCKET;
    c->next_id = 0;
    if (pthread_mutex_init(&c->lock, NULL) != 0) return -1;
    c->fd = net_connect(addr, port);
    if (c->fd == NET_BAD_SOCKET) {
        pthread_mutex_destroy(&c->lock);
        return -1;
    }
    return 0;
}

void rpc_client_close(rpc_client_t *c)
{
    if (c == NULL || c->fd == NET_BAD_SOCKET) return;
    net_close(c->fd);
    c->fd = NET_BAD_SOCKET;
    pthread_mutex_destroy(&c->lock);
}

void rpc_reply_free(rpc_reply_t *r)
{
    if (r == NULL) return;
    free(r->body);
    r->body = NULL;
    r->body_len = 0;
}

static int send_request(rpc_client_t *c, uint32_t method_id,
                        const unsigned char *body, uint32_t body_len,
                        uint32_t *id_out)
{
    rpc_message_t msg;
    rpc_message_init(&msg);
    msg.type = RPC_MSG_REQUEST;
    msg.request_id = ++c->next_id;
    msg.method_id = method_id;
    msg.body = (unsigned char *)body;   /* not owned, not freed */
    msg.body_len = body_len;
    *id_out = msg.request_id;
    return rpc_write_message(c->fd, &msg);
}

static int map_io_error(int rc)
{
    if (rc == RPC_IO_TIMEOUT) return RPC_CALL_TIMEOUT;
    if (rc == RPC_IO_BAD_MSG) return RPC_CALL_PROTOCOL;
    return RPC_CALL_IO;
}

int rpc_call(rpc_client_t *c, uint32_t method_id,
             const unsigned char *req, uint32_t req_len,
             unsigned char **resp, uint32_t *resp_len, int32_t *status,
             int timeout_ms)
{
    if (resp != NULL) *resp = NULL;
    if (resp_len != NULL) *resp_len = 0;
    if (status != NULL) *status = RPC_STATUS_INTERNAL;

    pthread_mutex_lock(&c->lock);
    uint32_t id = 0;
    int rc = send_request(c, method_id, req, req_len, &id);
    if (rc != RPC_IO_OK) {
        pthread_mutex_unlock(&c->lock);
        return RPC_CALL_IO;
    }

    rpc_message_t reply;
    rc = rpc_read_message(c->fd, &reply, timeout_ms);
    if (rc != RPC_IO_OK) {
        pthread_mutex_unlock(&c->lock);
        return map_io_error(rc);
    }
    if (reply.type != RPC_MSG_RESPONSE || reply.request_id != id) {
        rpc_message_free(&reply);
        pthread_mutex_unlock(&c->lock);
        return RPC_CALL_BAD_ID;
    }

    if (resp != NULL) *resp = reply.body;       /* transfer ownership */
    else free(reply.body);
    if (resp_len != NULL) *resp_len = reply.body_len;
    if (status != NULL) *status = reply.status;
    pthread_mutex_unlock(&c->lock);
    return RPC_CALL_OK;
}

int rpc_pipeline(rpc_client_t *c, const rpc_request_t *reqs, int n,
                 rpc_reply_t *replies, int timeout_ms)
{
    if (n <= 0) return RPC_CALL_OK;
    uint32_t *ids = (uint32_t *)calloc((size_t)n, sizeof *ids);
    unsigned char *seen = (unsigned char *)calloc((size_t)n, 1);
    if (ids == NULL || seen == NULL) { free(ids); free(seen); return RPC_CALL_IO; }

    pthread_mutex_lock(&c->lock);
    int result = RPC_CALL_OK;
    for (int i = 0; i < n; i++) {
        if (send_request(c, reqs[i].method_id, reqs[i].body,
                         reqs[i].body_len, &ids[i]) != RPC_IO_OK) {
            result = RPC_CALL_IO;
            goto done;
        }
    }

    for (int k = 0; k < n; k++) {
        rpc_message_t reply;
        int rc = rpc_read_message(c->fd, &reply, timeout_ms);
        if (rc != RPC_IO_OK) {
            result = map_io_error(rc);
            goto done;
        }
        if (reply.type != RPC_MSG_RESPONSE) {
            rpc_message_free(&reply);
            result = RPC_CALL_PROTOCOL;
            goto done;
        }
        int slot = -1;
        for (int i = 0; i < n; i++) {
            if (!seen[i] && ids[i] == reply.request_id) { slot = i; break; }
        }
        if (slot < 0) {
            rpc_message_free(&reply);
            result = RPC_CALL_BAD_ID;
            goto done;
        }
        seen[slot] = 1;
        replies[slot].status = reply.status;
        replies[slot].body = reply.body;      /* transfer ownership */
        replies[slot].body_len = reply.body_len;
    }

done:
    pthread_mutex_unlock(&c->lock);
    free(ids);
    free(seen);
    return result;
}
