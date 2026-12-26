// Host fault injection for the production BLE startup state machine.
// Only hardware dependencies are faked. No timing or radio claims.
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
static uint32_t freeNow=8952, biggest=7668, afterInit=8192;
static int nvsError=0, starts=0;
static bool initOk=true, deinitOk=true, advOk=true;
constexpr uint32_t MALLOC_CAP_INTERNAL=1, MALLOC_CAP_8BIT=2, ESP_OK=0;
constexpr unsigned CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE=4096;
uint32_t heap_caps_get_free_size(uint32_t c){ assert(c==3); return freeNow; }
uint32_t heap_caps_get_largest_free_block(uint32_t c){ assert(c==3); return biggest; }
uint32_t heap_caps_get_minimum_free_size(uint32_t){ return 2748; }
int nvs_flash_init(){return nvsError;}
uint32_t micros(){return 100;}
uint32_t millis(){return 100;}
struct {void printf(const char*,...) {}} Serial;
struct NimBLEConnInfo {};
struct NimBLEServer;
struct NimBLEServerCallbacks {
  virtual void onConnect(NimBLEServer*,NimBLEConnInfo&)=0;
  virtual void onDisconnect(NimBLEServer*,NimBLEConnInfo&,int)=0;
};
namespace NIMBLE_PROPERTY { enum { READ=1, NOTIFY=2, WRITE_NR=4, WRITE=8 }; }
struct NimBLEService;
struct NimBLECharacteristic {
  NimBLECharacteristic(const char* id,int flags,int len,NimBLEService*) {
    assert(!std::strcmp(id,"7772e5db-3868-4112-a1a9-f2669d106bf3") && flags==15 && len==64);
  }
  virtual ~NimBLECharacteristic()=default;
  virtual void writeEvent(const uint8_t*,uint16_t,NimBLEConnInfo&)=0;
};
struct NimBLEService {
  NimBLECharacteristic* input{};
  void addCharacteristic(NimBLECharacteristic* c) {assert(!input); input=c;}
  const char* getUUID(){return "03b80e5a-ede8-4b33-a751-6ce34ec4c700";}
};
struct NimBLEServer {
  NimBLEServerCallbacks* callback{};
  NimBLEService midi;
  void setCallbacks(NimBLEServerCallbacks* cb,bool own){assert(!own);callback=cb;}
  void advertiseOnDisconnect(bool){}
  NimBLEService* createService(const char* uuid) {
    assert(!std::strcmp(uuid,midi.getUUID()));
    return &midi;
  }
  bool start(){return true;}
} server;
struct Advertising {
  void enableScanResponse(bool on){assert(on);}
  bool addServiceUUID(const char* s){return !std::strcmp(s,server.midi.getUUID());}
  bool setName(const char* s){return !std::strcmp(s,"GP75");}
  bool start(){return advOk;}
} advertising;
namespace NimBLEDevice {
  bool initialized=false;
  bool isInitialized(){return initialized;}
  bool init(const char* s){
    assert(!std::strcmp(s,"GP75"));
    ++starts; freeNow=afterInit;
    return initialized=initOk;
  }
  bool deinit(bool all) {
    assert(all);
    delete server.midi.input;
    server.midi.input=nullptr;
    initialized=!deinitOk;
    freeNow=50000;
    return deinitOk;
  }
  NimBLEServer* getServer(){return &server;}
  NimBLEServer* createServer(){return &server;}
  Advertising* getAdvertising(){return &advertising;}
}
#include "src/platform/cardputer_ble_midi.cpp"

int main(){
  using namespace CardputerBle;
  auto press=[](){ toggle(); service(); };
  auto stage=[](const char* name){
    auto d=diagnostics();
    assert(d.stage && !std::strcmp(d.stage,name));
    std::printf("Mock stage %-12s FREE=%u need=%u\n",name,d.freeBytes,d.required);
  };
  assert(!memory(Point::BeforeBle).available() && !diagnostics().stage);
  capture(Point::Ready);
  press(); stage("PRE FREE");
  assert(memory(Point::Ready).freeBytes==8952 && memory(Point::BeforeBle).largest==7668);
  assert(diagnostics().required==20480 && !starts && !memory(Point::Nimble).available());
  freeNow=20480; biggest=4607;
  press(); stage("PRE BLOCK");
  assert(diagnostics().required==4608 && !starts);
  biggest=4608; nvsError=0x110d;
  press(); stage("NVS"); assert(diagnostics().code==0x110d && !starts);
  nvsError=0; initOk=false;
  press(); stage("NIMBLE INIT"); assert(starts==1);
  initOk=true; freeNow=50000; afterInit=0;
  press(); stage("POST FREE");
  assert(memory(Point::Nimble).available() && memory(Point::Nimble).freeBytes==0);
  assert(freeNow==50000 && diagnostics().freeBytes==0 && diagnostics().required==8192);
  afterInit=8191;
  press(); stage("POST FREE");
  afterInit=8192; advOk=false;
  press(); stage("ADV START");
  assert(!NimBLEDevice::initialized);
  advOk=true;
  press(); stage("WAIT");
  assert(memory(Point::BeforeBle).freeBytes==50000 && memory(Point::Nimble).freeBytes==8192);
  NimBLEConnInfo peer;
  server.callback->onConnect(&server,peer); stage("ON");
  server.callback->onDisconnect(&server,peer,0); stage("WAIT");
  press(); assert(!std::strcmp(status(),"OFF"));
  freeNow=20479;
  press(); stage("PRE FREE"); assert(!memory(Point::Nimble).available());
  freeNow=50000;
  press(); stage("WAIT");
  deinitOk=false;
  press(); stage("DEINIT"); assert(diagnostics().reboot);
  const int attempts=starts;
  press(); assert(attempts==starts);
  puts("PASS simulated BLE allocation limits, retry, failure snapshots, WAIT/ON, failed shutdown");
}
