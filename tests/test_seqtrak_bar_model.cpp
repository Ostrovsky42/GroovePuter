#include "src/midi/seqtrak/bar_clipboard.h"
#include "src/midi/seqtrak/edit.h"
#include <cassert>
#include <cstdio>

using namespace seqtrak;

static std::array<uint8_t, 8> note(int tick, int pitch, int gate, int velocity = 100,
                                   int release = 64) {
  return {uint8_t(tick / 128), uint8_t(tick % 128), 0, uint8_t(pitch),
          uint8_t(velocity), uint8_t(release), uint8_t(gate / 128), uint8_t(gate % 128)};
}

int main() {
  Snapshot source{};
  source.usbGeneration = 9; source.revision = 4; source.project = 1;
  source.localPart = 0; source.globalPart = 7; source.slot = 2;
  source.steps = 32; source.count = 2;
  source.raw[0] = note(35, 60, 300, 99, 57);
  source.raw[1] = note(35, 64, 119, 80, 22);
  BarClipboard clip;
  assert(clip.copy(source, 0, 5, true) == BarClipboardError::Ok);
  assert(clip.count() == 2);
  Snapshot before = source;
  BarPastePreview transaction;
  assert(transaction.begin(clip, source, 1, 5, true) == BarClipboardError::Ok);
  assert(source.count == 2 && source.raw == before.raw);
  const Snapshot* result = transaction.get();
  assert(result && result->count == 4);
  assert(result->raw[2] == note(1955, 60, 300, 99, 57));
  assert(result->raw[3] == note(1955, 64, 119, 80, 22));
  assert(transaction.undo() && !transaction.get() && !transaction.undo());
  assert(transaction.redo() && transaction.get() && !transaction.redo());
  assert(transaction.undo() && transaction.redo());

  Snapshot changed = source;
  changed.revision++;
  Snapshot target{};
  assert(clip.previewPaste(changed, 1, 5, true, target) == BarClipboardError::StaleRevision);
  changed = source; changed.raw[0][3]++;
  assert(clip.previewPaste(changed, 1, 5, true, target) == BarClipboardError::StaleRevision);
  changed = source; changed.project++;
  assert(clip.previewPaste(changed, 1, 5, true, target) == BarClipboardError::DifferentContext);
  assert(clip.previewPaste(source, 0, 5, true, target) == BarClipboardError::DestinationOccupied);
  assert(clip.previewPaste(source, 2, 5, true, target) == BarClipboardError::IncompleteBar);
  assert(clip.previewPaste(source, 1, 0, false, target) == BarClipboardError::InvalidOrigin);

  changed = source; changed.raw[0] = note(1900, 60, 100);
  assert(clip.copy(changed, 0, 5, true) == BarClipboardError::CrossingBoundary);
  assert(!clip.valid());
  assert(clip.previewPaste(source, 1, 5, true, target) == BarClipboardError::EmptyClipboard);
  changed = source; changed.steps = 17;
  assert(clip.copy(changed, 1, 5, true) == BarClipboardError::IncompleteBar);

  assert(nextLengthPreset(17, 1) == 32);
  assert(nextLengthPreset(17, -1) == 16);
  assert(nextLengthPreset(128, 1) == 128);
  assert(nextLengthPreset(0, 1) == 0);
  assert(previewPatternLength(source, 16, 5) == LengthPreviewError::Ok);
  Frame lengthFrame{};
  assert(preparePatternLengthFrame(source, 32, 5, lengthFrame));
  assert(lengthFrame.size == 12 && lengthFrame.bytes[2] == 0x10);
  assert(lengthFrame.bytes[6] == 0x30 && lengthFrame.bytes[7] == 0x57);
  assert(lengthFrame.bytes[8] == 0x1a && lengthFrame.bytes[9] == 0 && lengthFrame.bytes[10] == 32);
  assert(preparePatternLengthFrame(source, 128, 5, lengthFrame));
  assert(lengthFrame.bytes[9] == 1 && lengthFrame.bytes[10] == 0);
  assert(!preparePatternLengthFrame(source, 0, 5, lengthFrame) && lengthFrame.size == 0);
  Snapshot verified = source;
  verified.steps = 64;
  assert(verifyPatternLengthSnapshot(source, verified, 64));
  ++verified.raw[0][4];
  assert(!verifyPatternLengthSnapshot(source, verified, 64));
  changed = source;
  changed.raw[0] = note(1805, 60, 121);  // crosses the new end by one tick
  changed.raw[1] = note(1925, 64, 120);  // starts exactly at the new end
  LengthImpact impact{};
  assert(previewPatternLength(changed, 16, 5, &impact) == LengthPreviewError::NoteOutsidePattern);
  assert(impact.removed == 1 && impact.shortened == 1);
  assert(!preparePatternLengthFrame(changed, 16, 5, lengthFrame) && lengthFrame.size == 0);
  assert(previewPatternLength(changed, 64, 5, &impact) == LengthPreviewError::Ok);
  assert(impact.removed == 0 && impact.shortened == 0);
  verified = source; verified.steps = 64; ++verified.slot;
  assert(!verifyPatternLengthSnapshot(source, verified, 64));
  verified = source; verified.steps = 64; ++verified.usbGeneration;
  assert(!verifyPatternLengthSnapshot(source, verified, 64));
  changed = source; changed.raw[1] = note(3830, 64, 200);
  assert(previewPatternLength(changed, 64, 5) == LengthPreviewError::Ok);
  assert(previewPatternLength(changed, 16, 5) == LengthPreviewError::NoteOutsidePattern);
  changed = source; changed.raw[1] = note(1900, 64, 200);
  assert(previewPatternLength(changed, 16, 5) == LengthPreviewError::NoteOutsidePattern);
  assert(previewPatternLength(source, 129, 5) == LengthPreviewError::InvalidLength);
  changed = source; changed.raw[0] = note(0, 60, 1);
  assert(previewPatternLength(changed, 64, 5) == LengthPreviewError::Ok);
  assert(previewPatternLength(changed, 16, 5) == LengthPreviewError::NoteOutsidePattern);
  changed = source; changed.raw[0] = note(3845, 60, 1);
  assert(previewPatternLength(changed, 16, 5) == LengthPreviewError::InvalidPattern);
  changed = source; changed.count = 127;
  for (unsigned i = 0; i < 127; ++i) changed.raw[i] = note(35, i, 1);
  assert(clip.copy(changed, 0, 5, true) == BarClipboardError::Ok);
  assert(clip.previewPaste(changed, 1, 5, true, target) == BarClipboardError::TooManyNotes);

  EditContext context{};
  context.projectKnown = context.stopped = context.originKnown = context.singleEditor = true;
  context.usbGeneration = source.usbGeneration;
  context.globalPart = source.globalPart; context.localPart = source.localPart;
  context.slot = source.slot; context.mode = source.mode; context.steps = source.steps;
  context.origin = 5; context.minGate = 1; context.maxGate = 16383;
  std::array<uint8_t, 8> fine{}, coarse{};
  assert(EditTransaction::previewDetailed(source, 0, EditField::Gate, 1, context, true,
                                           fine, {}, 1) == PreviewError::Ok);
  assert(fine == note(35, 60, 301, 99, 57));
  assert(EditTransaction::previewDetailed(source, 0, EditField::Gate, 1, context, true,
                                           coarse) == PreviewError::Ok);
  assert(coarse == note(35, 60, 420, 99, 57));
  assert(EditTransaction::previewDetailed(source, 0, EditField::Gate, 1, context, true,
                                           fine, {}, 0) == PreviewError::InvalidContext);
  std::puts("SEQTRAK bar, local preview, undo and gate step PASS");
}
