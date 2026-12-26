// M5Stack 3.2.2 links TinyUSB's entire built-in device driver table even when
// the descriptor exports only MIDI/CDC. Decline the three interfaces we never
// advertise so the linker can omit their DMA buffers. Keep DFU runtime (reset
// to bootloader), CDC, MIDI and all host drivers intact. Remove the matching
// stub before adding MSC, NCM or an in-app DFU mode descriptor.
#if defined(ARDUINO_ARCH_ESP32) && !defined(GROOVEPUTER_BLE_PROBE)
#include <tusb.h>
extern "C" {
#define UNUSED_DEVICE_CLASS(name) \
    void name##_init(void) {} \
    bool name##_deinit(void) { return true; } \
    void name##_reset(uint8_t) {} \
    uint16_t name##_open(uint8_t, tusb_desc_interface_t const*, uint16_t) { return 0; } \
    bool name##_control_xfer_cb(uint8_t, uint8_t, tusb_control_request_t const*) { return false; }
UNUSED_DEVICE_CLASS(mscd)
UNUSED_DEVICE_CLASS(netd)
UNUSED_DEVICE_CLASS(dfu_moded)
#undef UNUSED_DEVICE_CLASS
bool mscd_xfer_cb(uint8_t, uint8_t, xfer_result_t, uint32_t) { return false; }
bool netd_xfer_cb(uint8_t, uint8_t, xfer_result_t, uint32_t) { return false; }
}
#endif
