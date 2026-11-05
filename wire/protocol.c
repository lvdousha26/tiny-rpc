#include "protocol.h"

#include <stdlib.h>
#include <string.h>

void rpc_message_init(rpc_message_t *m)
{
    memset(m, 0, sizeof *m);
    m->type = RPC_MSG_REQUEST;
}

void rpc_message_free(rpc_message_t *m)
{
    free(m->body);
    m->body = NULL;
    m->body_len = 0;
}

static void put_u32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static uint32_t get_u32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

void rpc_header_encode(const rpc_message_t *m, unsigned char out[RPC_HEADER_LEN])
{
    out[0] = RPC_MAGIC0;
    out[1] = RPC_MAGIC1;
    out[2] = RPC_VERSION;
    out[3] = m->type;
    put_u32(out + 4, m->request_id);
    put_u32(out + 8, m->type == RPC_MSG_REQUEST
                         ? m->method_id : (uint32_t)m->status);
    put_u32(out + 12, m->body_len);
}

int rpc_header_decode(const unsigned char in[RPC_HEADER_LEN], rpc_message_t *m)
{
    if (in[0] != RPC_MAGIC0 || in[1] != RPC_MAGIC1) return -1;
    if (in[2] != RPC_VERSION) return -1;
    if (in[3] != RPC_MSG_REQUEST && in[3] != RPC_MSG_RESPONSE) return -1;
    uint32_t len = get_u32(in + 12);
    if (len > RPC_MAX_BODY) return -1;

    m->type = in[3];
    m->request_id = get_u32(in + 4);
    if (m->type == RPC_MSG_REQUEST) {
        m->method_id = get_u32(in + 8);
        m->status = RPC_STATUS_OK;
    } else {
        m->method_id = 0;
        m->status = (int32_t)get_u32(in + 8);
    }
    m->body_len = len;
    m->body = NULL;
    return 0;
}
