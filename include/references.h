/* Active HID/NFC implementation and matching BTstack:
 * https://github.com/JereDev-Source/esp32-switch-controller/tree/1c196e4785eebdfa5f795d5c2d283dc6424bf7d4
 * Local port: vendor/switch-pro-port. License: vendor/esp32-switch-controller/LICENSE.
 * Protocol/input/SPI/NFC unchanged; btstack_hid.c delegates hardware startup and shutdown.
 * The original BlueKitchen checkout below supplies only the BCM chipset adapter now.
 */
/* Sources used by this port (personal-use build; upstream license files retained):
 * BTstack / BlueKitchen: https://github.com/bluekitchen/btstack/tree/80847419689c627717684551d3dde0e8c47299cf
 * HID SDP, reports and synthetic calibration reference / mart1nro joycontrol:
 * https://github.com/mart1nro/joycontrol/tree/18a09da1a04306534ff9e1df8a1a69c0192a3244
 * GPIO mapping: https://switchbrew.org/wiki/Bus_services#GpioPadName
 * Driver power/reset: https://switchbrew.org/wiki/Bluetooth_Driver_services#EnableBluetooth
 * GPIO shared access bits: https://github.com/Atmosphere-NX/Atmosphere/blob/master/libraries/libstratosphere/include/stratosphere/ddsf/ddsf_types.hpp
 * UART API: https://github.com/switchbrew/libnx/blob/master/nx/source/services/uart.c
 * BCM4356 bootstrap reference: https://github.com/DanilKhmyrov/windows-switch
 */
