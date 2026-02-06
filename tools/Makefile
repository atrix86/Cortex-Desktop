# Cortex Tools Makefile

CC = gcc
CFLAGS = -Wall -Wextra -O2 -g
LIBS = -lX11 -lcairo

TOOLS = cexe

all: $(TOOLS)

cexe: cexe.c
	$(CC) $(CFLAGS) $< $(LIBS) -o $@
	@echo "Built: cexe"

clean:
	rm -f $(TOOLS)
	@echo "Clean complete"

install: $(TOOLS)
	sudo cp $(TOOLS) /usr/local/bin/
	@echo "Installed tools to /usr/local/bin/"

.PHONY: all clean install
