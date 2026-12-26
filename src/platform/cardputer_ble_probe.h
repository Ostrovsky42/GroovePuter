#pragma once
// Diagnostic only. No MIDI forwarding or synth access from the radio task.
#include <cstddef>
#include <cstdint>
namespace GroovePuterBleProbe {
struct Counts {
    uint32_t on{}, off{}, cc{};
    uint8_t lastCc{}, lastValue{};
};
// Probe subset: a timestamp and an explicit three-byte message per event.
// Running status, SysEx and other message types are counted as unsupported.
inline bool decode(const uint8_t* data, size_t length, Counts& totals) {
    if (!data || length < 5 || (data[0] & 0xc0) != 0x80 || (length-1)%4) return false;
    Counts next = totals;
    for (size_t i = 1; i < length; i += 4) {
        if (!(data[i] & 0x80) || data[i+2] > 127 || data[i+3] > 127) return false;
        switch (data[i+1] & 0xf0) {
        case 0x80: ++next.off; break;
        case 0x90: if (data[i+3]) ++next.on; else ++next.off; break;
        case 0xb0: ++next.cc; next.lastCc = data[i+2]; next.lastValue = data[i+3]; break;
        default: return false;
        }
    }
    totals = next;
    return true;
}
}
#if defined(GROOVEPUTER_BLE_PROBE) && defined(ARDUINO)
#include <atomic>
#include <BLEDevice.h>
#include <BLE2902.h>
#include <esp_bt_main.h>
#include <esp_heap_caps.h>
namespace GroovePuterBleProbe {
inline constexpr char serviceUuid[] = "03b80e5a-ede8-4b33-a751-6ce34ec4c700";
inline constexpr char characteristicUuid[] = "7772e5db-3868-4112-a1a9-f2669d106bf3";
struct Sink final : BLECharacteristicCallbacks, BLEServerCallbacks {
    std::atomic<uint32_t> on{}, off{}, cc{}, last{}, unsupported{}, sessions{};
    std::atomic<bool> connected{false}, restart{false};
    void onConnect(BLEServer*) override { ++sessions; connected = true; }
    void onDisconnect(BLEServer*) override { connected = false; restart = true; }
    void onWrite(BLECharacteristic* value) override {
        Counts delta{};
        if (!decode(value->getData(),value->getLength(),delta)) { ++unsupported; return; }
        on += delta.on;
        off += delta.off;
        if (delta.cc) {
            last = (uint32_t(delta.lastCc) << 8) | delta.lastValue;
            cc += delta.cc;
        }
    }
};
inline void report(const char* phase, const Sink& sink) {
    const uint32_t caps = MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL;
    const uint32_t last = sink.last.load();
    Serial.printf("[BLE066] %s connected=%d sessions=%u on=%u off=%u cc=%u last=%u/%u unsupported=%u free=%u min=%u largest=%u loopStack=%u\n",
        phase, int(sink.connected.load()), unsigned(sink.sessions.load()), unsigned(sink.on.load()),
        unsigned(sink.off.load()), unsigned(sink.cc.load()), unsigned(last>>8), unsigned(last&255),
        unsigned(sink.unsupported.load()), unsigned(heap_caps_get_free_size(caps)),
        unsigned(heap_caps_get_minimum_free_size(caps)), unsigned(heap_caps_get_largest_free_block(caps)),
        unsigned(uxTaskGetStackHighWaterMark(nullptr)));
}
inline void service() {
    static Sink sink;
    static bool attempted = false, ready = false;
    static uint32_t previous = 0;
    if (!attempted) {
        attempted = true;
        report("before", sink);
        BLEDevice::init("GP066");
        if (esp_bluedroid_get_status() != ESP_BLUEDROID_STATUS_ENABLED) {
            report("init-failed", sink);
            return;
        }
        auto* server = BLEDevice::createServer();
        if (!server) { report("server-failed",sink); return; }
        server->setCallbacks(&sink);
        auto* midi = server->createService(serviceUuid);
        if (!midi) { report("service-failed",sink); return; }
        auto* rx = midi->createCharacteristic(characteristicUuid, BLECharacteristic::PROPERTY_READ |
            BLECharacteristic::PROPERTY_NOTIFY | BLECharacteristic::PROPERTY_WRITE_NR);
        if (!rx) { report("characteristic-failed",sink); return; }
        rx->addDescriptor(new BLE2902());
        rx->setCallbacks(&sink);
        midi->start();
        auto* adv = BLEDevice::getAdvertising();
        adv->addServiceUUID(serviceUuid);
        adv->setScanResponse(true);
        adv->start();
        ready = true;
        report("started",sink);
        previous = millis();
    }
    if (!ready) return;
    if (sink.restart.exchange(false)) BLEDevice::startAdvertising();
    const uint32_t now = millis();
    if (now-previous >= 5000) { previous = now; report("sample",sink); }
}
}
#endif
