#ifndef TINY_RPC_BUFFER_H
#define TINY_RPC_BUFFER_H

#include <stddef.h>
#include <stdint.h>

/* A byte-oriented codec. Integers are big-endian; str and bytes are a u32
   length followed by that many bytes. No alignment tricks, no protobuf. */

typedef struct {
    unsigned char *data;
    uint32_t len;   /* bytes read from / written to the wire */
} rpc_slice_t;

typedef struct {
    unsigned char *data;
    size_t len;
    size_t cap;
} rpc_buf_t;

typedef struct {
    const unsigned char *data;
    size_t len;
    size_t pos;
} rpc_reader_t;

void rpc_buf_init(rpc_buf_t *b);
void rpc_buf_free(rpc_buf_t *b);
void rpc_slice_free(rpc_slice_t *s);

int rpc_buf_put_i32(rpc_buf_t *b, int32_t v);
int rpc_buf_put_u32(rpc_buf_t *b, uint32_t v);
int rpc_buf_put_raw(rpc_buf_t *b, const void *p, uint32_t len);
int rpc_buf_put_str(rpc_buf_t *b, const char *s);
int rpc_buf_put_bytes(rpc_buf_t *b, const void *p, uint32_t len);

void rpc_reader_init(rpc_reader_t *r, const void *p, uint32_t len);
int rpc_get_i32(rpc_reader_t *r, int32_t *v);
int rpc_get_u32(rpc_reader_t *r, uint32_t *v);
int rpc_get_str(rpc_reader_t *r, char **out);        /* malloc'd, NUL terminated */
int rpc_get_bytes(rpc_reader_t *r, rpc_slice_t *out); /* malloc'd */
int rpc_reader_done(const rpc_reader_t *r);

#endif
