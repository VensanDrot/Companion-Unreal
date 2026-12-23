"""Bake CMU BVH into facing-relative limb tracks. Requires numpy and scipy."""
import io
from pathlib import Path
import numpy as np
from scipy.spatial.transform import Rotation
from scipy.ndimage import gaussian_filter1d

root = Path(__file__).resolve().parents[1]
source = root / "artifacts/mocap"


def read(name):
    header, data = (source / (name+".bvh")).read_text().split("MOTION")
    values = np.loadtxt(io.StringIO(data.strip().split("\n",2)[2]))
    joints, stack, offsets = [], [], {}
    for line in header.splitlines():
        parts = line.split()
        if not parts:
            continue
        if parts[0] in ["JOINT","ROOT","End"]:
            joint = parts[1]
        elif parts[0]=="{":
            stack.append(joint)
        elif parts[0]=="}":
            stack.pop()
        elif parts[0]=="OFFSET":
            offsets[joint]=np.array(parts[1:],float)
        elif parts[0]=="CHANNELS":
            assert parts[-3:]==["Zrotation","Yrotation","Xrotation"]
            joints.append((joint,stack[-2] if len(stack)>1 else None))
    pos, rot = {}, {}
    for i,(joint,parent) in enumerate(joints):
        R = Rotation.from_euler("ZYX",values[:,3*i+3:3*i+6],degrees=True)
        rot[joint] = rot[parent]*R if parent else R
        pos[joint] = pos[parent]+rot[parent].apply(offsets[joint]) if parent else values[:,:3]
    return pos



# Windows in the source's 120 Hz timebase. The two jump markers are
# last push-off and first contact. The first BVH frame is a reference pose.
clips = [
    ("02_01",134,265,0,0),
    ("02_03",48,140,0,0),
    ("83_42",248,430,318,371),
    ("83_46",192,412,269,340),
    ("13_11",171,362,236,290)
]


# Each window is played once unless marked as a gait. Keep these IDs stable.
extras = [
 ("Slow stroll","07_04",47,226), ("Brisk","07_12",25,132),
 ("Determined","17_01",42,223), ("Sneak","17_03",101,440),
 ("Jaunty","17_06",109,289), ("Heavy steps","17_08",276,493),
 ("March","20_06",10,202),
 ("Sit down","13_05",190,355), ("Stand up","13_05",1240,1395),
 ("Turn left","83_36",493,694), ("Turn right","83_38",590,800),
 ("Wave","13_26",22,360), ("Point and signal","13_27",455,918),
 ("Double wave","13_26",986,1556), ("Laugh","13_14",40,398),
 ("Big laugh","13_14",1080,1440), ("Shadow boxing","13_17",105,655),
 ("Quick punches","13_17",1210,1610), ("Hand signals","13_27",1840,2270),
 ("Yawn and stretch","56_07",195,847), ("Roll shoulders","42_01",32,435),
 ("Arm circles","42_01",439,1050), ("Reach overhead","14_20",1680,1930),
 ("Jumping jacks","13_29",100,615), ("Twist","13_29",680,1200),
 ("Side stretch","14_20",530,975),
 ("Salsa","60_01",62,862), ("Salsa variation","60_02",415,1245),
 ("Lambada","55_02",230,1030), ("Chicken dance","20_01",145,990),
 ("Pirouette","05_02",360,1035), ("Side steps","05_11",18,560),
 ("Ballet arms","05_12",856,1290), ("Spin jump","83_53",235,466),
 ("Hop turn","83_51",207,480), ("Playful hop","83_52",210,449),
 ("Dance break","60_01",1150,2050), ("Turn and step","60_02",1245,1980),
 ("Sit and fidget","13_05",184,1410), ("High stool","13_01",365,1130),
 ("Swing legs","14_29",236,853)
]

from functools import lru_cache
import struct
read = lru_cache(maxsize=2)(read)


