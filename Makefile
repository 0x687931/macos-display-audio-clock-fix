BUILD_DIR := .build
TARGET := $(BUILD_DIR)/display-audio-fix
CLANG := $(shell xcrun --find clang)
MACOS_SDK := $(shell xcrun --sdk macosx --show-sdk-path)
CFLAGS := -std=c17 -Wall -Wextra -Werror -O2 -isysroot $(MACOS_SDK)

.PHONY: all check clean

all: $(TARGET)

$(BUILD_DIR):
	mkdir -p $@

$(TARGET): display_audio_fix.c | $(BUILD_DIR)
	$(CLANG) $(CFLAGS) $< -framework CoreAudio -framework CoreFoundation -o $@

check: $(TARGET)
	$(TARGET) --help >/dev/null
	zsh -n display_audio_fix.sh

clean:
	rm -f $(TARGET)
