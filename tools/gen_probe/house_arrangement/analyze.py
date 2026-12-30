import json
from collections import Counter,defaultdict
from pathlib import Path

root=Path('results')
def read(label):
    with open(root/(label+'.trace')) as f:
        for line in f:
            h=json.loads(line)
            if "n" not in h:continue  # untagged original exporter output after diagnostics
            yield h,[json.loads(next(f)) for _ in range(h['n'])]

def attacks(e):
    a=[]
    for i,n in enumerate(e or []):
        if i and n[5]&2 and n[0]==e[i-1][0]+1 and n[3]==e[i-1][3]:
            continue
        a.append((n[0],n[3]))
    return tuple(a)

def voice(b,k,mode='full'):
    v=b[k] or []
    if mode=='full':return tuple(map(tuple,v))
    if k=='drum_hits':return tuple((e[0],e[1]) for e in v)
    notes=attacks(v)
    return notes if mode=='notes' else tuple(n[0] for n in notes)
keys=['bass','lead','drum_hits']
def sig(b,mode='full'):
    return tuple(voice(b,k,mode) for k in keys)
def count(b):
    return sum(map(len,sig(b,'grid')))
def seam(a,b):
    d=Counter(joins=1)
    d['empty_before']=not count(a)
    d['empty_after']=not count(b)
    if b['drum_hits']:
        d['drum_entries']=1
        d['missing_one']=not any(e[:2]==[0,0] for e in b['drum_hits'])
    for k in keys[:2]:
        x,y=attacks(a[k]),attacks(b[k])
        if x and y:
            d[k+'_both']=1
            d[k+'_jump_gt12']=abs(x[-1][1]-y[0][1])>12
            d[k+'_last_first']=x[-1][0]==15 and y[0][0]==0
            end=max(n[1]*a['subticks_per_tick']+n[2] for n in a[k])
            gap=(a['ticks_per_bar']+b[k][0][1])*a['subticks_per_tick']-end
            d[k+'_overlap']=gap<0
    return d

def metrics(seq,src):
    d=Counter(cases=1,bars=len(seq))
    for mode in ['full','notes','grid']:
        s=[sig(b,mode) for b in seq]
        d[mode+'_unique']=len(set(s))
        d[mode+'_lag4']=sum(x==y for x,y in zip(s,s[4:]))
        d[mode+'_lag8']=sum(x==y for x,y in zip(s,s[8:]))
        d[mode+'_adjacent']=sum(x==y for x,y in zip(s,s[1:]))
        d[mode+'_copy4']=all(x==y for x,y in zip(s,s[4:])) if len(s)>4 else 0
    if len(seq)==4:
        moves=[]
        for i,(a,b) in enumerate(zip(src,seq)):
            x,y=(set(voice(bar,'lead','grid')) for bar in (a,b))
            if x!=y:
                moves.append(f"{i+1}:{sorted(n+1 for n in x-y)}->{sorted(n+1 for n in y-x)}")
        d['lead_move/'+','.join(moves)]=1
    d['silent']=sum(not count(b) for b in seq)
    d['attacks']=sum(count(b) for b in seq)
    for k in keys:
        d[k+'_rest']=sum(not b[k] for b in seq)
        d[k+'_attacks']=sum(len(voice(b,k,'grid')) for b in seq)
        for mode in ['full','grid','notes']:
            d[k+'_'+mode+'_same']=sum(voice(b,k,mode)==voice(src[i%4],k,mode) for i,b in enumerate(seq))
            d[k+'_'+mode+'_copy']=d[k+'_'+mode+'_same']==len(seq)
    for i,b in enumerate(seq):
        a=src[i%4]
        if sig(b)==sig(a):d['exact']+=1
        elif all(not b[k] or voice(a,k)==voice(b,k) for k in keys):d['mute_only']+=1
        elif sig(b,'grid')!=sig(a,'grid'):d['new_rhythm']+=1
        elif sig(b,'notes')!=sig(a,'notes'):d['pitch_only_grid_same']+=1
        else:d['expression_only']+=1
    return d

