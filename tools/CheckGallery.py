"""Check real game-thread poses and render a local, offline contact sheet browser."""
from pathlib import Path
import csv
import re
import json
import sys

import cv2
import numpy as np

project = Path(__file__).resolve().parents[1]
saved = project / "apps/Companion.Unreal/Saved"
out = project / "artifacts/gallery-review"
out.mkdir(exist_ok=True)
source = (saved / "Gallery/library.tsv").read_text(encoding="utf-8-sig").splitlines()
labels = [line.split("\t")[2:] for line in source if line.startswith("M\t")]
models = {row[1]: row[2:] for row in map(lambda line: line.split("\t"), source) if row[0] == "A"}
assert len(labels) == 204
for entry in models.values():
    if re.fullmatch(r"(avatars?_)?[a-fA-F0-9]{24,}",entry[1]):
        entry[1]="Custom avatar"
    elif entry[1]=="VRM1_Constraint_Twist_Sample":
        entry[1]="VRM Sample"
    elif entry[1]=="CompanionWalk":
        entry[1]="Companion Walk"
results = []
issues = []


def frame(s):
    return cv2.add(s[:, :, :3], cv2.cvtColor(185 - (s[:, :, 3].astype(np.uint16) * 185 // 255).astype(np.uint8),
                                             cv2.COLOR_GRAY2BGR))


def test(avatar):
    d = saved / "RigReview" / avatar
    r = np.genfromtxt(d/"poses.csv", names=True, delimiter=",").view(np.recarray)
    assert all(np.isfinite(r[key]).all() for key in r.dtype.names)
    assert np.array_equal(r.frame, np.arange(len(r)))
    assert set(r.order) == set(range(-1, 409))
    s = np.memmap(d/"samples.bgra", np.uint8, mode="r").reshape(-1, 192, 192, 4)
    assert np.array_equal(r.image[r.image >= 0], np.arange(len(s)))
    # Check the whole strip, including warm-up boundaries of the second pass.
    for start in range(0,len(s),96):
        opacity = s[start:start+96, :, :, 3]
        live = r[r.image >= 0].order[start:start+96] >= 0
        assert (np.count_nonzero(opacity[live] > 70, axis=(1, 2)) > 350).all(), (avatar, start, "empty")
    cut_peak, clip_peak = 0, 0
    rows = {}
    total_images = int(np.sum((r.order >= 0) & (r.image >= 0)))
    for k in range(204):
        full = r[r.order == k]
        active = full[full.active == k]
        assert len(active) and np.all(np.diff(active.frame) == 1)
        assert active[0].elapsed == 0 and abs(len(active)/24-active[0].span) <= .042
        assert full[-1].active == -1
        prior = r[(r.order >= 204) & (r.order < 408) & (r.active == k)]
        assert len(prior) and np.all(np.diff(prior.frame) == 1)
        switch = r[r["from"] == k]
        assert len(switch) and switch[0].frame == prior[-1].frame+1 and switch[0].active != k
        assert abs(len(prior)/24-prior[0].span*.5) <= .042
        dest = int(switch[0].wanted)
        assert dest != k and np.any(switch.active == dest)
        started = switch.frame[switch.active == dest][0]
        edge = switch[switch.frame <= started + 12]
        selected = [full[full.image >= 0], prior[prior.image >= 0][-1:], switch[switch.image >= 0]]
        assert all(len(x) for x in selected)
        pictures = np.concatenate([x.image for x in selected]).astype(int)
        samples = s[pictures]
        alpha = samples[:, :, :, 3]
        border = np.max(np.stack([alpha[:,0], alpha[:,-1], alpha[:,:,0], alpha[:,:,-1]]),axis=(0,2))
        hits = int(np.count_nonzero(border > 64))
        clip_peak = max(clip_peak, float(full.hips.max()))
        cut_peak = max(cut_peak, float(edge.hips.max()))
        angles = max(float(full.step.max()), float(switch.step.max()))
        if angles > 33 or edge.hips.max() > .09 or full.hips.max() > .09 or hits:
            issues.append((avatar, k, round(angles, 1), round(float(full.hips.max()), 4),
                           round(float(edge.hips.max()), 4), hits))
        grid = []
        for idx, frames in enumerate(selected):
            if idx == 1:
                continue
            if idx == 2:
                frames = np.concatenate([selected[1], frames]).view(np.recarray)
            if idx == 0 and len(frames)>8:
                frames = frames[np.linspace(0,len(frames)-1,8).astype(int)]
            tiles = []
            for t in frames:
                tile = frame(s[int(t.image)])
                cv2.rectangle(tile,(0,192-17),(56,191),(53,42,37),-1)
                stamp = float(t.frame - (switch[0].frame if idx else active[0].frame))/24
                cv2.putText(tile, f"{stamp:+.2f}s", (3,187), 0, .36,(255,248,228),1,cv2.LINE_AA)
                tiles.append(tile)
            grid.append(tiles)
        width = max(map(len,grid))
        blank = np.full((192,192,3), (47,36,32), np.uint8)
        name = f"{avatar}-{k:03}.jpg"
        sheet = np.vstack([np.hstack(line+[blank]*(width-len(line))) for line in grid])
        if not cv2.imwrite(str(out/name),sheet,[cv2.IMWRITE_JPEG_QUALITY,90]):
            raise IOError(out/name)
        rows[k] = dict(avatar=avatar, index=k, group=labels[k][0], title=labels[k][1], target=labels[dest][1],
                       seconds=round(float(active[0].span),2), cut=round(len(prior)/24,2),
                       delay=round((started-switch[0].frame)/24,2), angle=round(float(edge.step.max()),2),
                       hips=round(float(edge.hips.max()*100),2), full_hips=round(float(full.hips.max()*100),2),
                       touches=hits, sheet=name)
    print(avatar, "frames", len(r), "samples", total_images, "full", round(clip_peak,4),
          "cut", round(cut_peak,4), "interruption angle",max(x['angle'] for x in rows.values()))
    results.extend(rows.values())


for key in sys.argv[1:] or models:
    if len(key) != 8 or any(char not in '0123456789ABCDEF' for char in key):
        raise ValueError('Choose a valid avatar ID')
    models.setdefault(key, ['VRM', 'Test fixture'])
    test(key)
with (out/"coverage.csv").open("w",encoding="utf-8-sig",newline="") as f:
    writer = csv.DictWriter(f,fieldnames=results[0].keys())
    writer.writeheader()
    writer.writerows(results)
print("Review flags (model, clip, angle, full hip step, cut hip step, edge touches)", len(issues))
print(*issues[:35], sep="\n")
payload = json.dumps(dict(models=models, rows=results), ensure_ascii=True).replace("<","\\u003c")
page = """<!doctype html>
<html lang="en"><meta charset="UTF-8"><title>Companion · Motion review</title><link rel="icon" href="../../apps/Companion.Core/Companion.png">
<style>
body{background:#181622;color:#faf9ff;font:16px Segoe UI,sans-serif;margin:3% auto;width:min(94%,1500px)}
header,nav,section{display:flex;align-items:center;gap:12px;flex-wrap:wrap}
header img{width:42px}h1{font-size:24px}a{color:#86f3d0;margin-left:auto}
button,select,input{border:1px solid #555066;border-radius:9px;font:inherit;padding:10px;background:#272438;color:inherit}
button{background:#624ed1;cursor:pointer}select{max-width:32%}p,small{color:#ccc7dc}#cards img{width:100%;border-radius:10px}
b{color:#92efcf}article{padding:12px 0 25px;border-top:1px solid #3f394d}
</style>
<header><img src="../../apps/Companion.Core/Companion.png" alt=""><h1>Companion · Motion review</h1>
<a href="coverage.csv">Open measurements</a></header>
<p id="summary"></p>
<nav><button id="prev">Previous</button><select id="clip" aria-label="Animation"></select>
<button id="next">Next</button><select id="model" aria-label="Character"><option value="">All characters</option></select>
<button id="order">Largest hip steps first</button></nav>
<p>Top row · full take samples &nbsp; / &nbsp; Bottom row · last pose before interruption and the transition to the next request.
Times in the second row are relative to the switch. Measurements cover every simulated frame at 24 fps.</p>
<div id="cards"></div>
<script>
const data=PAYLOAD, $=id=>document.getElementById(id), clip=$('clip'), model=$('model');
const ids=[...new Set(data.rows.map(r=>r.avatar))];
const label=id=>data.models[id][0]+' · '+data.models[id][1].slice(0,25)+'  ('+id+')';
for(const id of ids)model.add(new Option(label(id),id));
$('summary').textContent=ids.length+' tested rigs · '+data.rows.length+' full plays · '+data.rows.length+' midpoint switches';
let sorted=false;
function options(){
 clip.replaceChildren();
 let rows=data.rows.slice(0,204);
 if(sorted)rows.sort((a,b)=>max(b.index)-max(a.index));
 for(const r of rows)clip.add(new Option((r.index+1)+' / '+r.group+' / '+r.title,r.index));
 function max(i){return Math.max(...data.rows.filter(r=>r.index===i).map(r=>r.hips))}
 $('order').textContent=sorted?'Library order':'Largest hip steps first';
 show();
}
function show(){
 let cards=$('cards');cards.replaceChildren();
 for(const r of data.rows.filter(r=>r.index===+clip.value&&(!model.value||r.avatar===model.value))){
  let a=document.createElement('article'),h=document.createElement('h3'),p=document.createElement('p'),i=new Image();
  h.textContent=label(r.avatar)+'   ·   '+r.title+' → '+r.target;
  p.textContent='Switched at '+r.cut+' s of '+r.seconds+' s   /   Next clip started after '+r.delay+' s   /   Peak joint step '+r.angle+'°   /   Peak hip step at switch '+r.hips+'% of frame height   /   Border contacts '+r.touches;
  i.alt=h.textContent;i.src=r.sheet;a.append(h,p,i);cards.append(a);
 }
}
function move(dir){clip.selectedIndex=(clip.selectedIndex+dir+clip.length)%clip.length;show()}
$('prev').onclick=()=>move(-1);$('next').onclick=()=>move(1);
$('order').onclick=()=>{sorted=!sorted;options()};clip.onchange=model.onchange=show;options();
const first=Number(location.hash.replace('#clip-',''));
if(Number.isInteger(first)&&first>=0&&first<204){clip.value=first;show()}
</script></html>"""
(out/"index.html").write_text(page.replace("PAYLOAD",payload),encoding="utf-8")
if issues:
    sys.exit("Inspect flagged motions in the report")