def bake(index,clip,label):
    name,start,end,off,land=clip
    p=read(name)
    assert end<len(p["Hips"])
    pelvis=p["LeftUpLeg"]-p["RightUpLeg"]
    heading=np.unwrap(np.arctan2(pelvis[:,2],pelvis[:,0]))
    yaw=gaussian_filter1d(heading,10)[start:end+1]
    if index<14:
        yaw[:]=np.median(yaw)
    def direction(a,b):
        v=(p[b]-p[a])[start:end+1]
        x,y,z=v.T
        d=np.stack([x*np.cos(yaw)+z*np.sin(yaw),y,x*np.sin(yaw)-z*np.cos(yaw)],axis=1)
        return d/np.linalg.norm(d,axis=1)[:,None]
    channels=[direction("RightUpLeg","LeftUpLeg"),direction("Hips","Neck"),
              direction("RightArm","LeftArm")]
    for side in ("Left","Right"):
        for a,b in (("UpLeg","Leg"),("Leg","Foot"),("Foot","ToeBase"),
                    ("Arm","ForeArm"),("ForeArm","Hand")):
            channels.append(direction(side+a,side+b))
    channels.extend([direction(s+"Hand",s+"HandIndex1") for s in ("Left","Right")])
    channels.append(direction("Neck","Head"))
    data=gaussian_filter1d(np.stack(channels,axis=1),2,axis=0)
    if index<2 or 5<=index<=11:
        # Overlap two strikes in real samples on both sides of the boundary.
        # Cubic falloff keeps both position and first derivative continuous.
        n=min(20,len(data)//5)
        gap=(data[-1]-data[0])/2
        dv=((data[-1]-data[-2])-(data[1]-data[0]))/2
        for i in range(n):
            u=i/n
            fade=1-u*u*(3-2*u)
            data[i]+=gap*fade+i*dv*(1-u)**2
            data[-1-i]-=gap*fade-i*dv*(1-u)**2
        data[0]=data[-1]=(data[1]+data[-2])/2
        assert np.max(np.abs((data[1]-data[0])-(data[-1]-data[-2])))<1e-5
    data/=np.linalg.norm(data,axis=2,keepdims=True)
    # Store the actor's heading separately to avoid flipping limbs on turns.
    angle=(yaw-yaw[0])*180/np.pi
    if index==15: angle=-angle
    # Let gestures face the user even when the original actor addressed a crowd.
    if 16<=index<=30 or index>=43:
        angle=25*np.tanh(angle/36)
    clearance=np.zeros_like(angle)
    if index==28 or 31<=index<=42:
        # Track the lowest toe/ankle above the floor, in standing leg lengths.
        feet=np.min([p[s+j][start:end+1,1] for s in ("Left","Right")
                     for j in ("ToeBase","Foot")],axis=0)
        leg=sum(np.linalg.norm(p["Left"+a][0]-p["Left"+b][0])
                for a,b in (("UpLeg","Leg"),("Leg","Foot")))
        clearance=np.maximum(0,(gaussian_filter1d(feet,2)-np.percentile(feet,8))/leg-.025)
    data=np.concatenate([data,np.stack([angle,clearance,np.zeros_like(angle)],axis=1)[:,None,:]],axis=1)
    assert np.isfinite(data).all()
    if index>=12:
        data=data[::3]
    return struct.pack('<ifffB',len(data),(off-start)/(end-start),(land-start)/(end-start),
                       (end-start)/120,len(label))+label.encode()+data.astype('<f4').tobytes()


if __name__=="__main__":
    output=root/"artifacts/Locomotion.bytes"
    items=list(zip(["Walk","Jog","Long jump","Hop","Forward jump"],clips))
    items.extend((label,(name,start,end,0,0)) for label,name,start,end in extras)
    blob=b"CMU2"+struct.pack('<i',len(items))+b"".join(bake(i,c,l) for i,(l,c) in enumerate(items))
    output.write_bytes(blob)
    print(len(items),len(blob))
