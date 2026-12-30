#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wreturn-type"
#define main original_device_reader_tests_main
#include "test_seqtrak_device_reader.cpp"
#undef main
#pragma GCC diagnostic pop

int main() {
  Reader reader({true, false, false, true, 0}, 0x1ffu);
  Fake device;
  assert(reader.request(0));
  unsigned now = 0;
  auto service = [&]() {
    reader.service(now, 1, true, true, true,
                   [&](Packet p) { return device.send(p); });
    device.deliver(reader, now++);
  };
  while (!reader.view() && now < 500) service();
  assert(reader.view());
  const auto revision = reader.view()->revision;
  assert(!reader.applyEdit(revision, 0, DeviceField::Gate, 1, 0, {}, 0));
  assert(!reader.applyEdit(revision, 0, DeviceField::Gate, 1, 0, {}, 121));
  assert(reader.applyEdit(revision, 0, DeviceField::Gate, 1, 0, {}, 1));
  while (!reader.editFinished() && now < 2000) service();
  assert(reader.editSucceeded());
  assert(reader.view());
  assert(reader.view()->raw[0][6] == 0 && reader.view()->raw[0][7] == 121);
  assert(device.changes == 1);
  std::puts("SEQTRAK fine gate transport PASS");
}
