# Makefile — Adaptive Software-Defined Reliability (A-SDR) project
#
#   make            build library, sdrsim and all tests (build/)
#   make test       build and run every C test
#   make sanitize   rebuild with AddressSanitizer + UBSan and run the tests
#   make clean      remove build/
#
# Only a C11 compiler and libm are required (no RDMA libraries).

CC      ?= gcc
CSTD    := -std=c11 -D_POSIX_C_SOURCE=200809L
WARN    := -Wall -Wextra -Wpedantic -Wshadow -Wno-unused-parameter
OPT     ?= -O2
CFLAGS  ?=
CFLAGS  += $(CSTD) $(WARN) $(OPT) -g -MMD -MP
LDLIBS  := -lm
BUILD   ?= build

LIB_SRC := src/common/sdr_common.c src/common/crc32.c src/common/rng.c src/common/bitmap.c src/common/timing.c \
           src/baseline/chunk_protocol.c \
           src/retransmission/selective_repeat.c \
           src/erasure_coding/ec_layout.c src/erasure_coding/xor_ec.c src/erasure_coding/rs_ec.c \
           src/simulator/loss_model.c src/simulator/netsim.c \
           src/adaptive/cost_model.c src/adaptive/controller.c \
           src/profiler/profiler.c
LIB_OBJ := $(patsubst src/%.c,$(BUILD)/obj/%.o,$(LIB_SRC))
LIB     := $(BUILD)/libsdr.a

TEST_SRC := $(wildcard tests/unit/test_*.c tests/integration/test_*.c tests/correctness/test_*.c)
TEST_BIN := $(patsubst tests/%.c,$(BUILD)/tests/%,$(TEST_SRC))

.PHONY: all test sanitize clean bins examples
all: $(LIB) $(BUILD)/sdrsim $(TEST_BIN)
bins: $(BUILD)/sdrsim

$(BUILD)/obj/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(LIB): $(LIB_OBJ)
	@mkdir -p $(dir $@)
	ar rcs $@ $^

$(BUILD)/sdrsim: src/tools/sdrsim.c $(LIB)
	$(CC) $(CFLAGS) $< $(LIB) $(LDLIBS) -o $@

$(BUILD)/tests/%: tests/%.c tests/test_util.h $(LIB)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -Itests $< $(LIB) $(LDLIBS) -o $@

examples: $(BUILD)/examples/minimal_controller

$(BUILD)/examples/%: examples/%.c $(LIB)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $< $(LIB) $(LDLIBS) -o $@

test: all
	@pass=0; fail=0; for t in $(TEST_BIN); do \
	  if $$t; then pass=$$((pass+1)); else echo "FAILED: $$t"; fail=$$((fail+1)); fi; \
	done; echo "== C test binaries: $$pass passed, $$fail failed =="; test $$fail -eq 0

# SAN=address,undefined (default; gcc >= 4.9 / clang).  Old compilers, e.g. gcc 4.8: make sanitize SAN=address SANFLAGS=
SAN      ?= address,undefined
SANFLAGS ?= -fno-sanitize-recover=undefined
sanitize:
	$(MAKE) BUILD=build-asan OPT="-O1 -fno-omit-frame-pointer -fsanitize=$(SAN) $(SANFLAGS)" \
	        LDLIBS="-lm -fsanitize=$(SAN)" test

clean:
	rm -rf build build-asan

# automatic header dependencies (-MMD -MP): editing a header rebuilds every user
-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)
