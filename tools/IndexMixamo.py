"""Index and validate the local Mixamo binary FBX collection without loading meshes."""
import csv
import hashlib
import re
import struct
import zlib
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
LIBRARY = ROOT/'local'/'Mixamo'
TICKS = 46186158000


class Fbx:
    """Read only the FBX records needed for rig and curve checks."""
    def __init__(self, data):
        self.data = data
        if data[:23] != b'Kaydara FBX Binary  \x00\x1a\x00':
            raise ValueError('Expected a binary FBX')
        self.header = struct.Struct('<QQQB' if struct.unpack_from('<I', data, 23)[0] >= 7500 else '<IIIB')

    def nodes(self, start=27, end=None):
        end = end or len(self.data)
        while start+self.header.size <= end:
            stop, count, length, size = self.header.unpack_from(self.data, start)
            if not stop:
                break
            pos = start+self.header.size
            child = pos+size+length
            if not start < child <= stop <= end:
                raise ValueError('Invalid FBX record')
            name = self.data[pos:pos+size].decode()
            yield name, (pos+size, count), (child, stop)
            start = stop

    def values(self, pos, count):
        result = []
        for _ in range(count):
            kind = chr(self.data[pos])
            pos += 1
            if kind in 'YILFDC':
                fmt = '<'+dict(Y='h', I='i', L='q', F='f', D='d', C='?')[kind]
                val, = struct.unpack_from(fmt, self.data, pos)
                pos += struct.calcsize(fmt)
            elif kind in 'SR':
                size, = struct.unpack_from('<I', self.data, pos)
                pos += 4
                val = self.data[pos:pos+size].split(b'\0')[0].decode('utf8','replace')
                pos += size
            elif kind in 'fild':
                n, enc, size = struct.unpack_from('<III', self.data, pos)
                pos += 12
                raw = self.data[pos:pos+size]
                if enc == 1:
                    raw = zlib.decompress(raw)
                elif enc != 0:
                    raise ValueError('Unknown curve encoding')
                dtype = {'f':'<f4','l':'<i8','i':'<i4','d':'<f8'}[kind]
                val = np.frombuffer(raw, dtype=dtype, count=n)
                pos += size
            else:
                raise ValueError(f'Unknown field type {kind}')
            result.append(val)
        return result


def motion(data):
    f = Fbx(data)
    bones, settings, curves, links, parents = {}, {}, {}, {}, {}
    for group, _, records in f.nodes():
        if group == 'Objects':
            for kind, props, sub in f.nodes(*records):
                if kind == 'Geometry':
                    raise ValueError('Expected a motion-only file')
                if kind == 'Model':
                    key, name, _ = f.values(*props)
                    bones[key] = name.split(':')[-1]
                    settings[key] = {}
                    for record, _, fields in f.nodes(*sub):
                        if record == 'Properties70':
                            for tag, v, _ in f.nodes(*fields):
                                if tag == 'P':
                                    attr, _, _, _, *values = f.values(*v)
                                    settings[key][attr] = values
                if kind == 'AnimationCurve':
                    key = f.values(*props)[0]
                    c = {k:f.values(*v)[0] for k,v,_ in f.nodes(*sub) if k in ('KeyTime','KeyValueFloat')}
                    curves[key] = c['KeyTime'],c['KeyValueFloat']
        elif group == 'Connections':
            for kind, props, _ in f.nodes(*records):
                if kind == 'C':
                    how, source, dest, *suffix = f.values(*props)
                    if how == 'OP':
                        links[source] = (dest, suffix[0])
                    elif source in bones and dest in bones:
                        parents[bones[source]] = bones[dest]
    tracks = {}
    for key, (t,v) in curves.items():
        if key not in links:
            continue
        node, axis = links[key]
        if node not in links:
            continue
        joint, prop = links[node]
        if joint not in bones or prop not in ('Lcl Translation','Lcl Rotation'):
            continue
        if not len(t) or len(t)!=len(v) or not np.isfinite(v).all() or (np.diff(t)<=0).any():
            raise ValueError('Invalid animation keys')
        tracks[bones[joint],prop,axis[-1]] = t, v
    return {name:settings[key] for key,name in bones.items()}, parents, tracks


def inspect_clip(data):
    skeleton, parents, tracks = motion(data)
    required = {'Hips','Head','LeftHand','RightHand','LeftFoot','RightFoot'}
    if not required <= {bone for bone,prop,_ in tracks if prop=='Lcl Rotation'}:
        raise ValueError('Incomplete body animation')
    t = max((a for a,v in tracks.values()),key=len)
    if len(t)<2:
        raise ValueError('No motion timeline')
    # Some takes contain additional subframe keys. Keep their real times.
    fps = round(float(TICKS / np.median(np.diff(t))),2) if np.ptp(np.diff(t))<=2 else 'variable'
    # Ignore authoring IDs, file names and export timestamps for duplicate checks.
    digest = hashlib.sha256()
    driven = set()
    for (joint, prop, axis), (times, values) in sorted(tracks.items()):
        digest.update(f'{joint}|{prop}|{axis}|{len(times)}'.encode())
        digest.update((times-times[0]).tobytes())
        digest.update(values.tobytes())
        if prop=='Lcl Rotation' and np.ptp(values)>.25:
            driven.add(joint)
    fingers = [k for k in driven if re.search(r'Hand(Thumb|Index|Middle|Ring|Pinky)', k)]
    return dict(seconds=round(float((t[-1]-t[0])/TICKS),3), fps=fps,
                max_keys=len(t), joints=len(skeleton), moving=len(driven), finger_joints=len(fingers),
                signature=digest.hexdigest())


