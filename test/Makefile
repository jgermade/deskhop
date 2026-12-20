# Host tests for code that doesn't need the Pico SDK. Run: make -C test
CC     ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined
SRC     = ../src
BUILD  ?= ./build

all: run

$(BUILD)/layout_test: layout_test.c $(SRC)/layout.c $(SRC)/include/layout.h $(SRC)/include/screen.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(SRC)/include -o $@ layout_test.c $(SRC)/layout.c

run: $(BUILD)/layout_test
	$(BUILD)/layout_test

clean:
	rm -rf $(BUILD)

.PHONY: all run clean
