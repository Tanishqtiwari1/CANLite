# CANLite - build, test and check.
#
#   make           build the simulator and the unit tests
#   make test      run the C unit tests
#   make sim       run the simulator with the fault script
#   make check     unit tests + simulator log checked by the Python tool
#   make sanitize  rebuild with AddressSanitizer + UBSan and run everything
#   make clean

CC      ?= cc
CFLAGS  ?= -std=c99 -O2 -g
WARN    := -Wall -Wextra -Werror -Wpedantic -Wshadow -Wconversion \
           -Wsign-conversion -Wstrict-prototypes
CPPFLAGS := -Iinclude
ALL_CFLAGS = $(CFLAGS) $(WARN) $(CPPFLAGS)
LDLIBS  += -lm
PYTHON  ?= python3

BUILD   := build
LIB_SRC := src/can_signal.c src/can_ring_buffer.c src/e2e.c \
           src/engine_msg.c src/dashboard.c
LIB_OBJ := $(LIB_SRC:src/%.c=$(BUILD)/%.o)

SIM     := $(BUILD)/canlite_sim
TESTS   := $(BUILD)/canlite_tests

# Expected results of `canlite_sim -f` (see the fault script in src/main.c)
EXPECT  := INITIAL=1,OK=88,OK_SOME_LOST=2,REPEATED=1,WRONG_SEQUENCE=2,WRONG_CRC=1,TIMEOUTS=1

.PHONY: all test sim check sanitize clean

all: $(SIM) $(TESTS)

$(BUILD):
	mkdir -p $@

$(BUILD)/%.o: src/%.c include/*.h | $(BUILD)
	$(CC) $(ALL_CFLAGS) -c $< -o $@

$(SIM): $(BUILD)/main.o $(LIB_OBJ)
	$(CC) $(ALL_CFLAGS) $^ -o $@ $(LDLIBS)

$(TESTS): tests/test_main.c $(LIB_OBJ) include/*.h | $(BUILD)
	$(CC) $(ALL_CFLAGS) tests/test_main.c $(LIB_OBJ) -o $@ $(LDLIBS)

test: $(TESTS)
	./$(TESTS)

sim: $(SIM)
	./$(SIM) -f

check: test $(SIM)
	./$(SIM) -f 2>/dev/null | $(PYTHON) tools/check_log.py --expect $(EXPECT)

sanitize: clean
	$(MAKE) check CFLAGS="-std=c99 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all"

clean:
	rm -rf $(BUILD)
