"""Compare two engine binaries built by run_house_compat_tests.sh in a temporary directory."""
from pathlib import Path
from tempfile import mkdtemp
import json, subprocess, shutil, hashlib
root = Path(mkdtemp(prefix="compat-", dir=Path.cwd())).resolve()
print(root, flush=True)
def compare(x,y,path=""):
    if isinstance(x,dict) and isinstance(y,dict):
        for key in sorted(set(x)|set(y)):
            if key not in x or key not in y: yield path+"/"+key, "missing key"
            else: yield from compare(x[key],y[key],path+"/"+key)
    elif isinstance(x,list) and isinstance(y,list):
        if len(x)!=len(y): yield path, "length",len(x),len(y)
        for i,(a,b) in enumerate(zip(x,y)): yield from compare(a,b,path+"/"+str(i))
    elif x!=y or type(x)!=type(y): yield path,x,y
def digest(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()
summary=[]
for variant in ("canonical", "defaults"):
  for recipe in (0,22):
    for graph in (0,1,2):
        name=f"{variant}-house-{recipe}-{('legacy','graph','auto')[graph]}"
        old=root/name/'original'
        new=root/name/'candidate'
        old.mkdir(parents=True)
        def run(binary,action,cwd):
            with (old.parent/f"{binary}-{action}.log").open("w") as log:
                subprocess.run([Path.cwd()/binary,action,name,str(recipe),str(graph)],cwd=cwd,stdout=log,stderr=subprocess.STDOUT,check=True)
        run("old","write",old)
        control=root/name/'control'
        shutil.copytree(old,control)
        run("old","resave",control)
        shutil.copytree(old,new)
        run("new","resave",new)
        run("new","reload",new)
        run("old","reload",new)
        a,b=old/(name+".json"),new/(name+".json")
        diffs=list(compare(json.loads(a.read_bytes()),json.loads(b.read_bytes())))
        assert digest(control/(name+".json"))==digest(b), "candidate differs from baseline resave"
        assert digest(control/"grooveputer_scene_name.txt")==digest(new/"grooveputer_scene_name.txt")
        for page in control.rglob("*.gpp"):
            assert digest(page)==digest(new/page.relative_to(control))
        melodies=list(old.rglob('*.gpml'))
        assert len(melodies)==2 and all(digest(f)==digest(new/f.relative_to(old)) for f in melodies)
        result=dict(project=name,control_sha256=digest(control/(name+".json")),original_sha256=digest(a),candidate_sha256=digest(b),changed=len(diffs),examples=diffs[:12],melodies=len(melodies))
        summary.append(result)
        print(result,flush=True)
(root/'summary.json').write_text(json.dumps(summary,indent=2)+'\n')
assert not any(s["changed"] for s in summary if s["project"].startswith("canonical"))
