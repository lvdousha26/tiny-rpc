/* End-to-end self check. Exits non-zero on the first mismatch, so the shell
   scripts only have to look at the exit status. -n repeats the whole set. */

#include "gen/calculator.h"
#include "runtime/client.h"
#include "wire/net.h"
#include "wire/protocol.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond) do {                                                      \
    if (!(cond)) {                                                            \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
        failures++;                                                           \
    }                                                                         \
} while (0)

static int check_scalars(rpc_client_t *c)
{
    int32_t result = 0, status = 0;
    CHECK(calculator_add(c, 7, 35, &result, &status, 5000) == RPC_CALL_OK);
    CHECK(status == RPC_STATUS_OK && result == 42);

    CHECK(calculator_add(c, -100, 37, &result, &status, 5000) == RPC_CALL_OK);
    CHECK(status == RPC_STATUS_OK && result == -63);

    CHECK(calculator_divide(c, 84, 2, &result, &status, 5000) == RPC_CALL_OK);
    CHECK(status == RPC_STATUS_OK && result == 42);

    /* Remote errors arrive as a status, not as a transport failure. */
    CHECK(calculator_divide(c, 1, 0, &result, &status, 5000) == RPC_CALL_OK);
    CHECK(status == RPC_STATUS_HANDLER_ERROR);

    /* Unrepresentable i32 results must leave the caller's value untouched. */
    CHECK(calculator_add(c, INT32_MAX, 1, &result, &status, 5000) == RPC_CALL_OK);
    CHECK(status == RPC_STATUS_HANDLER_ERROR && result == 42);
    CHECK(calculator_add(c, INT32_MIN, -1, &result, &status, 5000) == RPC_CALL_OK);
    CHECK(status == RPC_STATUS_HANDLER_ERROR && result == 42);
    CHECK(calculator_divide(c, INT32_MIN, -1, &result, &status, 5000) == RPC_CALL_OK);
    CHECK(status == RPC_STATUS_HANDLER_ERROR && result == 42);

    CHECK(calculator_add(c, INT32_MAX - 1, 1, &result, &status, 5000) == RPC_CALL_OK);
    CHECK(status == RPC_STATUS_OK && result == INT32_MAX);
    CHECK(calculator_divide(c, INT32_MIN, 1, &result, &status, 5000) == RPC_CALL_OK);
    CHECK(status == RPC_STATUS_OK && result == INT32_MIN);
    return failures == 0 ? 0 : -1;
}

static int check_strings(rpc_client_t *c)
{
    const char *text = "hello rpc, 42";
    char *out = NULL;
    int32_t status = 0;
    CHECK(calculator_echo(c, text, &out, &status, 5000) == RPC_CALL_OK);
    CHECK(status == RPC_STATUS_OK);
    CHECK(out != NULL && strcmp(out, text) == 0);
    free(out);

    out = NULL;
    CHECK(calculator_echo(c, "", &out, &status, 5000) == RPC_CALL_OK);
    CHECK(status == RPC_STATUS_OK && out != NULL && out[0] == '\0');
    free(out);
    return failures == 0 ? 0 : -1;
}

static int check_bytes(rpc_client_t *c)
{
    const char *src = "abcde";
    rpc_slice_t in = {(unsigned char *)src, (uint32_t)strlen(src)};
    rpc_slice_t out = {NULL, 0};
    int32_t status = 0;
    CHECK(calculator_reverse(c, in, &out, &status, 5000) == RPC_CALL_OK);
    CHECK(status == RPC_STATUS_OK);
    CHECK(out.len == 5 && out.data != NULL && memcmp(out.data, "edcba", 5) == 0);
    rpc_slice_free(&out);

    /* 100 KB crosses many recv() calls and exercises body length handling. */
    uint32_t big = 100000;
    unsigned char *data = (unsigned char *)malloc(big);
    if (data == NULL) { CHECK(0); return -1; }
    for (uint32_t i = 0; i < big; i++) data[i] = (unsigned char)(i % 251);
    in.data = data;
    in.len = big;
    CHECK(calculator_reverse(c, in, &out, &status, 10000) == RPC_CALL_OK);
    CHECK(status == RPC_STATUS_OK && out.len == big);
    if (out.data != NULL && out.len == big) {
        int same = 1;
        for (uint32_t i = 0; i < big; i++) {
            if (out.data[i] != data[big - 1 - i]) { same = 0; break; }
        }
        CHECK(same);
    }
    rpc_slice_free(&out);
    free(data);
    return failures == 0 ? 0 : -1;
}

static int check_pipeline(rpc_client_t *c)
{
    enum { N = 6 };
    rpc_buf_t bufs[N];
    rpc_request_t reqs[N];
    rpc_reply_t replies[N];
    int32_t expected[N];
    memset(replies, 0, sizeof replies);

    for (int i = 0; i < N; i++) {
        rpc_buf_init(&bufs[i]);
        rpc_buf_put_i32(&bufs[i], i + 1);
        rpc_buf_put_i32(&bufs[i], 10);
        reqs[i].method_id = CALCULATOR_ADD_METHOD_ID;
        reqs[i].body = bufs[i].data;
        reqs[i].body_len = (uint32_t)bufs[i].len;
        expected[i] = i + 11;
    }

    int rc = rpc_pipeline(c, reqs, N, replies, 5000);
    CHECK(rc == RPC_CALL_OK);
    if (rc == RPC_CALL_OK) {
        for (int i = 0; i < N; i++) {
            CHECK(replies[i].status == RPC_STATUS_OK);
            rpc_reader_t r;
            rpc_reader_init(&r, replies[i].body, replies[i].body_len);
            int32_t v = 0;
            CHECK(rpc_get_i32(&r, &v) == 0);
            CHECK(v == expected[i]);
        }
    }
    for (int i = 0; i < N; i++) {
        rpc_reply_free(&replies[i]);
        rpc_buf_free(&bufs[i]);
    }
    return failures == 0 ? 0 : -1;
}

static int check_unknown_method(rpc_client_t *c)
{
    unsigned char *resp = NULL;
    uint32_t len = 0;
    int32_t status = 0;
    CHECK(rpc_call(c, 9999u, NULL, 0, &resp, &len, &status, 5000) == RPC_CALL_OK);
    CHECK(status == RPC_STATUS_UNKNOWN_METHOD);
    free(resp);
    return failures == 0 ? 0 : -1;
}

int main(int argc, char **argv)
{
    const char *addr = "127.0.0.1";
    unsigned short port = 9000;
    int repeat = 1;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-a") == 0 && i + 1 < argc) addr = argv[++i];
        else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc)
            port = (unsigned short)strtoul(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) repeat = atoi(argv[++i]);
        else {
            fprintf(stderr, "usage: %s [-a addr] [-p port] [-n repeat]\n", argv[0]);
            return 2;
        }
    }
    if (repeat < 1) repeat = 1;

    if (net_init() != 0) return 1;
    for (int i = 0; i < repeat && failures == 0; i++) {
        rpc_client_t c;
        if (rpc_client_connect(&c, addr, port) != 0) {
            fprintf(stderr, "connect failed\n");
            return 1;
        }
        check_scalars(&c);
        check_strings(&c);
        check_bytes(&c);
        check_pipeline(&c);
        check_unknown_method(&c);
        rpc_client_close(&c);
    }
    net_cleanup();

    if (failures != 0) {
        fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    printf("client ok: %d round(s)\n", repeat);
    return 0;
}
