# Build only. No target here writes hardware, fuses, EEPROM, or a bootloader.
MCU := atmega32u4
ARCH := AVR8
LUFA_PATH ?= ../../third_party/lufa/LUFA
AVR_PREFIX ?= avr-
BUILD_DIR ?= build
TARGET := $(BUILD_DIR)/talonpath8-diag

ifneq ($(MAKECMDGOALS),clean)
ifeq ($(BENCH_PRIVATE_TEST),1)
USB_VID := 0x1209
USB_PID := 0x0001
USB_DEFINES := -DBENCH_PRIVATE_TEST=1
$(warning PRIVATE LAB ONLY: 1209:0001 must not be used for distributed or sold devices)
else
ifeq ($(strip $(USB_VID)),)
$(error Supply authorized USB_VID and USB_PID, or explicit BENCH_PRIVATE_TEST=1 for a private lab)
endif
ifeq ($(strip $(USB_PID)),)
$(error Supply authorized USB_PID)
endif
endif
endif

include $(LUFA_PATH)/Build/LUFA/lufa-sources.mk

# LUFA's generic device list includes the host-side HID report parser. This
# image implements CDC only and does not use that parser. Keep unrelated HID
# code out of the build instead of suppressing its compiler diagnostics.
LUFA_CDC_DEVICE_SOURCES := $(filter-out %/Drivers/USB/Class/Common/HIDParser.c,$(LUFA_SRC_USB_DEVICE))
SOURCES := main.c Descriptors.c ../core/talon.c $(LUFA_CDC_DEVICE_SOURCES) $(LUFA_PATH)/Drivers/USB/Class/Device/CDCClassDevice.c
HEADERS := Descriptors.h Config/LUFAConfig.h ../core/talon.h
CC := $(AVR_PREFIX)gcc
OBJCOPY := $(AVR_PREFIX)objcopy
SIZE := $(AVR_PREFIX)size
CPPFLAGS := -I$(LUFA_PATH)/.. -IConfig -DUSE_LUFA_CONFIG_HEADER \
            -DF_CPU=16000000UL -DF_USB=16000000UL -DARCH=ARCH_AVR8 -DBOARD=BOARD_NONE \
            -DUSB_VID=$(USB_VID) -DUSB_PID=$(USB_PID) $(USB_DEFINES)
CFLAGS := -mmcu=$(MCU) -std=gnu99 -Os -Wall -Wextra -Werror \
          -ffunction-sections -fdata-sections -fno-strict-aliasing
LDFLAGS := -mmcu=$(MCU) -Wl,--gc-sections,-Map,$(TARGET).map

.PHONY: all size clean FORCE
all: $(TARGET).hex size

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

# Rebuild deliberately: changing VID/PID or build flags must not reuse an old
# binary bearing a different USB identity. This small target builds in seconds.
$(TARGET).elf: $(SOURCES) $(HEADERS) Makefile FORCE | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SOURCES) $(LDFLAGS) -o $@

FORCE:

$(TARGET).hex: $(TARGET).elf
	$(OBJCOPY) -O ihex -R .eeprom $< $@

size: $(TARGET).elf
	# Standard binutils format works with both old and current AVR toolchains.
	$(SIZE) --format=berkeley $<

clean:
	rm -rf $(BUILD_DIR)
