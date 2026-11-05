#include "server.h"
#include "pool.h"

#include "wire/frame.h"
#include "wire/net.h"
#include "wire/protocol.h"

#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#  include <sys/select.h>
#  include <sys/time.h>
#endif

struct conn {
    socket_t fd;
    rpc_server_t *s;
    struct conn *next;
};

struct rpc_server {
    socket_t lfd;
    unsigned short port;
    rpc_pool_t *pool;
    rpc_dispatch_fn dispatch;
    void *ctx;
    volatile sig_atomic_t stopping;
    pthread_mutex_t conns_lock;
    struct conn *conns;
};

static rpc_server_t *g_server = NULL;

static void on_signal(int signo)
{
    (void)signo;
    /* Only touch a sig_atomic_t here; the cleanup happens on the main thread
       after rpc_server_serve() returns. */
    if (g_server != NULL) rpc_server_request_stop(g_server);
}

static void unregister_conn(rpc_server_t *s, struct conn *c)
{
    pthread_mutex_lock(&s->conns_lock);
    struct conn **pp = &s->conns;
    while (*pp != NULL && *pp != c) pp = &(*pp)->next;
    if (*pp != NULL) *pp = c->next;
    pthread_mutex_unlock(&s->conns_lock);
}

/* One pool task owns one connection for its whole lifetime. Requests on the
   same connection are therefore handled in order; concurrency comes from the
   pool across connections. A per-connection write lock is unnecessary because
   exactly one worker ever writes to this fd. */
static void serve_connection(void *arg)
{
    struct conn *c = (struct conn *)arg;
    rpc_server_t *s = c->s;

    net_set_nodelay(c->fd);

    /* The deadline bounds both the header wait and the body read, so an idle
       or half-open connection cannot occupy a worker indefinitely. */
    for (;;) {
        rpc_message_t req, resp;
        int rc = rpc_read_message(c->fd, &req, 30000);
        if (rc != RPC_IO_OK) break;
        if (req.type != RPC_MSG_REQUEST) {
            rpc_message_free(&req);
            break;
        }

        rpc_message_init(&resp);
        resp.type = RPC_MSG_RESPONSE;
        resp.request_id = req.request_id;

        rpc_buf_t out;
        rpc_buf_init(&out);
        rpc_reader_t in;
        rpc_reader_init(&in, req.body, req.body_len);

        int32_t status = RPC_STATUS_OK;
        if (s->dispatch(req.method_id, &in, &out, s->ctx, &status) != 0 &&
            status == RPC_STATUS_OK)
            status = RPC_STATUS_INTERNAL;

        resp.status = status;
        resp.body = out.data;
        resp.body_len = (uint32_t)out.len;

        int wrote = rpc_write_message(c->fd, &resp);
        /* resp.body aliases out.data; free it exactly once. */
        free(out.data);
        rpc_message_free(&req);
        if (wrote != RPC_IO_OK) break;
    }

    unregister_conn(s, c);
    net_close(c->fd);
    free(c);
}

rpc_server_t *rpc_server_create(int workers, int queue_cap,
                                rpc_dispatch_fn dispatch, void *ctx)
{
    if (dispatch == NULL) return NULL;
    rpc_server_t *s = (rpc_server_t *)calloc(1, sizeof *s);
    if (s == NULL) return NULL;
    s->lfd = NET_BAD_SOCKET;
    s->pool = rpc_pool_create(workers, queue_cap);
    if (s->pool == NULL) { free(s); return NULL; }
    if (pthread_mutex_init(&s->conns_lock, NULL) != 0) {
        rpc_pool_shutdown(s->pool);
        free(s);
        return NULL;
    }
    s->dispatch = dispatch;
    s->ctx = ctx;
    return s;
}

int rpc_server_bind(rpc_server_t *s, const char *addr, unsigned short port)
{
    unsigned short bound = port;
    s->lfd = net_listen(addr, port, 64, &bound);
    if (s->lfd == NET_BAD_SOCKET) return -1;
    s->port = bound;
    return 0;
}

unsigned short rpc_server_bound_port(const rpc_server_t *s)
{
    return s->port;
}

int rpc_server_serve(rpc_server_t *s)
{
    if (s->lfd == NET_BAD_SOCKET) return -1;

    while (!s->stopping) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(s->lfd, &rfds);
        /* A periodic timeout lets a signal-induced stop take effect without
           having to interrupt accept() from the handler. */
        struct timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 200000;
        int ready = select((int)(s->lfd + 1), &rfds, NULL, NULL, &tv);
        if (ready == 0) continue;
        if (ready < 0) {
            if (net_is_intr(net_last_error())) continue;
            break;
        }

        socket_t cfd = accept(s->lfd, NULL, NULL);
        if (cfd == NET_BAD_SOCKET) continue;

        struct conn *c = (struct conn *)malloc(sizeof *c);
        if (c == NULL) { net_close(cfd); continue; }
        c->fd = cfd;
        c->s = s;
        pthread_mutex_lock(&s->conns_lock);
        c->next = s->conns;
        s->conns = c;
        pthread_mutex_unlock(&s->conns_lock);

        if (rpc_pool_submit(s->pool, serve_connection, c) != 0) {
            unregister_conn(s, c);
            net_close(cfd);
            free(c);
        }
    }
    return 0;
}

int rpc_server_run(rpc_server_t *s, const char *addr, unsigned short port)
{
    if (rpc_server_bind(s, addr, port) != 0) return -1;
    return rpc_server_serve(s);
}

void rpc_server_request_stop(rpc_server_t *s)
{
    if (s != NULL) s->stopping = 1;
}

void rpc_server_install_signals(rpc_server_t *s)
{
    g_server = s;
#ifndef _WIN32
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
#else
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
#endif
}

void rpc_server_destroy(rpc_server_t *s)
{
    if (s == NULL) return;
    s->stopping = 1;

    /* Wake every worker blocked in recv() so the pool can drain and join. */
    pthread_mutex_lock(&s->conns_lock);
    for (struct conn *c = s->conns; c != NULL; c = c->next) net_shutdown(c->fd);
    pthread_mutex_unlock(&s->conns_lock);

    if (s->lfd != NET_BAD_SOCKET) net_close(s->lfd);
    rpc_pool_shutdown(s->pool);
    pthread_mutex_destroy(&s->conns_lock);
    if (g_server == s) g_server = NULL;
    free(s);
}
