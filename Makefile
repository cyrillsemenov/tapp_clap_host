CC ?= clang
TARGET = $(BUILD_DIR)/tapp_host

PLUGIN_DIR = examples/clap_signal_generator
PLUGIN_BUILD_DIR = $(PLUGIN_DIR)/build

ifndef CLAP_HEADER_ROOT
$(error CLAP_HEADER_ROOT is not set. Please set it to the CLAP includes directory)
endif
ifndef TAPP_SDK_DIR
$(error TAPP_SDK_DIR is not set. Please set it to the TAPP SDK directory)
endif

EMU_DIR = $(TAPP_SDK_DIR)/emu
TAPP_BUILD = $(TAPP_SDK_DIR)/../tapp_builder/tapp-build

INCLUDES = -I$(CLAP_HEADER_ROOT) \
		-I$(TAPP_SDK_DIR) \
		-I$(EMU_DIR)

CFLAGS += -std=gnu2x -O2 -g -Wall -Wextra \
		-Wno-unused-parameter -Wno-unused-variable \
		$(INCLUDES) \
		$(shell sdl2-config --cflags)

LDFLAGS += $(shell sdl2-config --libs) -lm

UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Darwin)
	MIDI_SRC = $(EMU_DIR)/emu_midi_coremidi.c
	LDFLAGS += -framework CoreMIDI -framework CoreFoundation
else ifeq ($(UNAME_S),Linux)
	MIDI_SRC = $(EMU_DIR)/emu_midi_alsa.c
	LDFLAGS += -lasound -lpthread
endif

SRCS = app.c \
	$(PLUGIN_DIR)/plugin.c \
	$(EMU_DIR)/tapp_emu.c \
	$(MIDI_SRC)

BUILD_DIR = build
OBJ_DIR = $(BUILD_DIR)/obj

OBJS = $(addprefix $(OBJ_DIR)/, $(notdir $(SRCS:.c=.o)))

vpath %.c $(sort $(dir $(SRCS)))

all: $(TARGET)

$(TARGET): $(OBJS)
	@mkdir -p $(@D)
	$(CC) $(OBJS) -o $@ $(LDFLAGS)

$(OBJ_DIR)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

plugin:
	mkdir -p $(PLUGIN_BUILD_DIR)
	cd $(PLUGIN_BUILD_DIR) && cmake .. && make

plugin-install: plugin
	cd $(PLUGIN_BUILD_DIR) && make install

plugin-clean:
	rm -rf $(PLUGIN_BUILD_DIR)

run: $(TARGET)
	./$(TARGET)

clean: plugin-clean tapp-clean
	rm -rf $(BUILD_DIR)

# TAPP building (for deployment to hardware)
TAPP_OUT ?= $(BUILD_DIR)/tapp_host.tapp

tapp:
	@mkdir -p $(BUILD_DIR)
	EXTRA_CFLAGS="-I$(CLAP_HEADER_ROOT)" $(TAPP_BUILD) app.c $(PLUGIN_DIR)/plugin.c $(TAPP_OUT)

tapp-clean:
	rm -f $(TAPP_OUT)

.PHONY: all clean run plugin plugin-install plugin-clean tapp tapp-clean

