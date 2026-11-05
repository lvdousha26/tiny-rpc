#include "pool.h"

#include <pthread.h>
#include <stdlib.h>

struct rpc_pool {
    pthread_t *threads;
    int nthreads;

    rpc_task_fn *fns;
    void **args;
    int cap, head, tail, count;

    pthread_mutex_t mu;
    pthread_cond_t not_empty;
    int stopping;
};

static void *worker(void *arg)
{
    rpc_pool_t *p = (rpc_pool_t *)arg;
    for (;;) {
        pthread_mutex_lock(&p->mu);
        while (p->count == 0 && !p->stopping)
            pthread_cond_wait(&p->not_empty, &p->mu);
        if (p->count == 0 && p->stopping) {
            pthread_mutex_unlock(&p->mu);
            break;
        }
        rpc_task_fn fn = p->fns[p->head];
        void *a = p->args[p->head];
        p->head = (p->head + 1) % p->cap;
        p->count--;
        pthread_mutex_unlock(&p->mu);
        fn(a);
    }
    return NULL;
}

rpc_pool_t *rpc_pool_create(int workers, int queue_cap)
{
    if (workers < 1) workers = 1;
    if (queue_cap < workers) queue_cap = workers;

    rpc_pool_t *p = (rpc_pool_t *)calloc(1, sizeof *p);
    if (p == NULL) return NULL;
    p->threads = (pthread_t *)calloc((size_t)workers, sizeof *p->threads);
    p->fns = (rpc_task_fn *)calloc((size_t)queue_cap, sizeof *p->fns);
    p->args = (void **)calloc((size_t)queue_cap, sizeof *p->args);
    if (p->threads == NULL || p->fns == NULL || p->args == NULL) {
        free(p->threads); free(p->fns); free(p->args); free(p);
        return NULL;
    }
    p->cap = queue_cap;
    if (pthread_mutex_init(&p->mu, NULL) != 0 ||
        pthread_cond_init(&p->not_empty, NULL) != 0) {
        free(p->threads); free(p->fns); free(p->args); free(p);
        return NULL;
    }
    for (int i = 0; i < workers; i++) {
        if (pthread_create(&p->threads[i], NULL, worker, p) != 0) {
            p->nthreads = i;
            rpc_pool_shutdown(p);
            return NULL;
        }
        p->nthreads = i + 1;
    }
    return p;
}

int rpc_pool_submit(rpc_pool_t *p, rpc_task_fn fn, void *arg)
{
    if (p == NULL || fn == NULL) return -1;
    pthread_mutex_lock(&p->mu);
    if (p->stopping || p->count == p->cap) {
        pthread_mutex_unlock(&p->mu);
        return -1;
    }
    p->fns[p->tail] = fn;
    p->args[p->tail] = arg;
    p->tail = (p->tail + 1) % p->cap;
    p->count++;
    pthread_cond_signal(&p->not_empty);
    pthread_mutex_unlock(&p->mu);
    return 0;
}

void rpc_pool_shutdown(rpc_pool_t *p)
{
    if (p == NULL) return;
    pthread_mutex_lock(&p->mu);
    p->stopping = 1;
    pthread_cond_broadcast(&p->not_empty);
    pthread_mutex_unlock(&p->mu);

    for (int i = 0; i < p->nthreads; i++) pthread_join(p->threads[i], NULL);
    pthread_cond_destroy(&p->not_empty);
    pthread_mutex_destroy(&p->mu);
    free(p->fns);
    free(p->args);
    free(p->threads);
    free(p);
}
