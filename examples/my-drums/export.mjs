// Build two synthetic inputs and run the offline editor's own JSON export.
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { runInNewContext } from 'node:vm';
import { crc32 } from 'node:zlib';

// Only execute the trusted, DOM-free script bundled with this example.
// Imported JSON and GPP are data, never JavaScript.
const html = readFileSync(new URL('GroovePuter-My-Drums.html', import.meta.url), 'utf8');
const source = html.match(/<script id="my-drums-codec">([\s\S]*?)<\/script>/);
if (!source) throw Error('Missing My Drums codec');
export const codec = runInNewContext(source[1] +
  '\n({blank, restoreBankPattern, sceneFrom, parseJson, parsePage, mix, toggleStep, exportScene})');

function firstScene() {
  const bar = codec.blank();
  function hit(v, i, vel, tim, accent = false, prb = 100, fx = 0, fxp = 0) {
    const voice = bar.v[v];
    voice.hit[i] = true;
    voice.accent[i] = accent;
    voice.vel[i] = vel;
    voice.tim[i] = tim;
    voice.prb[i] = prb;
    voice.fx[i] = fx;
    voice.fxp[i] = fxp;
  }
  hit(0, 0, 119, 0, true);
  hit(0, 6, 101, -3);
  hit(0, 10, 96, 2, false, 85);
  hit(1, 4, 113, 1, true, 100, 3, 4);
  hit(1, 12, 107, 0);
  // Distinct hats and timbres: taking these from the wrong input must fail.
  hit(2, 0, 55, 0);
  hit(3, 3, 64, 0);
  hit(6, 1, 99, 0);
  hit(5, 5, 82, 0);
  bar.rimPref = 1 << 1;
  bar.cym = 1 << 5;
  bar.grv = { sw: 0.25, hz: 0.125 };
  const scene = codec.sceneFrom([bar], 126);
  // Automation and synth material belong to the donor project, not the mix.
  scene.drumBanks[0][0].lanes = [
    { t: 1, n: [{ s: 2, v: 0.5, c: 0 }] },
    ...Array.from({ length: 3 }, () => ({ t: 255, n: [] }))
  ];
  scene.synthABanks[0][0][0].note = 45;
  return JSON.stringify(scene);
}

function secondPage() {
  // DX.13 PageFileHeaderV6 and payload (src/audio/pattern_paging.cpp).
  const page = Buffer.alloc(44 + 22816);
  page.write('GPPG');
  page.writeUInt16LE(6, 4);
  page.writeUInt16LE(44, 6);
  page.writeUInt32LE(22816, 8);
  const layout = [270185616, 1792, 1792, 19072, 32, 128, 7];
  layout.forEach((value, i) => page.writeUInt32LE(value, 16 + 4 * i));
  const drums = 44 + 2 * 1792;
  for (let i = 44; i < drums; i += 7) page.set([255, 0, 100, 0, 0, 0, 100], i);
  for (let i = 0; i < 16; ++i) {
    const base = drums + i * 1192;
    for (let n = 0; n < 128; ++n) page.set([0, 100, 0, 0, 0, 100], base + n * 6);
    for (let lane = 0; lane < 4; ++lane) page[base + 768 + 104 * lane] = 255;
    page.writeFloatLE(-1, base + 1184);
    page.writeFloatLE(-1, base + 1188);
  }
  for (let i = 0; i < 32; ++i) page.writeUInt32LE(i + 1, 44 + 22688 + 4 * i);

  // Use B8, the final slot, to catch stride and bank errors. Each tuple is
  // flags (hit, accent, Rim choice, Cymbal), velocity, timing, FX, param, chance.
  const b8 = drums + 15 * 1192;
  const step = (v, i, bytes) => page.set(bytes, b8 + (v * 16 + i) * 6);
  step(0, 3,  [1, 65, 0, 0, 0, 100]);
  step(1, 13, [1, 57, 0, 0, 0, 100]);
  step(2, 2,  [1, 76, -2, 0, 0, 100]);
  step(2, 6,  [3, 91, 3, 1, 2, 75]);
  step(2, 10, [1, 72, 0, 0, 0, 100]);
  step(2, 14, [1, 83, -1, 0, 0, 95]);
  step(3, 7,  [1, 88, 4, 0, 0, 100]);
  step(3, 15, [3, 97, -5, 0, 0, 80]);
  step(4, 9,  [0x41, 92, -4, 5, 3, 90]);
  step(5, 11, [0x83, 108, 2, 0, 0, 100]);
  step(6, 9,  [3, 67, -4, 0, 0, 100]);
  step(7, 12, [1, 81, 1, 0, 0, 100]);
  page.writeFloatLE(0.5, b8 + 1184);
  page.writeFloatLE(0, b8 + 1188);
  page.writeUInt32LE(crc32(page.subarray(44)), 12);
  return page.buffer;
}

export function inputs() {
  return { json: firstScene(), page: secondPage() };
}

function writeExample(name, data) {
  const file = new URL('generated/' + name, import.meta.url);
  try {
    writeFileSync(file, data, { flag: 'wx' });
  } catch (error) {
    if (error.code !== 'EEXIST') throw error;
    if (!readFileSync(file).equals(Buffer.from(data))) {
      throw Error('Refusing to overwrite a different file: ' + fileURLToPath(file));
    }
  }
  console.log(fileURLToPath(file));
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const { json, page } = inputs();
  const first = codec.parseJson(json);
  const second = codec.parsePage(page);
  const bar = codec.mix(first.patterns[0], second.patterns[15], new Set([0, 1]));
  const scene = codec.exportScene([bar], first.bpm);
  mkdirSync(new URL('generated/', import.meta.url), { recursive: true });
  writeExample('source-a.json', json);
  writeExample('page_01.gpp', new Uint8Array(page));
  writeExample('DRG1MIX01.json', scene);
}
