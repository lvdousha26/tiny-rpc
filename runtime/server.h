#ifndef TINY_RPC_SERVER_H
#define TINY_RPC_SERVER_H

#include "wire/buffer.h"

typedef struct rpc_server rpc_server_t;

/* Generated dispatchers implement this: decode arguments from `in`, call the
   user's handler, encode the result into `out`. Return 0 on success. */
typedef int (*rpc_dispatch_fn)(uint32_t method_id, rpc_reader_t *in,
                               rpc_buf_t *out, void *ctx, int32_t *status);

rpc_server_t *rpc_server_create(int workers, int queue_cap,
                                rpc_dispatch_fn dispatch, void *ctx);

/* Split so a caller can print the port chosen by -p 0 before blocking. */
int rpc_server_bind(rpc_server_t *s, const char *addr, unsigned short port);
unsigned short rpc_server_bound_port(const rpc_server_t *s);
int rpc_server_serve(rpc_server_t *s);           /* blocking */
int rpc_server_run(rpc_server_t *s, const char *addr, unsigned short port);

void rpc_server_request_stop(rpc_server_t *s);
void rpc_server_install_signals(rpc_server_t *s);
void rpc_server_destroy(rpc_server_t *s);

#endif
