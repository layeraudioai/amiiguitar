#include <switch.h>
#include <malloc.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include "nx_bt.h"
#include "btstack_config.h"
#include "references.h"

#ifndef HCI_INCOMING_PRE_BUFFER_SIZE
#define HCI_INCOMING_PRE_BUFFER_SIZE 4
#endif
#define NX_BT_RX_MAX 2048

static UartPortSession uart;
static GpioPadSession reset, wake;
static bool uart_init, gpio_init, bt_init, disabled, reset_open, wake_open, port_open;
static bool saved, failed;
static GpioValue old_reset, old_wake;
static void *tx_memory, *rx_memory;
static void (*packet_handler)(uint8_t, uint8_t *, uint16_t);
static uint8_t rx_storage[HCI_INCOMING_PRE_BUFFER_SIZE + NX_BT_RX_MAX], packet_type;
#define rx_packet (rx_storage + HCI_INCOMING_PRE_BUFFER_SIZE)
static size_t rx_pos, rx_need;
static unsigned command_count, framing_errors;
static unsigned port_generation;
static uint32_t current_baud;
static bool check(const char *name, Result rc);
static hci_transport_config_uart_t transport_config = {HCI_TRANSPORT_CONFIG_UART,115200,0,1,NULL,0};

const hci_transport_config_uart_t *nx_bt_config(void) { return &transport_config; }

static void read_baud_config(void) {
    transport_config.baudrate_main = 0;
    // Keep the hardware-tested startup until the 3 Mbit/s path is tested on each board.
    FILE *f = fopen("sdmc:/switch/amiiguitar/uart-baud.txt", "r");
    if (!f) return;
    char text[32]; size_t n = fread(text, 1, sizeof(text)-1, f);
    bool complete = !ferror(f) && feof(f); fclose(f); text[n] = 0;
    complete = complete && strlen(text) == n;
    while (n && isspace((unsigned char)text[n-1])) text[--n] = 0;
    if (complete && !strcmp(text, "3000000")) transport_config.baudrate_main = 3000000;
    else if (!complete || strcmp(text, "115200")) app_log("Invalid UART baud config; using 115200");
}

static bool supported(const char *name, Result rc, bool value) {
    if (!check(name, rc)) return false;
    if (!value) app_log("Unsupported UART capability: %s", name);
    return value;
}

uint32_t hal_time_ms(void) { return armTicksToNs(armGetSystemTick()) / 1000000; }
// Single-threaded polling: no interrupt handler accesses BTstack state.
void hal_cpu_disable_irqs(void) {}
void hal_cpu_enable_irqs(void) {}
void hal_cpu_enable_irqs_and_sleep(void) { svcSleepThread(1000000); }

static bool check(const char *name, Result rc) {
    app_log("%s: %08X", name, rc);
    return R_SUCCEEDED(rc);
}

