# Sangeeta Sinha | VigilAI Solutions LLC
# Host build (Linux, gcc). Build outputs go to OUTDIR, which defaults to
# /tmp so the project tree stays clean. Usage:
#   make            build the library and all test binaries
#   make test       build and run every test
#   make clean      remove the build directory

CC ?= gcc
CFLAGS ?= -std=c99 -Wall -Wextra -O2 -I src
LDFLAGS ?=
LDLIBS = -lpthread

OUTDIR ?= /tmp/ig-build

CORE_SRCS = src/pump.c src/monitor.c src/faults.c src/audit.c src/sha256.c src/qnx_platform.c src/http_server.c
CORE_OBJS = $(CORE_SRCS:src/%.c=$(OUTDIR)/%.o)
LIB = $(OUTDIR)/libig.a
DEMO = $(OUTDIR)/infusionguard

TESTS = test_pump test_monitor test_faults test_audit test_sha256 test_platform test_safety test_integration
TEST_BINS = $(TESTS:%=$(OUTDIR)/%)

.PHONY: all lib tests test demo clean

all: lib tests demo

lib: $(LIB)

$(LIB): $(CORE_OBJS)
	@mkdir -p $(OUTDIR)
	$(AR) rcs $@ $(CORE_OBJS)

$(OUTDIR)/%.o: src/%.c
	@mkdir -p $(OUTDIR)
	$(CC) $(CFLAGS) -c $< -o $@

tests: $(TEST_BINS)

$(OUTDIR)/test_%: tests/test_%.c $(LIB)
	@mkdir -p $(OUTDIR)
	$(CC) $(CFLAGS) -I tests $< $(LIB) $(LDFLAGS) $(LDLIBS) -o $@

demo: $(DEMO)

$(DEMO): src/main.c src/demo.c $(LIB)
	@mkdir -p $(OUTDIR)
	$(CC) $(CFLAGS) src/main.c src/demo.c $(LIB) $(LDFLAGS) $(LDLIBS) -o $@

test: tests
	@for t in $(TESTS); do echo "== $$t =="; $(OUTDIR)/$$t || exit 1; done

clean:
	rm -rf $(OUTDIR)
