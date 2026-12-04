# host 单测（gcc，不需?IDF?#   make           编译并运?#   make clean
CC ?= gcc
CFLAGS ?= -std=c11 -O1 -Wall -Wextra -Wno-unused-parameter
ROOT := ../..
INC := -I$(ROOT)/components/rd_shared/include -I$(ROOT)/components/rd_core/include
SRC := test_main.c \
       $(ROOT)/components/rd_shared/src/qoi.c \
       $(ROOT)/components/rd_shared/src/canvas.c \
       $(ROOT)/components/rd_shared/src/config_defaults.c \
       $(ROOT)/components/rd_core/src/gesture.c \
       $(ROOT)/components/rd_core/src/onoff.c \
       $(ROOT)/components/rd_shared/src/anim.c \
       $(ROOT)/components/rd_shared/src/rd_kv.c

BIN := build/host_tests

.PHONY: all run clean
all: run

$(BIN): $(SRC)
	@mkdir -p build
	$(CC) $(CFLAGS) $(INC) -o $@ $(SRC) -lm

run: $(BIN)
	@./$(BIN)

clean:
	rm -rf build