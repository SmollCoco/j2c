CC ?= gcc
CFLAGS ?= -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers -Wno-format-zero-length -std=gnu11

SRC = src/util.c src/lexer.c src/parser.c src/sema.c src/codegen.c src/main.c

all: j2c minecraft4k

j2c: $(SRC) src/j2c.h
	$(CC) $(CFLAGS) -o $@ $(SRC) -lm

minecraft4k: j2c game/Minecraft4k.java lib/*.java runtime/*
	./j2c -o $@ game/Minecraft4k.java

test: j2c
	./tests/run.sh

clean:
	rm -f j2c minecraft4k tests/out/*

.PHONY: all test clean
