ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment.")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITPRO)/libnx/switch_rules

TARGET		:=	amiipad
BUILD		:=	build
SOURCES := source vendor/switch-pro-port vendor/esp32-switch-controller/components/btstack/src vendor/esp32-switch-controller/components/btstack/src/classic vendor/esp32-switch-controller/components/btstack/platform/embedded vendor/esp32-switch-controller/components/btstack/platform/posix vendor/btstack/chipset/bcm
INCLUDES := include vendor/switch-pro-port vendor/esp32-switch-controller/components/btstack/src vendor/esp32-switch-controller/components/btstack/platform/embedded vendor/esp32-switch-controller/components/btstack/platform/posix vendor/btstack/chipset/bcm

APP_TITLE	:=	Amiipad
APP_ICON := $(TOPDIR)/amiipad-icon.jpg
APP_AUTHOR	:=	toadharvard
APP_VERSION	:=	1.2.0

ARCH		:=	-march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
CFLAGS		:=	-g -Wall -O2 -ffunction-sections $(ARCH) $(INCLUDE) -D__SWITCH__ -DCONFIG_SWITCH_CONTROLLER_BTSTACK=1 -DAPP_VERSION_STR=\"$(APP_VERSION)\"
CXXFLAGS	:=	$(CFLAGS) -fno-rtti -fno-exceptions
ASFLAGS		:=	-g $(ARCH)
LDFLAGS		=	-specs=$(DEVKITPRO)/libnx/switch.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)
LIBS		:=	-Wl,--start-group -lSDL2_image -lpng -ljpeg -lwebp -lSDL2_ttf -lfreetype -lharfbuzz -lSDL2_gfx -lSDL2 -lcurl -ljansson -lmbedtls -lmbedx509 -lmbedcrypto -lEGL -lglapi -ldrm_nouveau -lz -lbz2 -lstdc++ -lpthread -lnx -lm -Wl,--end-group
LIBDIRS		:=	$(PORTLIBS) $(LIBNX)

ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT	:=	$(CURDIR)/$(TARGET)
export TOPDIR	:=	$(CURDIR)
export VPATH	:=	$(foreach dir,$(SOURCES),$(CURDIR)/$(dir))
export DEPSDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	input_bus.c input_gate.c amiibo_library.c amiibo_keys.c amiibo_gen.c nfc_dumper.c ui_sound.c app_updater.c controller_ui.c ad_parser.c main.c nx_bt.c btstack_hid.c controller_state.c input_report.c switch_proto.c spi_flash.c nfc_mcu.c pro_port.c patchram.c btstack_memory.c btstack_memory_pool.c btstack_linked_list.c btstack_run_loop.c btstack_util.c btstack_tlv.c btstack_ltv_builder.c btstack_tlv_builder.c btstack_run_loop_embedded.c hci.c hci_cmd.c hci_dump.c hci_event.c hci_event_builder.c l2cap.c l2cap_signaling.c sdp_util.c sdp_server.c device_id_server.c hid_device.c btstack_hid_parser.c btstack_chipset_bcm.c btstack_link_key_db_tlv.c btstack_tlv_posix.c
export LD	:=	$(CC)
export OFILES	:=	$(CFILES:.c=.o)
export INCLUDE	:=	$(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) $(foreach dir,$(LIBDIRS),-I$(dir)/include) -I$(CURDIR)/$(BUILD)
export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)
export NROFLAGS += --icon=$(APP_ICON) --nacp=$(CURDIR)/$(TARGET).nacp --romfsdir=$(CURDIR)/romfs

.PHONY: $(BUILD) clean all
all: $(BUILD)
$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile
clean:
	@rm -fr $(BUILD) $(TARGET).nro $(TARGET).nacp $(TARGET).elf
else
.PHONY: all
DEPENDS := $(OFILES:.o=.d)
all: $(OUTPUT).nro
$(OUTPUT).nro: $(OUTPUT).elf $(OUTPUT).nacp
$(OUTPUT).elf: $(OFILES)
-include $(DEPENDS)
endif
