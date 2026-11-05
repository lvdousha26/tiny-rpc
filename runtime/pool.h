#ifndef TINY_RPC_POOL_H
#define TINY_RPC_POOL_H

/* Fixed-size worker pool with a bounded queue. submit() is non-blocking: a
   full queue returns -1 so the accept loop can refuse the connection instead
   of stalling there. shutdown() drains queued work, then joins. */

typedef void (*rpc_task_fn)(void *arg);
typedef struct rpc_pool rpc_pool_t;

rpc_pool_t *rpc_pool_create(int workers, int queue_cap);
int rpc_pool_submit(rpc_pool_t *p, rpc_task_fn fn, void *arg);
void rpc_pool_shutdown(rpc_pool_t *p);

#endif
