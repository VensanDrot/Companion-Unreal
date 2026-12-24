"""Bake the local Y Bot collection into one Unreal desktop motion bank."""
import csv
import struct
import numpy as np
from scipy.spatial.transform import Rotation
from IndexMixamo import ROOT, LIBRARY, TICKS, motion, inspect_clip

# Parent-relative VRM rotations are reconstructed at runtime against the
# current mesh. Storing global bind deltas lets optional bones collapse.
JOINTS = {'Hips':'C_Hips','Spine':'C_Spine','Spine1':'C_Chest','Spine2':'C_UpperChest',
          'Neck':'C_Neck','Head':'C_Head'}
for side in ['Left','Right']:
    parts = {'Shoulder':'Shoulder','Arm':'UpperArm','ForeArm':'LowerArm','Hand':'Hand',
             'UpLeg':'UpperLeg','Leg':'LowerLeg','Foot':'Foot','ToeBase':'ToeBase'}
    for digit in ['Thumb','Index','Middle','Ring','Pinky']:
        for j in '123':
            parts['Hand'+digit+j] = ('Little' if digit=='Pinky' else digit)+j
    for key, value in parts.items():
        JOINTS[side+key] = side[0]+'_'+value


def text(s):
    b=s.encode('ascii')
    if not 0<len(b)<128:
        raise ValueError(s)
    return bytes([len(b)])+b


def sample(data):
    bones,parents,tracks=motion(data)
    t=max((v[0] for v in tracks.values()),key=len)
    length=(t[-1]-t[0])/TICKS
    stamps=np.linspace(t[0],t[-1],max(2,round(length*60)+1))
    bind, pose, positions, result = {}, {}, {}, {}
    for bone,p in bones.items():
        if bone not in JOINTS:
            continue
        if p.get('RotationOrder',[0]) != [0] or not np.allclose(p.get('Lcl Scaling',[1,1,1]),1):
            raise ValueError('Unexpected FBX axes')
        def matrix(name):
            return Rotation.from_euler('xyz',p.get(name,[0,0,0]),degrees=True).as_matrix()
        pre,post = matrix('PreRotation'),matrix('PostRotation').T
        angles=np.tile(np.array(p.get('Lcl Rotation',[0,0,0]),float),(len(stamps),1))
        for j,axis in enumerate('XYZ'):
            c=tracks.get((bone,'Lcl Rotation',axis))
            if c:
                keys,v=c
                angles[:,j]=np.interp(stamps,keys,np.unwrap(v.astype(float),period=360))
        parent=parents.get(bone)
        base=bind[parent] if parent else np.eye(3)
        bind[bone]=base@pre@post
        offset=np.asarray(p['Lcl Translation']) if parent else np.zeros(3)
        positions[bone]=positions.get(parent,0)+base@offset
        R=pre@Rotation.from_euler('xyz',angles,degrees=True).as_matrix()@post
        pose[bone]=pose[parent]@R if parent else R
        # Mixamo (-X right, Y up, Z forward) to the companion's neutral
        # (+X right, Z up, -Y forward). Quaternion vectors are axial.
        q=Rotation.from_matrix(pose[bone]@bind[bone].T).as_quat()
        q=q[:,[0,2,1,3]]*np.array([1.,1.,-1.,1.])
        result[bone]=q
    points=np.stack([positions[b] for b in JOINTS])[:,[0,2,1]]*[-1.,-1.,1.]
    rotations=np.stack([result[b] for b in JOINTS],axis=1)
    if not np.allclose(np.linalg.norm(rotations,axis=-1),1,atol=1.e-5):
        raise ValueError('Invalid rotation data')
    # Optional floor clearance for airborne beats, expressed in body heights.
    # Protect the standing ground reference even for one-shot airborne takes.
    hip=tracks['Hips','Lcl Translation','Y']
    height=np.interp(stamps,*hip)
    return length,points,rotations,height


def build():
    folder=LIBRARY/'Collection'
    dest=ROOT/'apps'/'Companion.Unreal'/'Saved'/'DesktopMotions.bytes'
    dest.parent.mkdir(exist_ok=True,parents=True)
    with (folder/'sources.csv').open(encoding='utf8',newline='') as f:
        entries=sorted(csv.DictReader(f),key=lambda r:r['path'].lower())
    seen=set()
    payload=bytearray()
    total=0
    for item in entries:
        fn=(folder/item['path']).resolve()
        if not fn.is_relative_to(folder.resolve()) or fn.suffix.lower()!='.fbx':
            raise ValueError(fn)
        data=fn.read_bytes()
        stats=inspect_clip(data)
        sig=stats['signature']
        if sig!=item['signature'] or sig in seen:
            raise ValueError(f'Changed or duplicate take {fn}')
        seen.add(sig)
        duration,rest,q,height=sample(data)
        if not payload:
            rig=rest
            payload.extend(b'CMA2'+struct.pack('<II',len(JOINTS),len(entries)))
            for name,xyz in zip(JOINTS.values(),rig):
                payload.extend(text(name)+struct.pack('<fff',*xyz))
        if not np.allclose(rest,rig,atol=.15):
            raise ValueError(f'Different bind pose in {fn}')
        payload.extend(text(fn.parent.name)+text(fn.stem))
        payload.extend(struct.pack('<IfI',len(q),duration,stats['finger_joints']))
        payload.extend(np.rint(q*32767).astype('<i2').tobytes())
        payload.extend((height/178.6).astype('<f4').tobytes())
        total+=len(q)
    if not seen:
        raise ValueError('No motions')
    temp=dest.with_suffix('.partial')
    temp.write_bytes(payload)
    temp.replace(dest)
    print(f'Baked {len(seen)} clips, {total} samples, {len(JOINTS)} joints, {len(payload)} bytes')


if __name__=='__main__':
    build()
