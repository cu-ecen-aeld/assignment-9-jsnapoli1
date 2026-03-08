# Makefile for aesdsocket
# Supports cross-compilation via Buildroot TARGET_CONFIGURE_OPTS

CC ?= $(CROSS_COMPILE)gcc
CFLAGS ?= -Wall -Werror -g
# Use override to ensure this define survives Buildroot CFLAGS overrides.
# Without it, TARGET_CONFIGURE_OPTS can replace CFLAGS via command-line
# variables, losing the device flag even though aesdsocket.c has a
# #ifndef fallback.
override CFLAGS += -DUSE_AESD_CHAR_DEVICE=1
LDFLAGS += -pthread
TARGET = aesdsocket

all: $(TARGET)

$(TARGET): aesdsocket.c
	$(CC) $(CFLAGS) -o $(TARGET) aesdsocket.c $(LDFLAGS)

clean:
	rm -f $(TARGET) *.o
