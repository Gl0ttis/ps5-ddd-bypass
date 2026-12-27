PS5_PAYLOAD_SDK ?=
VERSION         ?= 0.0.0

TARGET  := ps5-ddd-bypass.elf
SOURCES := src/main.c

CFLAGS := -Wall -Wextra -Werror -O2 -DVERSION=\"$(VERSION)\"

.PHONY: all clean

ifeq ($(PS5_PAYLOAD_SDK),)
$(error PS5_PAYLOAD_SDK is not set — set PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk)
endif

ifneq ($(wildcard $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk),)
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk
else ifneq ($(wildcard $(PS5_PAYLOAD_SDK)/make/toolchain.mk),)
include $(PS5_PAYLOAD_SDK)/make/toolchain.mk
else
$(error Toolchain not found in $(PS5_PAYLOAD_SDK))
endif

all: $(TARGET)

$(TARGET): $(SOURCES)
	$(CC) $(CFLAGS) -o $@ $^

clean:
	rm -f $(TARGET)
