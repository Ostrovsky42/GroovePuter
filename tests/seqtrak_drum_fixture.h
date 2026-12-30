#pragma once
#include "src/midi/seqtrak/reader.h"
#include <cassert>

// A USB-MIDI peer for the drum view. Reject every Parameter Change, wrong
// lane, wrong step and missing type check at the transport boundary.
struct DrumPeer {
  enum class Fault { None, Silence, Type, Retyped, Project, Slot, Length, Malformed, Play };
  Fault fault{};
  seqtrak::Assembler assembler{0};
  unsigned lane{}, length{16}, projectReads{}, slots{}, lengths{}, types{}, steps{}, requests{};
  uint32_t now{};
  bool empty{}, fourOnFloor{};
  void pump(seqtrak::Reader& reader, bool connected=true) {
    seqtrak::Frame reply{};
    reader.service(now, 1, connected, true, true, [&](seqtrak::Packet packet) {
      using namespace seqtrak;
      if (assembler.consume(packet)!=AssembleResult::Complete) return true;
      const seqtrak::Frame f=assembler.frame();
      assert(f.size==10 && f.bytes[0]==0xf0 && f.bytes[1]==0x43 && f.bytes[2]==0x30 &&
             f.bytes[3]==0x7f && f.bytes[4]==0x1c && f.bytes[5]==0x0c && f.bytes[9]==0xf7);
      ++requests;
      const unsigned h=f.bytes[6], m=f.bytes[7], l=f.bytes[8];
      reply=f; reply.bytes[2]=0x10; reply.size=9;
      auto data=[&](unsigned b) { reply.bytes[reply.size++]=static_cast<uint8_t>(b); };
      if (h==1 && m==0x10 && l==0x20) data(fault==Fault::Play ? 1 : 0);
      else if (h==1 && m==0x10 && l==0x15) {
        ++projectReads; data(fault==Fault::Project && projectReads==2 ? 3 : 2);
      } else if (h==0x30 && m==0x40 && l==0x79) data(1);
      else if (h==1 && m==0x10+lane && l==0x3c) {
        ++types;
        data(fault==Fault::Type || (fault==Fault::Retyped && types==2) ? 0 : 1);
      } else if (h==0x30 && m==0x50+lane && l==0x0f) {
        ++slots; data(fault==Fault::Slot && slots==2 ? 0 : 1);
      } else if (h==0x30 && m==0x50+lane && l==0x18) {
        ++lengths;
        const auto n=fault==Fault::Length && lengths==2 ? 8 : length;
        data(n/128); data(n%128);
      } else {
        assert(h==0x70 && m==(0x40|lane) && l==steps && l<length && types==1);
        ++steps;
        if (fault==Fault::Silence && l==1) { reply={}; return true; }
        if (fourOnFloor && l%4==0) {
          data(60); data(l%16==0 ? 118 : 90); data(0); data(60); data(0); data(120);
        } else if (!empty && !fourOnFloor && (l==0 || l==length-1)) {
          for (auto value : {60,100,2,58,1,112}) data(value);
          if (fault==Fault::Malformed) data(0);
        }
      }
      data(0xf7);
      return true;
    });
    for (unsigned i=0; i<reply.size; i+=3) {
      unsigned n=reply.size-i;
      seqtrak::Packet packet{};
      packet.bytes[0]=n>3 ? 4 : 4+n;
      for (unsigned j=0;j<n && j<3;++j) packet.bytes[1+j]=reply.bytes[i+j];
      if (reader.engaged()) reader.receive(packet,now,1);  // dispatcher gate
    }
    ++now;
  }
  void finish(seqtrak::Reader& reader) {
    for (unsigned i=0; i<3000 && reader.status()==seqtrak::SessionState::Reading; ++i) pump(reader);
    assert(reader.status()!=seqtrak::SessionState::Reading);
  }
};
