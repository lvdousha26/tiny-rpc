CC      ?= cc
PYTHON  ?= python3
CFLAGS  ?= -std=c11 -O2 -Wall -Wextra -Wpedantic
INCS     = -I. -Igen

ifeq ($(OS),Windows_NT)
  LIBS = -lws2_32 -lpthread
  EXE  = .exe
else
  LIBS = -lpthread
  EXE  =
  # Defining this inside a header is too late on glibc: <features.h> has
  # already been pulled in by <stdint.h> by then, and struct sigaction stays
  # hidden. It has to be set before any header, i.e. on the command line.
  CFLAGS += -D_POSIX_C_SOURCE=200809L
endif

CORE = wire/net.c wire/frame.c wire/buffer.c wire/protocol.c \
       runtime/pool.c runtime/server.c runtime/client.c
GEN  = gen/calculator_client.c gen/calculator_server.c

BINS = calculator_server calculator_client test_wire

.PHONY: all gen check clean
all: $(addprefix bin/,$(addsuffix $(EXE),$(BINS)))

bin:
	mkdir -p bin

# Regenerate checked-in stubs after editing idl/*.rpc.
gen:
	$(PYTHON) idl/rpcgen.py

bin/calculator_server$(EXE): examples/calculator_server.c $(GEN) $(CORE) | bin
	$(CC) $(CFLAGS) $(INCS) -o $@ examples/calculator_server.c $(GEN) $(CORE) $(LIBS)

bin/calculator_client$(EXE): examples/calculator_client.c $(GEN) $(CORE) | bin
	$(CC) $(CFLAGS) $(INCS) -o $@ examples/calculator_client.c $(GEN) $(CORE) $(LIBS)

bin/test_wire$(EXE): tests/test_wire.c wire/buffer.c wire/protocol.c | bin
	$(CC) $(CFLAGS) $(INCS) -o $@ tests/test_wire.c wire/buffer.c wire/protocol.c $(LIBS)

check: all
	./bin/test_wire$(EXE)
	bash tests/smoke.sh
	bash tests/stress.sh

clean:
	rm -rf bin
