#include "src/phrase/melody_bar_clipboard.h"
#include <cassert>
#include <cstdio>
#include <cstring>

int main() {
  using namespace MelodyBarClipboard;
  Buffer src{}, clip{}, out{};
  src.lengthTicks = 8 * kBar;
  src.count = 4;
  src.events[0] = {0, 80, 60, 90, 66, 3, 2, 5};
  src.events[1] = {0, 96, 64, 80, 77, 4, 3, 6};
  src.events[2] = {24, 32, 67, 70, 88, 1, 4, 7};
  src.events[3] = {384, 16, 72, 99, 100, 0, 0, 0};
  const Buffer old=src;
  assert(copy(src,0,clip)==Result::Ready && clip.count==3);
  assert(clip.events[0].note==60 && clip.events[1].note==64);
  assert(preparePaste(src,7,clip,out)==Result::Ready && out.count==7);
  assert(RuntimePhraseEdit::validate(out));
  assert(out.events[4].startTick==7*kBar && out.events[4].note==60);
  assert(out.events[5].note==64 && out.events[5].probability==77 && out.events[5].flags==4 && out.events[5].fxParam==6);
  assert(std::memcmp(&src,&old,sizeof(src))==0);
  const Buffer saved=out;
  src.events[3].startTick=383; src.events[3].durationSubticks=32;
  assert(copy(src,0,clip)==Result::CrossingBoundary);
  assert(preparePaste(src,1,clip,out)==Result::CrossingBoundary);
  assert(std::memcmp(&out,&saved,sizeof(out))==0);
  src=old; src.count=128;
  for (unsigned i=4;i<128;++i) src.events[i]={uint16_t(384+i),16,60,100,100,0,0,0};
  assert(preparePaste(src,7,clip,out)==Result::Full);
  assert(std::memcmp(&out,&saved,sizeof(out))==0);
  assert(preparePaste(old,8,clip,out)==Result::InvalidBar);
  assert(copy(old,0,const_cast<Buffer&>(old))==Result::Invalid);
  std::puts("local melody chord bar clipboard PASS");
}
