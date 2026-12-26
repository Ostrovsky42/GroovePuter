#if defined(ARDUINO_ARCH_ESP32) && !defined(GROOVEPUTER_BLE_PROBE)
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <esp_heap_caps.h>
#include <nvs_flash.h>
#include <new>
#include "cardputer_ble_midi.h"
#include "../midi/ble_midi_input.h"

namespace CardputerBle {
namespace {
constexpr char serviceUuid[] = "03b80e5a-ede8-4b33-a751-6ce34ec4c700";
constexpr char characteristicUuid[] = "7772e5db-3868-4112-a1a9-f2669d106bf3";
GroovePuterMidi::BleMidiInbox inbox;
bool requested = false, active = false, failed = false;
bool teardownFailed = false;
std::atomic<bool> accepting{false};
constexpr uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
struct Link final : NimBLEServerCallbacks {
    void onConnect(NimBLEServer*, NimBLEConnInfo&) override {
        if (accepting.load()) inbox.link(true);
    }
    void onDisconnect(NimBLEServer*, NimBLEConnInfo&, int) override { inbox.link(false); }
} linkCallbacks;
// Avoid a NimBLEAttValue copy and heap allocation on every write. Reads are
// always empty, so a client cannot read back another controller's last packet.
struct MidiCharacteristic final : NimBLECharacteristic {
    explicit MidiCharacteristic(NimBLEService* service)
        : NimBLECharacteristic(characteristicUuid, NIMBLE_PROPERTY::READ |
              NIMBLE_PROPERTY::NOTIFY | NIMBLE_PROPERTY::WRITE_NR | NIMBLE_PROPERTY::WRITE,
              GroovePuterMidi::BleMidiInbox::kMaxSize, service) {}
    void writeEvent(const uint8_t* bytes, uint16_t length, NimBLEConnInfo&) override {
        if (accepting.load()) inbox.receive(bytes, length, micros());
    }
};
void report(const char* state) {
    Serial.printf("[BLE] %s session=%u packets=%u drops=%u malformed=%u free=%u min=%u largest=%u\n",
        state, unsigned(inbox.session()), unsigned(inbox.packets.load()), unsigned(inbox.drops.load()),
        unsigned(inbox.malformed.load()), unsigned(heap_caps_get_free_size(caps)),
        unsigned(heap_caps_get_minimum_free_size(caps)), unsigned(heap_caps_get_largest_free_block(caps)));
}
// Only setup() and the UI/control loop access these samples. Never sample
// the heap in NimBLE callbacks, the MIDI dispatcher or the render task.
HeapSample samples[unsigned(Point::Count)]{};
Diagnostics snapshot;
Diagnostics measure(const char* stage, uint32_t required=0, uint32_t code=0) {
    return {stage, heap_caps_get_free_size(caps), heap_caps_get_largest_free_block(caps),
            heap_caps_get_minimum_free_size(caps), required, code, false};
}
bool reject(const char* stage, uint32_t required=0, uint32_t code=0) {
    snapshot = measure(stage,required,code);
    report(stage);
    return false;
}
bool start() {
    report("before");
    // NimBLE 2.6 waits for its host task without checking task creation.
    // Reject obvious starvation/fragmentation *before* controller startup.
    // These are screening limits, not a guarantee of available runtime heap.
    const auto before = measure("PRE FREE");
    samples[unsigned(Point::BeforeBle)] = {before.freeBytes,before.largest};
    samples[unsigned(Point::Nimble)] = {};
    constexpr uint32_t minBlock = CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE + 512u;
    if (before.freeBytes < 20480 || before.largest < minBlock) {
        snapshot = before;
        snapshot.required = 20480;
        if (before.freeBytes >= 20480) {
            snapshot.stage = "PRE BLOCK";
            snapshot.required = minBlock;
        }
        report(snapshot.stage);
        return false;
    }
    const auto nvs = nvs_flash_init();
    if (nvs != ESP_OK) return reject("NVS",0,uint32_t(nvs));
    const bool initialized = NimBLEDevice::init("GP75");
    capture(Point::Nimble);
    if (!initialized) return reject("NIMBLE INIT");
    if (heap_caps_get_free_size(caps) < 8192) return reject("POST FREE",8192);
    auto* server = NimBLEDevice::createServer();
    if (!server) return reject("SERVER");
    server->setCallbacks(&linkCallbacks, false);
    server->advertiseOnDisconnect(true);
    auto* svc = server->createService(serviceUuid);
    if (!svc) return reject("SERVICE");
    auto* characteristic = new (std::nothrow) MidiCharacteristic(svc);
    if (!characteristic) return reject("CHAR");
    svc->addCharacteristic(characteristic);
    if (!server->start()) return reject("GATT START");
    auto* adv = NimBLEDevice::getAdvertising();
    if (!adv) return reject("ADV OBJECT");
    adv->enableScanResponse(true);
    if (!adv->addServiceUUID(svc->getUUID())) return reject("ADV UUID");
    if (!adv->setName("GP75")) return reject("ADV NAME");
    accepting.store(true);
    return adv->start() || reject("ADV START");
}
bool stop() {
    // Reject radio writes before deinit, including any late callbacks from a
    // partial shutdown. Never create another server over a failed teardown.
    accepting.store(false);
    inbox.link(false);
    bool stopped = true;
    if (NimBLEDevice::isInitialized()) {
        auto* server = NimBLEDevice::getServer();
        if (server) server->advertiseOnDisconnect(false);
        stopped = NimBLEDevice::deinit(true);
    }
    inbox.link(false);
    teardownFailed = !stopped;
    return stopped;
}
} // namespace
void capture(Point point) {
    samples[unsigned(point)] = {heap_caps_get_free_size(caps),
                                heap_caps_get_largest_free_block(caps)};
}
HeapSample memory(Point point) { return samples[unsigned(point)]; }
uint32_t session() { return inbox.session(); }
void drain(GroovePuterMidi::MidiIoState& io, GroovePuterMidi::MidiInputQueue& queue) {
    inbox.drain(io, queue);
}
Diagnostics diagnostics() {
    if (!failed) return active ? measure(status()) : Diagnostics{};
    auto result = snapshot;
    result.reboot = teardownFailed;
    return result;
}
void toggle() { if (!teardownFailed) requested = !requested; }
const char* status() { return failed ? "ERROR" : !active ? "OFF" : session()&1u ? "ON" : "WAIT"; }
void service() {
    if (requested != active) {
        failed = false;
        if (requested) {
            active = start();
            if (!active) {
                requested = false;
                failed = true;
                stop();
            }
        } else {
            failed = !stop();
            if (failed) reject("DEINIT");
            active = false;
        }
        report(status());
    }
    static uint32_t last = 0;
    if (active && millis()-last >= 5000) { last = millis(); report(status()); }
}
}
#endif