def preview(data):
    """Sample Y Bot in bind-relative joint frames for the offline review page."""
    from scipy.spatial.transform import Rotation
    import base64

    skeleton, parents, tracks = motion(data)
    # Mixamo Y Bot has XYZ Euler keys and pre-rotations, with unit scale.
    t = max((v[0] for v in tracks.values()),key=len)
    secs = (t[-1]-t[0])/TICKS
    samples = np.linspace(t[0],t[-1],max(2,round(secs*30)+1))
    coords, orientations = {}, {}
    for bone, params in skeleton.items():
        if params.get('RotationOrder',[0]) != [0] or not np.allclose(params.get('Lcl Scaling',[1,1,1]),1):
            raise ValueError('Unexpected rotation order or scale')
        def channel(key):
            local = np.tile(np.array(params.get(key,[0,0,0]),dtype=float),(len(samples),1))
            for i,axis in enumerate('XYZ'):
                pair = tracks.get((bone,key,axis))
                if pair:
                    stamps, keys = pair
                    if key=='Lcl Rotation':
                        keys=np.unwrap(keys.astype(float),period=360)
                    local[:,i]=np.interp(samples,stamps,keys)
            return local
        pre = Rotation.from_euler('xyz',params.get('PreRotation',[0,0,0]),degrees=True)
        post = Rotation.from_euler('xyz',params.get('PostRotation',[0,0,0]),degrees=True)
        R = pre.as_matrix() @ Rotation.from_euler('xyz',channel('Lcl Rotation'),degrees=True).as_matrix() @ post.inv().as_matrix()
        pos=channel('Lcl Translation')
        if bone in parents:
            parent = parents[bone]
            pos=coords[parent]+np.einsum('tij,tj->ti',orientations[parent],pos)
            R=orientations[parent] @ R
        orientations[bone]=R
        coords[bone]=pos
    names=list(skeleton)
    hierarchy=[names.index(parents[n]) if n in parents else -1 for n in names]
    xyz = np.stack(list(coords.values()),axis=1)
    # Lock horizontal travel to the hips for clear desktop-scale comparisons.
    xyz[:,:,::2] -= xyz[:,0:1,::2].copy()
    xyz[:,:,1] -= xyz[:,:,1].min()
    if not np.isfinite(xyz).all() or np.abs(xyz).max()>=4095:
        raise ValueError('Invalid preview coordinates')
    extent = float(xyz[:,:,1].max())
    packed = base64.b64encode(np.rint(xyz*8).astype('<i2').tobytes()).decode()
    return names,hierarchy,packed,round(extent,1)


def build():
    import json
    folder = LIBRARY/'Collection'
    output = ROOT/'artifacts'/'mixamo'
    output.mkdir(exist_ok=True,parents=True)
    with (folder/'sources.csv').open(encoding='utf8',newline='') as f:
        sources=list(csv.DictReader(f))
    rows, clips, seen = [], [], set()
    for source in sources:
        path = (folder/source['path']).resolve()
        if not path.is_relative_to(folder.resolve()) or path.suffix.lower()!='.fbx':
            raise ValueError(source)
        data=path.read_bytes()
        stats=inspect_clip(data)
        sig=stats['signature']
        if sig!=source['signature'] or sig in seen:
            raise ValueError(f'Duplicate or changed take: {path.name}')
        seen.add(sig)
        names, parents, encoded, height=preview(data)
        if rows and (names!=layout[0] or parents!=layout[1]):
            raise ValueError(f'Inconsistent preview rig in {path}')
        layout=[names,parents]
        row=dict(title=path.stem,category=path.parent.name,**source,**{k:v for k,v in stats.items() if k!='signature'})
        rows.append(row)
        clips.append(dict(**row,pose=encoded,height=height))
    rows.sort(key=lambda r:(r['category'],r['title']))
    with (output/'clips.csv').open('w',encoding='utf8',newline='') as f:
        w=csv.DictWriter(f,rows[0].keys())
        w.writeheader()
        w.writerows(rows)
    template=Path(__file__).with_name('MixamoLibrary.html').read_text(encoding='utf-8')
    payload=json.dumps(dict(bones=layout[0],parents=layout[1],clips=clips),separators=(',',':')).replace('<',r'\u003c')
    (output/'index.html').write_text(template.replace('/*DATA*/null',payload),encoding='utf-8')
    print(f'{len(rows)} verified motions, {sum(c["seconds"] for c in clips):.1f} seconds')
    print(f'{sum(c["finger_joints"]>0 for c in clips)} with finger rotation, {len(seen)} unique curve sets')


if __name__=='__main__':
    build()
