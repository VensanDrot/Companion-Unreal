import csv,json,base64
from pathlib import Path
import numpy as np
folder=Path(__file__).resolve().parents[1]/'artifacts'/'mixamo'
html=(folder/"index.html").read_text(encoding='utf8')
catalog=json.loads(html.split("const {bones,parents,clips}=",1)[1].split(";\n",1)[0])
clips=catalog['clips']
names=catalog['bones']
parents=catalog['parents']
def pos(m):
 return np.frombuffer(base64.b64decode(m["pose"]),dtype='<i2').reshape((-1,len(names),3))/8.
assert len(clips)==len(set(c['signature'] for c in clips))>0
assert len(names)==65 and len(parents)==65 and parents[0]==-1
assert all(p<i for i,p in enumerate(parents))
assert len(list(csv.DictReader((folder/"clips.csv").open(encoding='utf8'))))==len(clips)
for c in clips:
 a=pos(c)
 assert ((folder.parents[1]/'local'/'Mixamo'/'Collection')/c['path']).is_file()
 assert abs((len(a)-1)/30-c["seconds"]) < .02
 assert np.all(a[:,:,1]>=0)
 assert np.isfinite(a).all()
 lengths=np.linalg.norm(a[:,1:]-a[:,parents[1:]],axis=-1)
 assert np.max(np.ptp(lengths,axis=0))<.5
 assert np.max(np.ptp(a,axis=0))>.1
print(len(clips),'parsed previews, position, length and timing checks passed')
priorities=json.loads(html.split("const first=",1)[1].split(";",1)[0].replace("'",'"'))
assert set(priorities) <= {m['title'] for m in clips}
assert all(any(c['title']==name and c['category']=='Seated' for c in clips) for name in ('Sit down','Stand up'))
def take(title):
 return pos(next(m for m in clips if m['title']==title))
wave=take('Two-hand wave')
for wrist in ('LeftHand','RightHand'):
 assert (wave[:,names.index(wrist),1]-wave[:,names.index('Head'),1]).max()>10.
for name,sign in [('Sit down',-1),('Stand up',1)]:
 y=take(name)[:,names.index('Head'),1]
 assert (y[-1]-y[0])*sign>25.
print(len(priorities),'recommendations exist, wave and chair transition checks passed')

import struct


def check_bank(path):
    """Compare bind-delta playback against the independently sampled FBX viewer."""
    from scipy.spatial.transform import Rotation
    from BakeLibrary import JOINTS
    lookup = {(c['category'], c['title']): c for c in clips}
    frames_checked = 0
    worst = 0.
    with path.open('rb') as stream:
        def read(fmt):
            return struct.unpack(fmt,stream.read(struct.calcsize(fmt)))
        def label():
            return stream.read(read('<B')[0]).decode('ascii')
        assert read('<4sII') == (b'CMA2',len(JOINTS),len(clips))
        bind = []
        for joint in JOINTS.values():
            assert label() == joint
            bind.append(read('<fff'))
        bind = np.asarray(bind)
        keys = list(JOINTS)
        indices = [names.index(j) for j in keys]
        hierarchy = [keys.index(names[parents[i]]) for i in indices[1:]]
        for _ in clips:
            item = lookup.pop((label(),label()))
            count,duration,fingers = read('<IfI')
            assert abs(duration-item['seconds'])<.001 and count==round(duration*60)+1
            q = np.frombuffer(stream.read(count*len(keys)*8),'<i2').reshape(count,-1,4)/32767.
            lift = np.frombuffer(stream.read(count*4),'<f4')
            assert np.isfinite(lift).all() and np.max(np.abs(np.linalg.norm(q,axis=-1)-1))<.00005
            expected = pos(item)[:,indices,:]
            expected = (expected-expected[:,0:1,:])[:,:,[0,2,1]]*[-1,-1,1]
            # Compare matching timestamps, including both endpoints for odd frame counts.
            t = np.linspace(0,count-1,len(expected))
            selected = abs(t-np.rint(t))<1.e-5
            sample = q[np.rint(t[selected]).astype(int)]
            r = Rotation.from_quat(sample.reshape(-1,4)).as_matrix().reshape(len(sample),-1,3,3)
            out = np.zeros_like(expected[selected])
            for i,p in enumerate(hierarchy,1):
                out[:,i] = out[:,p]+r[:,p]@(bind[i]-bind[p])
            gap = np.linalg.norm(out-expected[selected],axis=2).max()
            worst = max(worst,gap)
            frames_checked += len(sample)
        assert not lookup and not stream.read(1)
    assert worst<.3, f'Bank playback drifted by {worst:.3f} cm'
    print(f'Motion bank matches {frames_checked} preview frames, maximum joint discrepancy {worst:.3f} cm')

bank = folder.parents[1]/'apps/Companion.Unreal/Saved/DesktopMotions.bytes'
if bank.exists():
    check_bank(bank)
