"""Bake Y Bot Mixamo Collada ZIPs into a local hand-motion cache.
Run with python tools/BakeHands.py. Original exports stay under local/Mixamo.
"""
from pathlib import Path
from struct import pack
from xml.etree import ElementTree as ET
from zipfile import ZipFile
import numpy as np

CLIPS = ('Breathing Idle','Sitting Idle','Aim Pistol','Pistol Aim')

def positions(path):
    with ZipFile(path) as z:
        with z.open(path.stem + '.dae') as f:
            root = ET.parse(f).getroot()
    for e in root.iter():
        e.tag = e.tag.split('}')[-1]
    local = {}
    times = None
    for a in root.iter('animation'):
        array = a.findall('source/float_array')
        if not array:
            continue
        stamps = np.fromstring(array[0].text, sep=' ')
        if times is None:
            times = stamps
        if not np.array_equal(times, stamps) or not np.allclose(np.diff(times), 1./30., atol=.00001):
            raise ValueError(f'{path} needs 30 fps without keyframe reduction')
        mat = np.fromstring(array[1].text, sep=' ').reshape(-1,4,4)
        local[a.get('name')] = mat
    world = {}
    def visit(node, parent):
        name = node.get('id')
        m = local.get(name)
        if m is None:
            m = np.fromstring(node.findtext('matrix'), sep=' ').reshape(4,4)
        transform = parent @ m
        world[name.split('_')[-1]] = transform[:, :3,3]
        for child in node.findall('node'):
            visit(child, transform)
    visit(root.find('.//visual_scene/node'),np.eye(4)[None])
    return world

def dot(a,b):
    return np.sum(a*b,axis=-1)

def unit(x):
    return x / np.linalg.norm(x,axis=-1,keepdims=True).clip(1.e-6)

def measure(w, side):
    sign = 1 if side=='Right' else -1
    def at(name):
        return w[side+'Hand'+name]
    fwd = unit(at('Middle1')-at(''))
    normal = -sign*unit(np.cross(fwd,at('Index1')-at('Pinky1')))
    bends = []
    for finger in ('Index','Middle','Ring','Pinky'):
        last = 0
        for j in range(1,4):
            delta = at(finger+str(j+1))-at(finger+str(j))
            angle = np.degrees(np.arctan2(dot(delta,normal),dot(delta,fwd)))
            bends.append((angle-last+180)%360-180)
            last = angle
    return np.stack(bends,axis=-1),fwd,normal

def sample(w, side):
    # Retarget angles in palm space. Never transfer Y Bot joint axes or lengths.
    bends, forward, normal = measure(w,side)
    sign = 1 if side=='Right' else -1
    thigh = w[side+'Leg']-w[side+'UpLeg']
    wrist = w[side+'Hand']
    slide = dot(wrist-w[side+'UpLeg'],thigh)/dot(thigh,thigh)
    return np.column_stack((bends, slide, forward[:,0]*sign,
                            normal[:,0]*sign, forward[:,1]))

def bake(folder):
    out = bytearray(b'HND1')
    for i,name in enumerate(CLIPS):
        w = positions(folder/(name+'.zip'))
        if i<2:
            track = np.column_stack([sample(w,s) for s in ('Left','Right')])
            # Crossfade overlapping ends so the loop seam is one frame long.
            fade = min(15,len(track)//5)
            mix = np.linspace(0.,1.,fade)[:,None]
            track[:fade] = track[-fade:]*(1.-mix)+track[:fade]*mix
            track = track[:-fade]
        else:
            # Seated left-hand draw, then the standing right-hand holster
            # played in reverse. Trim the static holds and the holster grab.
            side = 'Left' if i==2 else 'Right'
            frames = slice(77,110) if i==2 else slice(106,34,-1)
            pose = sample(w,side)[frames]
            arm = (w[side+'Hand']-w[side+'Arm'])[frames]
            # Portals can be on either side. Store lift and extension relative
            # to the source shoulder and apply them to the destination arm.
            for k,axis in enumerate((1,2)):
                v = arm[:,axis]
                if len(v)<20 or v[-1]-v[0]<8:
                    raise ValueError(f'Unexpected draw in {name}')
                a = np.maximum.accumulate(((v-v[0])/(v[-1]-v[0])).clip(0,1))
                pose[:,12+k] = np.convolve(np.pad(a,2,mode='edge'),[.1,.2,.4,.2,.1],'valid')
            track = pose
        if not 3<=len(track)<=2000 or not np.isfinite(track).all() or np.max(abs(track))>180:
            raise ValueError(f'Invalid track in {name}')
        print(f'{name}: {len(track)} frames, {track.shape[1]} channels')
        out.extend(pack('<I',len(track)))
        out.extend(track.astype('<f4').tobytes())
    return out

if __name__=='__main__':
    root = Path(__file__).resolve().parents[1]
    data = bake(root/'local'/'Mixamo')
    dest = root/'apps'/'Companion.Unreal'/'Saved'/'HandMotion.bytes'
    dest.parent.mkdir(parents=True, exist_ok=True)
    temp = dest.with_suffix('.partial')
    temp.write_bytes(data)
    temp.replace(dest)