bool nx_bt_acquire(void) {
    if (uart_init || tx_memory || rx_memory) return false;
    failed = false; command_count = framing_errors = 0;
    read_baud_config();
    tx_memory = memalign(4096, 4096);
    rx_memory = memalign(4096, 4096);
    if (!tx_memory || !rx_memory) return false;
    memset(tx_memory, 0, 4096); memset(rx_memory, 0, 4096);
    if (!(uart_init = check("uartInitialize", uartInitialize()))) return false;
    // libnx explicitly removes capability queries on HOS >= 17. Do not make
    // fresh firmware fail preflight. OpenPort is authoritative there.
    // https://github.com/switchbrew/libnx/blob/master/nx/source/services/uart.c
    if (!hosversionAtLeast(17, 0, 0)) {
        bool value = false;
        Result rc = uartHasPort(UartPort_Bluetooth, &value);
        if (!supported("Bluetooth UART present", rc, value)) return false;
        rc = uartIsSupportedBaudRate(UartPort_Bluetooth, 115200, &value);
        if (!supported("UART startup baud", rc, value)) return false;
        rc = uartIsSupportedFlowControlMode(UartPort_Bluetooth, UartFlowControlMode_Hardware, &value);
        if (!supported("UART hardware flow control", rc, value)) return false;
        if (transport_config.baudrate_main) {
            rc = uartIsSupportedBaudRate(UartPort_Bluetooth, transport_config.baudrate_main, &value);
            if (!supported("UART requested baud", rc, value)) return false;
        }
    } else app_log("HOS >= 17: UART capability queries removed; checking OpenPort");
    // Diagnostic only: capabilities, not model names, choose the transport.
    Result spl_rc = splInitialize();
    if (R_SUCCEEDED(spl_rc)) {
        u64 hardware = 0;
        if (check("SPL HardwareType", splGetConfig(SplConfigItem_HardwareType, &hardware)))
            app_log("HardwareType=%llu", (unsigned long long)hardware);
        splExit();
    } else app_log("SPL model query unavailable: %08X", spl_rc);
    if (!(gpio_init = check("gpioInitialize", gpioInitialize()))) return false;
    if (!(bt_init = check("btdrvInitialize", btdrvInitialize()))) return false;
    app_log("Stopping Horizon Bluetooth");
    if (!(disabled = check("btdrvDisableBluetooth", btdrvDisableBluetooth()))) return false;
    svcSleepThread(1000000000);
    // PH4 = BtRst, PH3 = ApWakeBt, shared read/write access = 1|2|4.
    // https://switchbrew.org/wiki/Bus_services#GpioPadName
    // Switchroot's common Mariko tree uses these same pins, UART-D and 3000000:
    // https://github.com/CTCaer/switch-l4t-platform-t210-nx/blob/linux-dev/kernel-dts/nx-platforms/tegra210b01-nx-common.dtsi
    // https://github.com/Atmosphere-NX/Atmosphere/blob/master/libraries/libstratosphere/include/stratosphere/ddsf/ddsf_types.hpp
    if (!(reset_open = check("Open BtRst", gpioOpenSession2(&reset, 0x37000002, 7)))) return false;
    if (!(wake_open = check("Open ApWakeBt", gpioOpenSession2(&wake, 0x37000003, 7)))) return false;
    GpioDirection rd, wd;
    if (!check("Read reset direction", gpioPadGetDirection(&reset, &rd)) ||
        !check("Read wake direction", gpioPadGetDirection(&wake, &wd)) ||
        !check("Read reset value", gpioPadGetValue(&reset, &old_reset)) ||
        !check("Read wake value", gpioPadGetValue(&wake, &old_wake))) return false;
    if (rd != GpioDirection_Output || wd != GpioDirection_Output) return false;
    saved = true;
    // DisableBluetooth leaves reset LOW. Re-enable ONLY the chip, not btdrv.
    // https://switchbrew.org/wiki/Bluetooth_Driver_services#EnableBluetooth
    // Real hardware v0.4 test: wake LOW + reset HIGH -> ROM HCI_Reset success at 115200.
    if (!check("Reset LOW", gpioPadSetValue(&reset, GpioValue_Low))) return false;
    svcSleepThread(10000000);
    if (!check("Wake LOW", gpioPadSetValue(&wake, GpioValue_Low))) return false;
    if (!check("Reset HIGH", gpioPadSetValue(&reset, GpioValue_High))) return false;
    svcSleepThread(150000000);
    return true;
}

