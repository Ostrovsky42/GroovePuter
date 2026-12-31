import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { test } from 'node:test';
import { crc32 } from 'node:zlib';

const example = new URL('../examples/my-drums/', import.meta.url);
const read = name => readFileSync(new URL(name, example));
const script = new URL('export.mjs', example);

function runExport() {
  const result = spawnSync(process.execPath, ['export.mjs'], { cwd: example, encoding: 'utf8' });
  assert.equal(result.status, 0, result.stderr);
  return read('generated/DRG1MIX01.json');
}

test('Perc 1 off and back on restores both layers and their fields', async () => {
  const { codec, inputs } = await import(script);
  const bar = codec.parsePage(inputs().page).patterns[15];
  const before = codec.exportScene([bar], 126);
  codec.toggleStep(bar, 5, 9);
  assert(!bar.v[4].hit[9] && !bar.v[6].hit[9]);
  codec.toggleStep(bar, 5, 9);
  assert.equal(codec.exportScene([bar], 126), before);
});

// Hand-scored events, never derived from either input or from the browser codec.
function checkEvents(pattern, rows) {
  const hits = new Map(rows.map(([voice, step, ...fields]) => [voice * 16 + step, fields]));
  assert.equal(hits.size, rows.length);
  assert.equal(pattern.v.length, 8);
  const keys = ['hit', 'accent', 'vel', 'tim', 'fx', 'fxp', 'prb'];
  for (const [index, voice] of pattern.v.entries()) {
    for (const key of keys) assert.equal(voice[key].length, 16);
    for (let step = 0; step < 16; ++step) {
      const fields = hits.get(index * 16 + step);
      const expected = fields
        ? [true, Boolean(fields[0]), ...fields.slice(1)]
        : [false, false, 100, 0, 0, 0, 100];
      assert.deepEqual(keys.map(key => voice[key][step]), expected,
        'voice ' + index + ', step ' + step);
    }
  }
}

test('the real exporter writes a repeatable one-bar A1 scene with exact step data', async () => {
  const file = runExport();
  assert.deepEqual(runExport(), file);
  // Reopen the two files a musician would select, including the last GPP slot.
  const { codec } = await import(script);
  const first = codec.parseJson(read('generated/source-a.json').toString());
  const second = codec.parsePage(Uint8Array.from(read('generated/page_01.gpp')).buffer);
  const mixed = codec.mix(first.patterns[0], second.patterns[15], new Set([0, 1]));
  assert.equal(file.toString(), codec.exportScene([mixed], first.bpm));
  const scene = JSON.parse(file);
  const rows = read('expected.tsv').toString().trim().split('\n').slice(1)
    .map(row => row.split('\t').map(Number));
  assert.equal(rows.length, 15);
  assert.deepEqual(scene.drumBanks.map(bank => bank.length), [8, 8]);
  const [bar, ...other] = scene.drumBanks.flat();
  checkEvents(bar, rows);
  for (const empty of other) checkEvents(empty, []);
  assert.equal(bar.rimPref, 0x0200);
  assert.equal(bar.cym, 0x0800);
  assert.deepEqual(bar.grv, { sw: 0.25, hz: 0.125 });
  assert.ok(scene.drumBanks.flat().every(p => !('lanes' in p)));
  assert.equal(scene.state.bpm, 126);
  assert.equal(scene.state.drumEngine, '808');
  assert.equal(scene.state.drumBankIndex, 0);
  assert.equal(scene.state.drumPatternIndex, 0);
  assert.equal(scene.state.songMode, false);
  assert.deepEqual(scene.songs[0], {
    length: 1, positions: [{ a: -1, b: -1, drums: 0, voice: -1 }], reverse: false
  });
  for (const banks of [scene.synthABanks, scene.synthBBanks]) {
    assert.deepEqual(banks.map(bank => bank.length), [8, 8]);
    for (const pattern of banks.flat()) {
      assert.equal(pattern.length, 16);
      assert.ok(pattern.every(step => step.note === -1));
    }
  }
});

