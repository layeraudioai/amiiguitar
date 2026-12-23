/* Platform hooks for the unmodified JereDev controller protocol modules.
 * See the C files in vendor/switch-pro-port for exact upstream revision and license.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>
#include "esp_err.h"
#include "btstack_hid.h"
#include "nx_bt.h"
#include "guitar.h"
uint8_t port_identity[6];
atomic_bool port_connected;
void pc_control_poll(void) {}
esp_err_t pc_control_init(void) {return ESP_OK;}
void pc_control_connection(bool connected) {
    port_connected=connected;
    guitar_link(connected);
    app_log("Native Pro Controller HID %s",connected?"CONNECTED":"DISCONNECTED");
}
void hid_transport_send_input_report(const uint8_t *data,uint16_t len) {
    btstack_hid_send_input_report(data,len);
}
