"""Detector accuracy on synthetic scenes: stem+exact grid, and the full pipeline (demucs, beat_this).
Usage (from scripts/genre-lab, venv-s3):
  PYTHONPATH=src python scripts/detector_synth_eval.py <outdir> [bands|adtof] [mix|stem]
adtof does not tell open from closed hihat: truth hat+ohat are merged into "hat" for it."""
import sys, json, numpy as np, yaml
from pathlib import Path
sys.path.insert(0,"src")
from gplab.audio_io import load_mono
from gplab.adapters import drums as D
from gplab.grid import events_to_bars
from gplab.profile import bar_features
from gplab.analyze import analyze_track
from gplab.schema import read_bars
SR=44100; BPM=124.0; BARS=40
dd=Path(sys.argv[1]); T=json.load(open(dd/"truth.json"))
METHOD=sys.argv[2] if len(sys.argv)>2 else "bands"; INPUT=sys.argv[3] if len(sys.argv)>3 else "mix"
if METHOD=="adtof":
    for tr in T.values(): tr["hat"]=sorted(set(tr["hat"])|set(tr["ohat"])); tr["ohat"]=[]
R=["kick","snare","hat","ohat"]
def stats(bars,truth,label):
    print(f"-- {label}: {len(bars)} bars")
    feats=[bar_features(b) for b in bars]
    p={r:np.array([[f.masks[r]>>s&1 for s in range(16)] for f in feats],float).mean(0) for r in R}
    # best rotation by kick truth
    best=max(range(16),key=lambda k:sum(np.roll(p["kick"],-k)[s] for s in truth["kick"]))
    for r in R:
        q=np.roll(p[r],-best); tr=truth[r]; off=[s for s in range(16) if s not in tr]
        rec=np.mean([q[s] for s in tr]) if tr else float('nan')
        fp=np.mean([q[s] for s in off])
        print(f"  {r:6s} recall@truth {rec:5.2f}  FP@other {fp:5.2f}   min@truth {min([q[s] for s in tr],default=float('nan')):5.2f}  max@other {max(q[s] for s in off):5.2f}")
    return best
for n,tr in T.items():
    y=load_mono(dd/f"{n}_drums.wav",SR)
    ev=D.transcribe_bands(y,SR) if METHOD=="bands" else D.transcribe_adtof(dd/f"{n}_drums.wav")
    beats=np.array([0.2+i*60/BPM for i in range(BARS*4+1)]); db=beats[::4]
    stats(events_to_bars(ev,beats,db,src="s",variant="v"),tr,f"{n} drums-stem, exact grid (detector only)")
cfg=yaml.safe_load(open("config/pilot_house.yaml"))
for n,tr in T.items():
  for ext in ("wav","mp3"):
    out=dd/f"out_{METHOD}_{INPUT}_{n}_{ext}"
    row=dict(track_id=f"{n}{ext}",variant="v",path=f"{n}_mix.{ext}",duration=BARS*60/BPM*4)
    cfg2=dict(cfg); cfg2["segment"]=dict(start_frac=0.05,max_seconds=60); cfg2["drums_input"]=INPUT
    r=analyze_track(row,dd,out,cfg2,drums=METHOD,bass="simple")
    print(r)
    if r["status"]=="ok":
        stats(list(read_bars(out)),tr,f"{n} full mix .{ext}: demucs+beat_this+{METHOD} on {INPUT}")
