/* The server process. All business logic lives in four handler functions;
   the dispatcher and the wire format come from generated code. */

#include "gen/calculator.h"
#include "runtime/server.h"
#include "wire/net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *dup_string(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = (char *)malloc(n);
    if (p != NULL) memcpy(p, s, n);
    return p;
}

static int32_t h_add(int32_t a, int32_t b, int32_t *status)
{
    int64_t sum = (int64_t)a + b;
    if (sum < INT32_MIN || sum > INT32_MAX) {
        *status = RPC_STATUS_HANDLER_ERROR;
        return 0;
    }
    return (int32_t)sum;
}

static int32_t h_divide(int32_t a, int32_t b, int32_t *status)
{
    if (b == 0 || (a == INT32_MIN && b == -1)) {
        *status = RPC_STATUS_HANDLER_ERROR;
        return 0;
    }
    return a / b;
}

static char *h_echo(const char *text, int32_t *status)
{
    (void)status;
    return dup_string(text);
}

static rpc_slice_t h_reverse(rpc_slice_t data, int32_t *status)
{
    rpc_slice_t out = {NULL, 0};
    (void)status;
    if (data.len == 0) return out;
    out.data = (unsigned char *)malloc(data.len);
    if (out.data == NULL) return out;
    for (uint32_t i = 0; i < data.len; i++)
        out.data[i] = data.data[data.len - 1 - i];
    out.len = data.len;
    return out;
}

int main(int argc, char **argv)
{
    const char *addr = NULL;
    unsigned short port = 9000;
    int workers = 8;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-a") == 0 && i + 1 < argc) addr = argv[++i];
        else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc)
            port = (unsigned short)strtoul(argv[++i], NULL, 10);
        else if (strcmp(argv[i], "-w") == 0 && i + 1 < argc) workers = atoi(argv[++i]);
        else {
            fprintf(stderr, "usage: %s [-a addr] [-p port] [-w workers]\n", argv[0]);
            return 2;
        }
    }

    if (net_init() != 0) return 1;
    calculator_handlers_t handlers = {h_add, h_divide, h_echo, h_reverse};
    rpc_server_t *s = rpc_server_create(workers, 64, calculator_dispatch, &handlers);
    if (s == NULL) { fprintf(stderr, "cannot create server\n"); return 1; }
    if (rpc_server_bind(s, addr, port) != 0) {
        char msg[256];
        net_strerror(net_last_error(), msg, sizeof msg);
        fprintf(stderr, "bind: %s\n", msg);
        rpc_server_destroy(s);
        return 1;
    }

    printf("PORT=%u\n", (unsigned)rpc_server_bound_port(s));
    fflush(stdout);
    rpc_server_install_signals(s);
    rpc_server_serve(s);
    rpc_server_destroy(s);
    net_cleanup();
    return 0;
}
