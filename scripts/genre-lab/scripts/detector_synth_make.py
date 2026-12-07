"""Synthetic House scenes with known drum truth (step sets), to measure the drum detector.
Usage (from scripts/genre-lab): python scripts/detector_synth_make.py <outdir>
Then: ffmpeg -i <outdir>/A_mix.wav -b:a 96k <outdir>/A_mix.mp3  (same for B, C)"""
import sys, json, wave
import numpy as np
from scipy.signal import butter, sosfilt
SR=44100; BPM=124.0; BARS=40
step=60/BPM/4; spb=step*16
rng=np.random.default_rng(7)
def hp(x,f): return sosfilt(butter(4,f,'hp',fs=SR,output='sos'),x)
def bp(x,lo,hi): return sosfilt(butter(4,[lo,hi],'bp',fs=SR,output='sos'),x)
def env(n,tau): return np.exp(-np.arange(n)/SR/tau)
def kick(v):
    n=int(.35*SR); t=np.arange(n)/SR
    f=45+90*np.exp(-t/0.03); ph=2*np.pi*np.cumsum(f)/SR
    return v*(np.sin(ph)*env(n,.12)+0.3*hp(rng.standard_normal(n),3000)*env(n,.004))
def snare(v):
    n=int(.25*SR); t=np.arange(n)/SR
    return v*(0.5*np.sin(2*np.pi*190*t)*env(n,.05)+0.8*bp(rng.standard_normal(n),1500,6000)*env(n,.08))
def clap(v):
    n=int(.25*SR); x=bp(rng.standard_normal(n),1000,5000)
    e=sum(np.exp(-np.clip(np.arange(n)/SR-d,0,None)/0.012)*(np.arange(n)/SR>=d) for d in (0,.01,.02))*0.3+env(n,.09)
    return v*x*e
def hat(v,open_=False):
    tau=.2 if open_ else .03; n=int((.5 if open_ else .12)*SR)
    return v*0.6*hp(rng.standard_normal(n),7500)*env(n,tau)
def bass(v,f0,dur):
    n=int(dur*SR); t=np.arange(n)/SR
    return v*0.7*(np.sin(2*np.pi*f0*t)+0.4*np.sin(4*np.pi*f0*t))*np.minimum(1,env(n,dur*1.5)*1.2)
def add(buf,x,pos):
    i=int(pos*SR); e=min(len(buf),i+len(x))
    if i<len(buf): buf[i:e]+=x[:e-i]
SCENES={
 "A":dict(kick=[0,4,8,12],snare=[4,12],hat=[3,7,11,15],ohat=[2,6,10,14],bass=[2,3,6,10,11,14],snr="clap"),
 "B":dict(kick=[0,4,8,12],snare=[4,12],hat=[0,2,4,6,8,10,12,14],ohat=[],bass=[0,3,6,8,11,14],snr="snare"),
 "C":dict(kick=[0,4,8,12],snare=[4,12],hat=[2,6,10,14],ohat=[],bass=[2,6,10,14],snr="clap"),
}
def render(name):
    S=SCENES[name]; L=int((BARS*spb+1)*SR)
    d=np.zeros(L); b=np.zeros(L); pad=np.zeros(L)
    for k in range(BARS):
        t0=k*spb+0.2
        for s in S["kick"]: add(d,kick(1.0),t0+s*step)
        for s in S["snare"]: add(d,(clap if S["snr"]=="clap" else snare)(0.8),t0+s*step)
        for s in S["hat"]: add(d,hat(0.5),t0+s*step)
        for s in S["ohat"]: add(d,hat(0.6,True),t0+s*step)
        for j,s in enumerate(S["bass"]): add(b,bass(0.7,[55,55,65.4,49][k//4%4],0.18),t0+s*step)
        # chord pad
        n=int(spb*SR); t=np.arange(n)/SR
        for f in ([220,277,330],[220,262,330],[196,247,294],[175,220,262])[k//4%4]:
            pad[int(t0*SR):int(t0*SR)+n]+=0.08*np.sign(np.sin(2*np.pi*f*t))*0.5
    return d,b,pad
def wav(path,x):
    x=x/ (np.abs(x).max()*1.05)
    with wave.open(path,'w') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes((x*32767).astype('<i2').tobytes())
out=sys.argv[1]
for n in SCENES:
    d,b,p=render(n)
    wav(f"{out}/{n}_drums.wav",d); wav(f"{out}/{n}_mix.wav",d+b+p)
json.dump(SCENES,open(f"{out}/truth.json","w"))
