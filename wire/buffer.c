#include "buffer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BUF_MAX (16u << 20)

static int reserve(rpc_buf_t *b, size_t extra)
{
    if (extra > BUF_MAX || b->len > BUF_MAX - extra) return -1;
    size_t need = b->len + extra;
    if (need <= b->cap) return 0;
    size_t cap = b->cap ? b->cap : 64;
    while (cap < need) cap *= 2;
    unsigned char *p = (unsigned char *)realloc(b->data, cap);
    if (p == NULL) return -1;
    b->data = p;
    b->cap = cap;
    return 0;
}

void rpc_buf_init(rpc_buf_t *b)
{
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
}

void rpc_buf_free(rpc_buf_t *b)
{
    free(b->data);
    rpc_buf_init(b);
}

void rpc_slice_free(rpc_slice_t *s)
{
    free(s->data);
    s->data = NULL;
    s->len = 0;
}

int rpc_buf_put_u32(rpc_buf_t *b, uint32_t v)
{
    if (reserve(b, 4) != 0) return -1;
    b->data[b->len++] = (unsigned char)(v >> 24);
    b->data[b->len++] = (unsigned char)(v >> 16);
    b->data[b->len++] = (unsigned char)(v >> 8);
    b->data[b->len++] = (unsigned char)v;
    return 0;
}

int rpc_buf_put_i32(rpc_buf_t *b, int32_t v)
{
    return rpc_buf_put_u32(b, (uint32_t)v);
}

int rpc_buf_put_raw(rpc_buf_t *b, const void *p, uint32_t len)
{
    if (len == 0) return 0;
    if (p == NULL || reserve(b, len) != 0) return -1;
    memcpy(b->data + b->len, p, len);
    b->len += len;
    return 0;
}

int rpc_buf_put_bytes(rpc_buf_t *b, const void *p, uint32_t len)
{
    if (rpc_buf_put_u32(b, len) != 0) return -1;
    return rpc_buf_put_raw(b, p, len);
}

int rpc_buf_put_str(rpc_buf_t *b, const char *s)
{
    size_t n = s ? strlen(s) : 0;
    if (n > UINT32_MAX) return -1;
    return rpc_buf_put_bytes(b, s, (uint32_t)n);
}

void rpc_reader_init(rpc_reader_t *r, const void *p, uint32_t len)
{
    r->data = (const unsigned char *)p;
    r->len = len;
    r->pos = 0;
}

int rpc_reader_done(const rpc_reader_t *r)
{
    return r->pos == r->len;
}

int rpc_get_u32(rpc_reader_t *r, uint32_t *v)
{
    if (r->len - r->pos < 4) return -1;   /* pos <= len is invariant */
    const unsigned char *p = r->data + r->pos;
    *v = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
         ((uint32_t)p[2] << 8) | (uint32_t)p[3];
    r->pos += 4;
    return 0;
}

int rpc_get_i32(rpc_reader_t *r, int32_t *v)
{
    uint32_t u = 0;
    if (rpc_get_u32(r, &u) != 0) return -1;
    *v = (int32_t)u;
    return 0;
}

/* Both getters below bound the length by what is left in the reader before
   allocating. A forged 4-byte length must never turn into a huge malloc. */
static int take_bytes(rpc_reader_t *r, unsigned char **out, uint32_t *len)
{
    uint32_t n = 0;
    if (rpc_get_u32(r, &n) != 0) return -1;
    if (n > r->len - r->pos) return -1;
    unsigned char *p = NULL;
    if (n > 0) {
        p = (unsigned char *)malloc(n);
        if (p == NULL) return -1;
        memcpy(p, r->data + r->pos, n);
    }
    r->pos += n;
    *out = p;
    *len = n;
    return 0;
}

int rpc_get_bytes(rpc_reader_t *r, rpc_slice_t *out)
{
    uint32_t n = 0;
    unsigned char *p = NULL;
    if (take_bytes(r, &p, &n) != 0) return -1;
    out->data = p;
    out->len = n;
    return 0;
}

int rpc_get_str(rpc_reader_t *r, char **out)
{
    uint32_t n = 0;
    unsigned char *p = NULL;
    if (take_bytes(r, &p, &n) != 0) return -1;
    /* Strings are length-prefixed on the wire but NUL terminated in C. */
    char *s = (char *)realloc(p, (size_t)n + 1);
    if (s == NULL) { free(p); return -1; }
    s[n] = '\0';
    *out = s;
    return 0;
}
