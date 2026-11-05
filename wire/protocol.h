#ifndef TINY_RPC_PROTOCOL_H
#define TINY_RPC_PROTOCOL_H

#include <stdint.h>

/* 16-byte fixed header, then body_len bytes of body.

    0..1  magic 'R' 'P'      4..7   request_id (u32 BE)
    2     version             8..11  method_id (request) / status (response)
    3     type               12..15 body_len (u32 BE)

   The length lives in the header, so no outer framing is needed. Big-endian
   everywhere, and every field is validated before the body is allocated. */

#define RPC_MAGIC0      0x52
#define RPC_MAGIC1      0x50
#define RPC_VERSION     1
#define RPC_HEADER_LEN  16
#define RPC_MAX_BODY    (4u << 20)

enum {
    RPC_MSG_REQUEST = 1,
    RPC_MSG_RESPONSE = 2
};

enum {
    RPC_STATUS_OK = 0,
    RPC_STATUS_UNKNOWN_METHOD = 1,
    RPC_STATUS_BAD_REQUEST = 2,
    RPC_STATUS_HANDLER_ERROR = 3,
    RPC_STATUS_INTERNAL = 4
};

typedef struct {
    uint8_t type;
    uint32_t request_id;
    uint32_t method_id;      /* request */
    int32_t status;          /* response */
    unsigned char *body;
    uint32_t body_len;
} rpc_message_t;

void rpc_message_init(rpc_message_t *m);
void rpc_message_free(rpc_message_t *m);

void rpc_header_encode(const rpc_message_t *m, unsigned char out[RPC_HEADER_LEN]);
/* Returns 0 on success. Fills type / request_id / method_id / status / body_len. */
int rpc_header_decode(const unsigned char in[RPC_HEADER_LEN], rpc_message_t *m);

#endif