static int transport_close(void) {
    if (port_open) { uartPortSessionClose(&uart); port_open = false; }
    return 0;
}
void nx_bt_release(void) {
    transport_close();
    if (saved) {
        check("Restore reset", gpioPadSetValue(&reset, old_reset));
        check("Restore wake", gpioPadSetValue(&wake, old_wake));
        saved = false;
    }
    if (wake_open) { gpioPadClose(&wake); wake_open = false; }
    if (reset_open) { gpioPadClose(&reset); reset_open = false; }
    if (disabled) {
        app_log("Restoring Horizon Bluetooth");
        check("btdrvEnableBluetooth", btdrvEnableBluetooth()); disabled = false;
    }
    if (bt_init) { btdrvExit(); bt_init = false; }
    if (gpio_init) { gpioExit(); gpio_init = false; }
    if (uart_init) { uartExit(); uart_init = false; }
    free(tx_memory); free(rx_memory); tx_memory = rx_memory = NULL;
}
static void transport_init(const void *config) {
    const hci_transport_config_uart_t *c = config;
    failed = !c || c->type != HCI_TRANSPORT_CONFIG_UART ||
        c->baudrate_init != 115200 || (c->baudrate_main != 0 && c->baudrate_main != 3000000) ||
        c->flowcontrol != 1 || c->parity != 0;
    if (failed) app_log("Unsupported UART transport configuration");
}
static int open_at_baud(uint32_t baud) {
    if (!check("Create UART", uartCreatePortSession(&uart))) { failed = true; return -1; }
    bool opened = false;
    Result rc = uartPortSessionOpenPort(&uart, &opened, UartPort_Bluetooth,
        baud, UartFlowControlMode_Hardware, 0, false, false, false, false,
        tx_memory, 4096, rx_memory, 4096);
    app_log("Open UART %u: %08X opened=%u", (unsigned)baud, rc, opened);
    if (R_FAILED(rc) || !opened) { uartPortSessionClose(&uart); failed = true; return -1; }
    port_open = true; current_baud = baud; ++port_generation;
    rx_pos = rx_need = 0;
    return 0;
}
static int transport_open(void) {
    if (failed || port_open || !uart_init || !tx_memory || !rx_memory) return -1;
    return open_at_baud(115200);
}
static int set_baudrate(uint32_t baud) {
    if (failed || !port_open || (baud != 115200 && baud != 3000000)) {
        failed = true; return -1;
    }
    if (baud == current_baud) return 0;
    // BTstack calls this after FC18 Command Complete, and after PatchRAM's warm
    // start to restore 115200. libnx exposes no SetBaudRate: reopen only UART,
    // never reset GPIO here (that would erase PatchRAM/controller state).
    // https://github.com/bluekitchen/btstack/blob/80847419689c627717684551d3dde0e8c47299cf/chipset/README.md
    // https://github.com/switchbrew/libnx/blob/master/nx/source/services/uart.c
    transport_close();
    // BTstack ignores this callback's return code. Keep failed sticky so the
    // worker exits and nx_bt_release restores Horizon instead of transmitting.
    return open_at_baud(baud);
}
static void register_handler(void (*handler)(uint8_t, uint8_t *, uint16_t)) { packet_handler = handler; }
static int send_packet(uint8_t type, uint8_t *packet, int size) {
    uint8_t bytes[2049];
    if (!port_open || failed || size < 0 || size > 2048) return -1;
    bytes[0] = type; memcpy(bytes + 1, packet, size);
    if (type == 1 && size >= 3) {
        ++command_count;
        if (packet[0] != 0x4c || packet[1] != 0xfc || command_count % 32 == 0)
            app_log("HCI TX opcode %02X%02X len %d (#%u)", packet[1], packet[0], size-3, command_count);
    }
    size_t pos = 0, total = size + 1;
    uint32_t start = hal_time_ms();
    while (pos < total) {
        u64 sent = 0;
        Result rc = uartPortSessionSend(&uart, bytes + pos, total - pos, &sent);
        if (R_FAILED(rc) || sent > total - pos) {
            app_log("UART TX failed %08X", rc); failed = true; return -1;
        }
        pos += sent;
        if (pos < total && hal_time_ms() - start > 1000) {
            app_log("UART TX timeout"); failed = true; return -1;
        }
        if (!sent) svcSleepThread(1000000);
    }
    return 0;
}
bool nx_bt_failed(void) { return failed; }
void nx_bt_poll(void) {
    if (!port_open || failed) return;
    // H4 framing: event has 2-byte header, ACL 4-byte header, SCO 3-byte header.
    // See BTstack's hci_transport_h4.c in the revision pinned in references.h.
    uint8_t bytes[1024]; u64 available = 0, got = 0;
    Result rc = uartPortSessionGetReadableLength(&uart, &available);
    if (R_FAILED(rc)) { failed = true; app_log("UART RX length error %08X", rc); return; }
    if (!available) return;
    if (available > sizeof(bytes)) available = sizeof(bytes);
    rc = uartPortSessionReceive(&uart, bytes, available, &got);
    if (R_FAILED(rc) || got > available) { failed = true; app_log("UART RX error %08X", rc); return; }
    for (size_t i = 0; i < got && !failed; ++i) {
        if (rx_need == 0) {
            packet_type = bytes[i]; rx_pos = 0;
            rx_need = packet_type == 4 ? 2 : packet_type == 2 ? 4 : packet_type == 3 ? 3 : 0;
            // Upstream hci_transport_h4.c also resynchronizes after invalid type bytes.
            // PatchRAM launch can emit UART break/NUL while rebooting the chip.
            if (!rx_need) {
                app_log("H4 resync byte %02X", packet_type);
                if (++framing_errors > 16) failed = true;
            }
            continue;
        }
        rx_packet[rx_pos++] = bytes[i];
        size_t header = packet_type == 4 ? 2 : packet_type == 2 ? 4 : 3;
        if (rx_pos == header) {
            size_t payload = packet_type == 4 ? rx_packet[1] : packet_type == 3 ? rx_packet[2] : rx_packet[2] | ((size_t)rx_packet[3] << 8);
            rx_need += payload;
            if (rx_need > NX_BT_RX_MAX) { failed = true; app_log("H4 packet too large %u", (unsigned)rx_need); break; }
        }
        if (rx_pos == rx_need) {
            uint16_t len = rx_pos; uint8_t type = packet_type;
            rx_pos = rx_need = 0;
            // Validate the response before BTstack advances and invokes FC18's
            // baud callback (upstream does not check its status on this path).
            if (type == 4 && len >= 5 && rx_packet[0] == 0x0e) {
                unsigned opcode = rx_packet[3] | ((unsigned)rx_packet[4] << 8);
                if (opcode == 0xfc18 || opcode == 0x1001) {
                    if (len < (opcode == 0x1001 ? 14 : 6) || rx_packet[5]) {
                        app_log("HCI initialization response failed: %04X", opcode);
                        failed = true; break;
                    }
                    if (opcode == 0x1001) {
                        unsigned manufacturer = rx_packet[10] | ((unsigned)rx_packet[11] << 8);
                        app_log("Controller manufacturer=%04X revision=%02X%02X subversion=%02X%02X",
                            manufacturer, rx_packet[8], rx_packet[7], rx_packet[13], rx_packet[12]);
                        // The bundled patch is Broadcom-only. Version is logged,
                        // not treated as proof that an arbitrary BCM ROM matches.
                        if (manufacturer != 0x000f) {
                            app_log("Refusing Broadcom PatchRAM on non-Broadcom controller");
                            failed = true; break;
                        }
                    }
                }
            }
            unsigned generation = port_generation;
            if (packet_handler) packet_handler(type, rx_packet, len);
            // A callback can reopen UART. Never feed an old-rate trailing byte
            // from this batch into the new session's H4 parser.
            if (port_generation != generation) break;
        }
    }
}
const hci_transport_t *nx_bt_transport(void) {
    // NULL can_send_packet_now selects synchronous transport; Send copies into UART ring.
    static const hci_transport_t t = {
        .name = "Switch UART-D", .init = transport_init, .open = transport_open,
        .close = transport_close, .register_packet_handler = register_handler,
        .send_packet = send_packet,
        .set_baudrate = set_baudrate,
    };
    return &t;
}
