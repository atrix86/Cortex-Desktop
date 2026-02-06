# Cortex Window Manager - Makefile

CC = gcc
CFLAGS = -Wall -Wextra -O2 -g
LIBS = -lX11 -lcairo

# Source files
SOURCES = main.c wm.c window.c ui.c
HEADERS = wm.h window.h ui.h
OBJECTS = $(SOURCES:.c=.o)

# Target
TARGET = cortex-wm

# Default target
all: $(TARGET) tools

# Build tools
tools:
	$(MAKE) -C tools

# Link
$(TARGET): $(OBJECTS)
	$(CC) $(OBJECTS) $(LIBS) -o $(TARGET)
	@echo "Build complete: ./$(TARGET)"

# Compile
%.o: %.c $(HEADERS)
	$(CC) $(CFLAGS) -c $< -o $@

# Clean
clean:
	rm -f $(OBJECTS) $(TARGET)
	$(MAKE) -C tools clean
	@echo "Clean complete"

# Install (optional)
install: $(TARGET)
	sudo cp $(TARGET) /usr/local/bin/
	@echo "Installed to /usr/local/bin/$(TARGET)"

# Uninstall
uninstall:
	sudo rm -f /usr/local/bin/$(TARGET)
	@echo "Uninstalled"

# Run in Xephyr for testing
test: $(TARGET)
	@echo "Starting Xephyr nested X server..."
	Xephyr -screen 1280x720 :1 &
	@sleep 2
	DISPLAY=:1 ./$(TARGET)

.PHONY: all clean install uninstall test
