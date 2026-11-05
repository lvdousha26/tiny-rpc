# tiny-rpc

A small RPC framework in C, built to see what actually sits between `send()`
and a function call: a wire format, an argument codec, a dispatcher, a thread
pool, and client stubs generated from an IDL.

The socket layer in `wire/net.*` is the platform shim from my socket-lab repo.
Everything above it lives here.

```
make          # builds bin/calculator_server, bin/calculator_client, bin/test_wire
make check    # wire unit tests, end-to-end self check, 8 concurrent clients
make gen      # regenerate gen/ after editing idl/calculator.rpc
```

Linux, macOS or WSL; a C11 compiler and pthreads. The same sources build with
MinGW-w64 through `wire/net.h`. Only `make gen` needs Python 3 — generated
files are checked in, so building does not.

## Run it

```
./bin/calculator_server -p 9000       # terminal 1; -p 0 prints PORT=<n>
./bin/calculator_client -p 9000       # terminal 2
```

`calculator_client` runs a full self check: arithmetic, a remote error, strings
and empty strings, a 100 KB binary payload, a six-request pipeline, and an
unknown method. It exits non-zero on the first mismatch, which is what the test
scripts rely on.

## Wire format

Each message is a 16-byte header followed by `body_len` bytes of body:

| offset | field |
| --- | --- |
| 0-1 | magic `R` `P` |
| 2 | version, currently 1 |
| 3 | type: 1 = request, 2 = response |
| 4-7 | request_id, u32 big-endian |
| 8-11 | method_id (request) or status (response), u32 big-endian |
| 12-15 | body_len, u32 big-endian |

Arguments are encoded in IDL order: `i32`/`u32` as four fixed bytes, `str` and
`bytes` as a u32 length followed by raw bytes. No schema is sent on the wire,
so both ends have to agree on the IDL.

`rpc_read_message()` reads the fixed header first, checks magic, version, type
and the length against `RPC_MAX_BODY` (4 MiB), and only then allocates the body.
A length that came from the network should never go straight into `malloc`.
Writes go the other way: header and body are copied into one buffer and sent
with a single write loop, otherwise Nagle plus delayed ACK can add ~40 ms to
small replies. Every connection also sets `TCP_NODELAY`. Short reads and short
writes are handled by the loops in `wire/frame.c`.

## Server

An accept loop (`select` with a 200 ms tick) feeds a bounded task queue worked
by N threads. One worker owns a connection for its whole lifetime: read a
request, dispatch it, write the reply, repeat until the peer closes or a 30 s
read deadline expires.

- When the queue is full, `rpc_pool_submit()` returns -1 and the new connection
  is closed. That is deliberate backpressure; a blocking submit would stall the
  accept loop and make a signal-driven stop hang.
- Exactly one worker ever writes to a given fd, so no per-connection write lock
  is needed.
- The signal handler only sets a `sig_atomic_t`. Cleanup happens on the main
  thread after `rpc_server_serve()` returns: shutdown every live connection so
  blocked reads wake up, drain the queue, join the workers.

Two limits worth naming. Requests on one connection are handled in order;
concurrency comes from the pool across connections. So `request_id` is used for
pipeline matching and for detecting a crossed reply, and the protocol leaves
room for out-of-order responses, but the runtime does not produce them yet.
And because a worker is tied to a connection, a large number of idle long-lived
connections will exhaust the pool — the 30 s deadline is a stopgap, not an
event loop.

## IDL and generated code

`idl/calculator.rpc`:

```
service Calculator {
    i32 add(i32 a, i32 b);
    i32 divide(i32 a, i32 b);
    str echo(str text);
    bytes reverse(bytes data);
}
```

Types are `i32`, `u32`, `str`, `bytes`; method ids follow declaration order.
`idl/rpcgen.py` writes three files into `gen/`:

- `calculator.h` — method id constants, a `calculator_handlers_t` struct, stub declarations
- `calculator_client.c` — pack arguments, call `rpc_call()`, unpack the result
- `calculator_server.c` — unpack arguments, call the handler, pack the result

Starting a service means filling in four functions (see
`examples/calculator_server.c`) and passing the handler table as the dispatcher
context. Handlers returning `str`/`bytes` return heap memory; the dispatcher
frees it after encoding. Generated files are committed, and CI regenerates them
and fails if they no longer match the IDL.

## Client

`rpc_call()` takes the connection lock, increments `request_id`, writes the
request, reads one response, and verifies its type and id. A remote error such
as division by zero comes back in `status` (`RPC_STATUS_HANDLER_ERROR`) rather
than as a transport failure.

`rpc_pipeline()` sends n requests before reading any reply, then puts each
response back in its slot by `request_id`. That is where the id field earns its
place, and it is the case that catches a broken frame reader.

## Tests

`tests/test_wire.c` covers codec round trips, forged oversized lengths,
truncated input, header byte order and invalid fields. `tests/smoke.sh` runs the
full self check against a real server process, `tests/stress.sh` runs 8 clients
x 8 rounds. CI runs `make check` on Ubuntu and macOS and checks that the
committed stubs match the IDL.

## Not here

TLS, authentication, service discovery, streaming, compression, async clients,
epoll/kqueue, reflection. The body is positional bytes, not protobuf, so there
is no forward/backward compatibility story either.

## Layout

```
wire/       net shim, frame io, byte codec, 16-byte header
runtime/    thread pool, server, sync client + pipeline
idl/        .rpc definition and the Python generator
gen/        generated stubs and dispatcher (checked in)
examples/   calculator handlers, server main, end-to-end client
tests/      unit, smoke, stress
```
