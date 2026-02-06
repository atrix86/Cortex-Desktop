# Cortex Tools Makefile

CC = gcc
CFLAGS = -Wall -Wextra -O2 -g
LIBS_CAIRO = -lX11 -lcairo
LIBS_X11 = -lX11

TOOLS = cexe ccmd cmcp cbashd cbash ctermd cterm

all: $(TOOLS)
	@chmod +x cmcpd

cexe: cexe.c
	$(CC) $(CFLAGS) $< $(LIBS_CAIRO) -o $@
	@echo "Built: cexe"

ccmd: ccmd.c
	$(CC) $(CFLAGS) $< $(LIBS_X11) -o $@
	@echo "Built: ccmd"

cmcp: cmcp.c
	$(CC) $(CFLAGS) $< $(LIBS_CAIRO) -o $@
	@echo "Built: cmcp"

cbashd: cbashd.c
	$(CC) $(CFLAGS) $< $(LIBS_CAIRO) -o $@
	@echo "Built: cbashd"

cbash: cbash.c
	$(CC) $(CFLAGS) $< $(LIBS_X11) -o $@
	@echo "Built: cbash"

ctermd: ctermd.c
	$(CC) $(CFLAGS) $< $(LIBS_CAIRO) -lutil -o $@
	@echo "Built: ctermd"

cterm: cterm.c
	$(CC) $(CFLAGS) $< -o $@
	@echo "Built: cterm"

clean:
	rm -f $(TOOLS)
	@echo "Clean complete"

install: $(TOOLS)
	sudo cp $(TOOLS) cmcpd /usr/local/bin/
	@echo "Installed tools to /usr/local/bin/"

.PHONY: all clean install