tot=defaultdict(Counter)
samples=[]
for strategy in ['legacy','graph']:
    cases=defaultdict(dict)
    for h,seq in read(strategy+"4"):
        key=(h['recipe'],h['attempt'])
        assert all(b['recipe_id']==key[0] and b['take']==key[1] and b['graph']==(strategy=='graph') for b in seq)
        assert h['name'] not in cases[key]
        cases[key][h['name']]=seq
    assert len(cases)==32
    for (recipe,k),v in cases.items():
        src=v['SOURCE']
        assert [sig(b) for b in v['AFTER']]==[sig(b) for b in src]
        assert len(v['GROW'])==12
        v['DEVELOP']=v['GROW'][4:8];v['BREAK']=v['GROW'][8:]
        v['SOURCE_DEVELOP8']=v['GROW'][:8]
        v['DEVELOP_BREAK8']=v['GROW'][4:]
        for name,seq in v.items():
            m=metrics(seq,src)
            if name in ['HOUSE32','MAIN16','MAIN8','CUSTOM24','CUSTOM28','BUILD20','DROP20','BREAK16']:
                assert m['exact']+m['mute_only']==len(seq)
            if name=='MAIN8':assert m['full_copy4']
            if name=='GROW_FORM32':
                assert all(not b[t] or any(voice(b,t)==voice(b0,t) for b0 in v['GROW'][:8]) for b in seq for t in keys)
            for group in ['',strategy+'/'+str(recipe)+'/']:
                tot[group+name].update(m)
                for i in range(0,len(seq),4):
                    tot[group+name+'/seam/'+str(i)].update(seam(seq[i-1],seq[i]))
                    tot[group+name+'/block/'+str(i)].update(metrics(seq[i:i+4],src))
            samples.append({'strategy':strategy,'recipe':recipe,'k':k,'path':name,**m})
assert tot['GROW']['cases']==64
for name in ['GROW','HOUSE32','GROW_FORM32']:
    for i in range(0,12 if name=='GROW' else 32,4):
        assert not tot[name+'/seam/'+str(i)]['missing_one']
for name in ['SOURCE_DEVELOP8','DEVELOP_BREAK8']:
    assert tot[name]['full_copy4']==0
assert tot['GROW_FORM32']['full_lag4'] < tot['HOUSE32']['full_lag4']
assert tot['GROW']['silent']==0
assert tot['DEVELOP']['lead_grid_copy']==0, 'Synth B rhythm repeated throughout DEVELOP'
assert tot['GROW/seam/8']['bass_last_first']==0, 'adjacent 16→1 bass attacks before BREAK'


(root/'report.json').write_text(json.dumps(tot,indent=2))
(root/'samples.json').write_text(json.dumps(samples,indent=2))
for name in ['SOURCE','DEVELOP','BREAK','SOURCE_DEVELOP8','DEVELOP_BREAK8','GROW','MAIN8','MAIN16','CUSTOM24','CUSTOM28','BUILD20','DROP20','BREAK16','HOUSE32','GROW_FORM32']:
    m=tot[name]
    print(name,*(f'{k}={m[k]}' for k in ['bars','full_unique','full_lag4','grid_lag4','full_copy4','exact','mute_only','new_rhythm','pitch_only_grid_same','expression_only','silent','bass_rest','lead_rest','drum_hits_rest','attacks']))
for name in ['DEVELOP','BREAK']:
    print(name,[(k,v) for k,v in tot[name].items() if '_copy' in k or '_attacks' in k or 'lead_move/' in k])
for name in ['GROW','HOUSE32','GROW_FORM32']:
    for i in range(0,12 if name=='GROW' else 32,4):
        d=tot[name+'/seam/'+str(i)]
        print(name,i,{k:v for k,v in d.items() if v})
