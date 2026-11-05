/* Unit tests for the byte codec and the 16-byte header. No sockets needed. */

#include "wire/buffer.h"
#include "wire/protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond) do {                                                    \
    if (!(cond)) {                                                          \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
        failures++;                                                         \
    }                                                                       \
} while (0)

static void test_buffer(void)
{
    const unsigned char binary[] = {0x00, 0xff, 0x01, 0x7f, 0x00};
    rpc_buf_t b;
    rpc_buf_init(&b);
    CHECK(rpc_buf_put_i32(&b, -12345) == 0);
    CHECK(rpc_buf_put_u32(&b, 0xdeadbeefu) == 0);
    CHECK(rpc_buf_put_str(&b, "hello, rpc") == 0);
    CHECK(rpc_buf_put_bytes(&b, binary, sizeof binary) == 0);

    rpc_reader_t r;
    rpc_reader_init(&r, b.data, (uint32_t)b.len);
    int32_t i = 0;
    uint32_t u = 0;
    char *s = NULL;
    rpc_slice_t bytes = {NULL, 0};
    CHECK(rpc_get_i32(&r, &i) == 0 && i == -12345);
    CHECK(rpc_get_u32(&r, &u) == 0 && u == 0xdeadbeefu);
    CHECK(rpc_get_str(&r, &s) == 0 && s != NULL && strcmp(s, "hello, rpc") == 0);
    CHECK(rpc_get_bytes(&r, &bytes) == 0);
    CHECK(bytes.len == sizeof binary);
    CHECK(bytes.data != NULL && memcmp(bytes.data, binary, sizeof binary) == 0);
    CHECK(rpc_reader_done(&r));
    free(s);
    rpc_slice_free(&bytes);
    rpc_buf_free(&b);

    /* Empty values still round-trip and strings stay NUL terminated. */
    rpc_buf_init(&b);
    CHECK(rpc_buf_put_str(&b, "") == 0);
    CHECK(rpc_buf_put_bytes(&b, NULL, 0) == 0);
    rpc_reader_init(&r, b.data, (uint32_t)b.len);
    s = NULL;
    bytes.data = NULL; bytes.len = 0;
    CHECK(rpc_get_str(&r, &s) == 0 && s != NULL && s[0] == '\0');
    CHECK(rpc_get_bytes(&r, &bytes) == 0 && bytes.len == 0);
    free(s);
    rpc_slice_free(&bytes);
    rpc_buf_free(&b);
}

static void test_bad_lengths(void)
{
    const unsigned char huge[4] = {0xff, 0xff, 0xff, 0xff};
    rpc_slice_t out = {NULL, 0};
    rpc_reader_t r;
    rpc_reader_init(&r, huge, sizeof huge);
    CHECK(rpc_get_bytes(&r, &out) != 0);   /* length larger than the reader */

    char *s = NULL;
    rpc_reader_init(&r, huge, 3);
    CHECK(rpc_get_str(&r, &s) != 0);

    const unsigned char short_int[2] = {0x01, 0x02};
    int32_t v = 0;
    rpc_reader_init(&r, short_int, sizeof short_int);
    CHECK(rpc_get_i32(&r, &v) != 0);

    /* Declared length says 5 bytes but only 2 follow. */
    const unsigned char truncated[6] = {0, 0, 0, 5, 0xaa, 0xbb};
    rpc_reader_init(&r, truncated, sizeof truncated);
    CHECK(rpc_get_bytes(&r, &out) != 0);
    CHECK(out.data == NULL);
}

static void test_header(void)
{
    unsigned char h[RPC_HEADER_LEN];
    rpc_message_t m;
    rpc_message_init(&m);
    m.type = RPC_MSG_REQUEST;
    m.request_id = 0x01020304u;
    m.method_id = 0x11223344u;
    m.body_len = 7;
    rpc_header_encode(&m, h);

    CHECK(h[0] == RPC_MAGIC0 && h[1] == RPC_MAGIC1);
    CHECK(h[2] == RPC_VERSION && h[3] == RPC_MSG_REQUEST);
    CHECK(h[4] == 1 && h[5] == 2 && h[6] == 3 && h[7] == 4);
    CHECK(h[8] == 0x11 && h[9] == 0x22 && h[10] == 0x33 && h[11] == 0x44);
    CHECK(h[12] == 0 && h[13] == 0 && h[14] == 0 && h[15] == 7);

    rpc_message_t d;
    CHECK(rpc_header_decode(h, &d) == 0);
    CHECK(d.type == RPC_MSG_REQUEST && d.request_id == 0x01020304u);
    CHECK(d.method_id == 0x11223344u && d.body_len == 7);
    CHECK(d.status == RPC_STATUS_OK && d.body == NULL);

    rpc_message_init(&m);
    m.type = RPC_MSG_RESPONSE;
    m.request_id = 99;
    m.status = -3;
    m.body_len = 0;
    rpc_header_encode(&m, h);
    CHECK(rpc_header_decode(h, &d) == 0);
    CHECK(d.type == RPC_MSG_RESPONSE && d.status == -3);
    CHECK(d.request_id == 99 && d.method_id == 0 && d.body_len == 0);
}

static void test_reject(void)
{
    unsigned char h[RPC_HEADER_LEN];
    rpc_message_t m, d;
    rpc_message_init(&m);
    m.type = RPC_MSG_REQUEST;
    m.request_id = 1;
    m.method_id = 1;
    m.body_len = 8;
    rpc_header_encode(&m, h);

    unsigned char bad[RPC_HEADER_LEN];
    memcpy(bad, h, sizeof bad);
    bad[0] = 0;
    CHECK(rpc_header_decode(bad, &d) != 0);

    memcpy(bad, h, sizeof bad);
    bad[2] = 99;
    CHECK(rpc_header_decode(bad, &d) != 0);

    memcpy(bad, h, sizeof bad);
    bad[3] = 77;
    CHECK(rpc_header_decode(bad, &d) != 0);

    memcpy(bad, h, sizeof bad);
    bad[12] = 0xff;   /* body_len = 0xff000008, way past the cap */
    CHECK(rpc_header_decode(bad, &d) != 0);

    /* Exactly at the cap is still accepted. */
    memcpy(bad, h, sizeof bad);
    uint32_t cap = RPC_MAX_BODY;
    bad[12] = (unsigned char)(cap >> 24);
    bad[13] = (unsigned char)(cap >> 16);
    bad[14] = (unsigned char)(cap >> 8);
    bad[15] = (unsigned char)cap;
    CHECK(rpc_header_decode(bad, &d) == 0 && d.body_len == cap);
}

int main(void)
{
    test_buffer();
    test_bad_lengths();
    test_header();
    test_reject();
    if (failures != 0) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    puts("wire tests ok");
    return 0;
}
