CC      ?= cc
CFLAGS  ?= -O3 -Wall -Wextra -pthread
PREFIX  ?= $(HOME)/.local/bin

.PHONY: all mora test bench install clean

all: mrgrep mg

mrgrep: src/mrgrep.c
	$(CC) $(CFLAGS) src/mrgrep.c -o mrgrep

mg: mrgrep
	ln -sf mrgrep mg

mora: src/main.mr
	mora build --native src/main.mr --output mora-grep

test: all
	sh tests/smoke.sh

bench: all
	python3 scripts/bench.py

install: all
	mkdir -p $(PREFIX)
	cp mrgrep $(PREFIX)/mrgrep
	ln -sf $(PREFIX)/mrgrep $(PREFIX)/mg
	@echo "Installed mrgrep and mg to $(PREFIX)"

clean:
	rm -f mrgrep mg mora-grep