test('JSON: reject damaged input; changing lock selection changes the actual serialized bar', async () => {
  const { codec, inputs } = await import(script);
  const { json, page } = inputs();
  const first = codec.parseJson('\uFEFF' + json);
  const a = first.patterns[0];
  const b = codec.parsePage(page).patterns[15];
  const source = JSON.stringify([a, b]);
  const mix = codec.mix(a, b, new Set([0, 1]));
  const serialized = codec.exportScene([mix], first.bpm);
  const output = JSON.parse(serialized).drumBanks[0][0];
  assert.deepEqual(codec.parseJson(serialized).patterns[0], mix);
  assert.notDeepEqual(a.v[0].hit, b.v[0].hit);
  assert.notDeepEqual(a.v[1].hit, b.v[1].hit);
  assert.notDeepEqual(a.v[2].hit, b.v[2].hit);
  assert.notDeepEqual(a.v[3].hit, b.v[3].hit);
  assert.deepEqual(output, JSON.parse(JSON.stringify(mix)));
  assert.throws(() => codec.exportScene([], 126));
  assert.throws(() => codec.exportScene(Array(17).fill(a), 126));
  assert.throws(() => codec.exportScene([a], 251));
  const unlocked = codec.mix(a, b, new Set());
  assert.deepEqual(unlocked, b);
  const other = JSON.parse(codec.exportScene([unlocked], first.bpm)).drumBanks[0][0];
  for (const v of [0, 1]) assert.notDeepEqual(other.v[v], output.v[v]);
  for (const v of [2, 3, 4, 5, 6, 7]) assert.deepEqual(other.v[v], output.v[v]);
  assert.equal(other.grv.sw, 0.5);
  assert.equal(output.grv.sw, 0.25);
  const locked = codec.mix(a, b, new Set([5, 6]));
  assert.deepEqual([locked.rimPref, locked.cym], [a.rimPref, a.cym]);
  for (const voice of [4, 5, 6]) assert.deepEqual(locked.v[voice], a.v[voice]);
  const blank = codec.blank();
  const cleared = codec.mix(a, blank, new Set([0, 1]));
  assert.equal(cleared.cym, undefined);
  assert.equal(cleared.rimPref, undefined);
  mix.v[0].vel[0] = mix.v[2].vel[2] = 0;
  assert.equal(JSON.stringify([a, b]), source);
  assert.throws(() => codec.parseJson(json.slice(0, -1)));
  for (const damage of [
    s => s.drumBanks.pop(),
    s => s.drumBanks[1].pop(),
    s => s.drumBanks[0][0].v.pop(),
    s => s.drumBanks[0][0].v[0].hit.pop(),
    s => { s.drumBanks[0][0].v[1].prb[0] = 101; },
    s => { s.drumBanks[0][0].v[2].tim[0] = -24; },
    s => { s.drumBanks[0][0].cym = 65536; }
  ]) {
    const scene = JSON.parse(json);
    damage(scene);
    assert.throws(() => codec.parseJson(JSON.stringify(scene)));
  }
});

test('GPP v6: independent CRC, exact length, layout and slot kinds', async () => {
  const { codec, inputs } = await import(script);
  const { page } = inputs();
  const bytes = Buffer.from(page);
  assert.equal(bytes.length, 22860);
  assert.equal(bytes.readUInt32LE(12), crc32(bytes.subarray(44)));
  const patterns = codec.parsePage(page).patterns;
  assert.equal(patterns.length, 16);
  assert.equal(patterns[15].v[4].tim[9], -4);
  assert.equal(patterns[15].v[6].hit[9], true);
  assert.equal(patterns[15].grv.sw, 0.5);
  const extra = new Uint8Array(22861);
  extra.set(bytes);
  assert.throws(() => codec.parsePage(extra.buffer));
  for (const n of [0, 43, 44, 9000, 22859]) {
    assert.throws(() => codec.parsePage(page.slice(0, n)));
  }
  for (const offset of [0, 4, 6, 8, 16, 20, 24, 28, 32, 36, 12, 44, 5000, 22859]) {
    const corrupt = page.slice(0);
    new Uint8Array(corrupt)[offset] ^= 1;
    assert.throws(() => codec.parsePage(corrupt), 'corrupt byte ' + offset);
  }
  // Generation lives in the header, outside the payload covered by CRC.
  bytes.writeUInt32LE(99, 40);
  assert.deepEqual(codec.parsePage(page).patterns, patterns);
  bytes[44 + 22656] = 2;
  bytes.writeUInt32LE(crc32(bytes.subarray(44)), 12);
  assert.throws(() => codec.parsePage(page));
});

test('local draft reload restores both muted Perc 1 layers without leaking editor state to DX.13',async ()=>{
  const { codec } = await import(script);
  const p=codec.blank();
  p.v[0].hit[0]=p.v[4].hit[9]=p.v[6].hit[9]=true;
  p.rimPref=1<<9;
  codec.toggleStep(p,5,9);
  const [loaded]=JSON.parse(JSON.stringify({bank:[p],bpm:120})).bank.map(codec.restoreBankPattern);
  const scene=JSON.parse(codec.exportScene([loaded],120));
  assert.equal(scene.drumBanks[0][0].midOff,undefined);
  assert.equal(scene.drumBanks[0][0].rimOff,undefined);
  assert.equal(loaded.v[4].hit[9],false);
  assert.equal(loaded.v[6].hit[9],false);
  codec.toggleStep(loaded,5,9);
  assert.equal(loaded.v[4].hit[9],true);
  assert.equal(loaded.v[6].hit[9],true);
});
