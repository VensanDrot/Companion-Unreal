"""Pure Python conversion of VRM 0.x/1.0 data to the Companion import profile."""
import copy
import json
import math
import re
import struct
from collections import defaultdict

def unpack(raw):
    if raw[:8]!=b"glTF\x02\0\0\0" or raw[16:20]!=b"JSON":
        raise ValueError("Expected a binary glTF 2 avatar")
    end=20+struct.unpack_from("<I",raw,12)[0]
    d=json.loads(raw[20:end])
    if raw[end+4:end+8]!=b"BIN\0" or len(d.get("buffers",[]))!=1 or any(
            "uri" in item for kind in ("images","buffers") for item in d.get(kind,[])):
        raise ValueError("Use a self-contained VRM with embedded textures")
    return d,bytearray(raw[end+8:])

def pack(d,buf):
    buf.extend(bytes(-len(buf)%4))
    d["buffers"][0]["byteLength"]=len(buf)
    j=json.dumps(d,separators=(",",":"),allow_nan=False).encode()
    j+=b" "*(-len(j)%4)
    return struct.pack("<4sIII4s",b"glTF",2,28+len(j)+len(buf),len(j),b"JSON")+j+struct.pack("<I4s",len(buf),b"BIN\0")+buf

def token(s):
    return re.sub("[^a-z0-9]","",s.lower())

class Buffer:
    def __init__(self,d,buf):
        self.d,self.buf=d,buf
        self.zeros={}

    def read(self,idx):
        a=self.d["accessors"][idx]
        count=a["count"]
        if not 0<count<=2000000: raise ValueError("Invalid accessor size")
        code={5121:"B",5123:"H",5125:"I",5126:"f"}
        fmt=code[a["componentType"]]*{"MAT4":16,"VEC4":4,"VEC3":3}[a["type"]]
        def records(desc,n,layout):
            view=self.d["bufferViews"][desc["bufferView"]]
            start=desc.get("byteOffset",0)
            st=struct.Struct("<"+layout)
            stride=view.get("byteStride",st.size)
            if start<0 or stride<st.size or start+stride*(n-1)+st.size>view["byteLength"]:
                raise ValueError("Invalid VRM accessor bounds")
            start+=view.get("byteOffset",0)
            return [st.unpack_from(self.buf,start+k*stride) for k in range(n)]
        values=records(a,count,fmt) if "bufferView" in a else [(0,)*len(fmt)]*count
        if "sparse" in a:
            s=a["sparse"]
            indices=records(s["indices"],s["count"],code[s["indices"]["componentType"]])
            for (i,),v in zip(indices,records(s["values"],s["count"],fmt)): values[i]=v
        return values

    def add(self,values,typ="VEC3",code=5126):
        self.buf.extend(bytes(-len(self.buf)%4))
        offset=len(self.buf)
        st=struct.Struct("<"+("H" if code==5123 else "f")*len(values[0]))
        if offset+st.size*len(values)>480*1024*1024: raise ValueError("Avatar exceeds import memory budget")
        self.buf.extend(b"".join(st.pack(*v) for v in values))
        view=len(self.d["bufferViews"])
        self.d["bufferViews"].append(dict(buffer=0,byteOffset=offset,byteLength=len(self.buf)-offset))
        a=dict(bufferView=view,count=len(values),type=typ,componentType=code)
        if typ=="VEC3":
            a.update(min=list(map(min,zip(*values))),max=list(map(max,zip(*values))))
        self.d["accessors"].append(a)
        return len(self.d["accessors"])-1

    def zero(self,count):
        if count not in self.zeros: self.zeros[count]=self.add([(0.,0.,0.)]*count)
        return self.zeros[count]

def human(d):
    ext=d.get("extensions",{})
    if "VRMC_vrm" not in ext and "VRM" not in ext:
        raise ValueError("Missing VRM humanoid data. Use a VRM export or select a GLB file.")
    if "VRMC_vrm" in ext:
        roles={k:v["node"] for k,v in ext["VRMC_vrm"]["humanoid"]["humanBones"].items()}
    else:
        roles={b["bone"]:b["node"] for b in ext["VRM"]["humanoid"]["humanBones"]}
    return roles

def canonicalize(d,roles):
    nodes=d["nodes"]
    names={k:"J_Bip_C_"+k[0].upper()+k[1:] for k in ("hips","spine","chest","upperChest","neck","head")}
    for side in ("left","right"):
        prefix=side[0].upper()+"_"
        for part in ("Shoulder","UpperArm","LowerArm","Hand","UpperLeg","LowerLeg","Foot","Toes"):
            names[side+part]="J_Bip_"+prefix+("ToeBase" if part=="Toes" else part)
        names[side+"Eye"]="J_Adj_"+prefix+"FaceEye"
        for digit in ("Thumb","Index","Middle","Ring","Little"):
            parts=["Proximal","Intermediate","Distal"]
            if digit=="Thumb" and side+"ThumbMetacarpal" in roles: parts=["Metacarpal","Proximal","Distal"]
            for i,part in enumerate(parts):
                names[side+digit+part]="J_Bip_"+prefix+digit+str(i+1)
    mapped={roles[k]:v for k,v in names.items() if k in roles}
    required=["hips","head","spine"]+[s+p for s in ("left","right") for p in
             ("UpperLeg","LowerLeg","Foot","UpperArm","LowerArm","Hand")]
    if any(k not in roles for k in required): raise ValueError("Missing required VRM humanoid mapping")
    if len(mapped)!=sum(k in roles for k in names): raise ValueError("Humanoid nodes must be unique")
    if any(not isinstance(i,int) or i<0 or i>=len(nodes) for i in roles.values()):
        raise ValueError("Invalid humanoid node")
    originals=[n.get("name","") for n in nodes]
    for i,n in enumerate(nodes):
        safe=re.sub("[^a-zA-Z0-9_]","_",originals[i])[:48]
        n["name"]=mapped.get(i,f"V{i}_{safe}")
    return originals

def expression_map(d):
    ext=d["extensions"]
    groups=[]
    if "VRMC_vrm" in ext:
        expressions=ext["VRMC_vrm"].get("expressions",{})
        for kind in ("preset","custom"):
            for name,g in expressions.get(kind,{}).items():
                groups.append((name,[(b["node"],b["index"],b["weight"]) for b in g.get("morphTargetBinds",[])]))
    else:
        for g in ext["VRM"].get("blendShapeMaster",{}).get("blendShapeGroups",[]):
            key=g.get("presetName","unknown")
            groups.append((g.get("name","") if key=="unknown" else key,
                [(i,b["index"],b.get("weight",100)/100) for b in g.get("binds",[])
                    for i,n in enumerate(d["nodes"]) if n.get("mesh")==b["mesh"]]))
    aliases={"joy":"Joy","happy":"Joy","fun":"Fun","relaxed":"Fun","smile":"Fun","angry":"Angry",
        "sad":"Sorrow","sorrow":"Sorrow","surprise":"Surprised","surprised":"Surprised",
        "blink":"Blink","blinkleft":"BlinkL","blinkright":"BlinkR","blinkl":"BlinkL","blinkr":"BlinkR",
        "aa":"A","ih":"I","ou":"U","ee":"E","oh":"O",**{v:v.upper() for v in "aiueo"}}
    out={}
    for label,binds in groups:
        name=aliases.get(token(label))
        if name and binds: out.setdefault("Life"+name,binds)
    if "LifeBlink" not in out and "LifeBlinkL" in out and "LifeBlinkR" in out:
        out["LifeBlink"]=out["LifeBlinkL"]+out["LifeBlinkR"]
    if "LifeJoy" in out and "LifeFun" not in out:
        out["LifeFun"]=[(i,j,w*.6) for i,j,w in out["LifeJoy"]]
    return out

def merge_shapes(d,buf,expressions,pieces):
    # Bake all weighted binds into one delta per expression and primitive.
    mappings=defaultdict(list)
    for name,binds in expressions.items():
        for index,shape,w in binds:
            if 0<=w<=1 and shape>=0: mappings[index,name].append((shape,w))
    cache={}
    for idx,piece in pieces:
        for p in d["meshes"][piece["mesh"]]["primitives"]:
            count=d["accessors"][p["attributes"]["POSITION"]]["count"]
            targets=p.get("targets",[])
            result=[]
            for name in expressions:
                parts=tuple((targets[i]["POSITION"],w) for i,w in mappings[idx,name]
                            if i<len(targets) and "POSITION" in targets[i] and w)
                if not parts:
                    result.append({"POSITION":buf.zero(count)})
                    continue
                if parts not in cache:
                    if len(parts)==1 and parts[0][1]==1 and "sparse" not in d["accessors"][parts[0][0]]:
                        cache[parts]=parts[0][0]
                    else:
                        summed=[[0.,0.,0.] for _ in range(count)]
                        for accessor,weight in parts:
                            for dst,src in zip(summed,buf.read(accessor)):
                                for k in range(3): dst[k]+=src[k]*weight
                        cache[parts]=buf.add(summed)
                result.append({"POSITION":cache[parts]})
            p["targets"]=result

def omitted_root(d):
    # Some VRM exports have an identity armature node above the hips
    # but leave it out of every skin. Interchange can then import the
    # animated pelvis as the root that the desktop strips travel from.
    hips=human(d)["hips"]
    for i,node in enumerate(d["nodes"]):
        if hips not in node.get("children",[]): continue
        if any(i in s["joints"] for s in d["skins"]): return None
        if "matrix" in node or node.get("translation",[0,0,0])!=[0,0,0] or \
                node.get("rotation",[0,0,0,1])!=[0,0,0,1] or node.get("scale",[1,1,1])!=[1,1,1]:
            return None
        if not any(i in scene.get("nodes",[]) for scene in d["scenes"]): return None
        return i
    return None

def unify(d,buf,pieces):
    """Remap per-mesh skin palettes, including rigid accessories, before merging."""
    identity=tuple(float(i%5==0) for i in range(16))
    palette={}
    matrices=[]
    remapped={}
    weighted=set()
    def register(j,mat,used=True):
        if j not in palette:
            palette[j]=len(palette)
            matrices.append(mat)
        elif used and j not in weighted:
            matrices[palette[j]]=mat
        elif used and any(abs(a-b)>1e-4 for a,b in zip(matrices[palette[j]],mat)):
            raise ValueError("Conflicting bind transforms for one bone. Export with a shared rest pose.")
        if used: weighted.add(j)
        return palette[j]

    def used_slots(parts,joints):
        # A face mesh may export every body joint even when only the eyes
        # and head carry weights. Retain its palette for index remapping,
        # but let the mesh actually bound to a joint supply its bind pose.
        if len(d["skins"])==1: return range(len(joints))
        used=set()
        for part in parts:
            attr=part["attributes"]
            for slot in attr:
                if not slot.startswith("JOINTS_"): continue
                weights=attr.get("WEIGHTS_"+slot[7:])
                if weights is None: return range(len(joints))
                rows=buf.read(attr[slot])
                values=buf.read(weights)
                if len(rows)!=len(values): raise ValueError("Mismatched joint and weight counts")
                for row,w in zip(rows,values):
                    for index,weight in zip(row,w):
                        if weight!=0: used.add(index)
        return used
    for idx,piece in pieces:
        parts=d["meshes"][piece["mesh"]]["primitives"]
        if "skin" in piece:
            skin=d["skins"][piece["skin"]]
            joints=skin["joints"]
            inv=buf.read(skin["inverseBindMatrices"]) if "inverseBindMatrices" in skin else [identity]*len(joints)
            if len(joints)!=len(inv): raise ValueError("Invalid skin palette")
            used=used_slots(parts,joints)
            lut=tuple(register(j,m,i in used) for i,(j,m) in enumerate(zip(joints,inv)))
            if lut!=tuple(range(len(joints))):
                for part in parts:
                    attr=part["attributes"]
                    for slot in list(attr):
                        if not slot.startswith("JOINTS_"): continue
                        cache=(attr[slot],lut)
                        if cache not in remapped:
                            rows=[tuple(lut[i] for i in row) for row in buf.read(attr[slot])]
                            remapped[cache]=buf.add(rows,"VEC4",5123)
                        attr[slot]=remapped[cache]
        else:
            # A rigid prop inherits its attachment transform through a leaf joint.
            child=len(d["nodes"])
            d["nodes"].append({"name":"Rigid"+str(idx)})
            piece.setdefault("children",[]).append(child)
            joint=register(child,identity)
            for p in parts:
                a=p["attributes"]
                n=d["accessors"][a["POSITION"]]["count"]
                a["JOINTS_0"]=buf.add([(joint,0,0,0)]*n,"VEC4",5123)
                a["WEIGHTS_0"]=buf.add([(1,0,0,0)]*n,"VEC4")
    if not matrices: raise ValueError("Missing avatar geometry")
    # The desktop removes root travel. Never use the animated pelvis as
    # that root, even for exports with no armature node above the hips.
    hips=human(d)["hips"]
    parents={c:i for i,n in enumerate(d["nodes"]) for c in n.get("children",[])}
    armature=omitted_root(d)
    if armature is not None: register(armature,identity)
    if hips not in parents:
        root=len(d["nodes"])
        d["nodes"].append(dict(name="CompanionRoot",children=[hips]))
        register(root,identity)
        for scene in d["scenes"]:
            scene["nodes"]=[root if n==hips else n for n in scene.get("nodes",[])]
    skin=dict(joints=list(palette),inverseBindMatrices=buf.add(matrices,"MAT4"))
    d["skins"]=[skin]

def springs(d,roles,original):
    nodes=d["nodes"]
    ext=d["extensions"]
    used=set()
    mapped=set(roles.values())
    parents={c:i for i,n in enumerate(nodes) for c in n.get("children",[])}
    def on_head(i):
        for _ in range(128):
            if i==roles["head"]: return True
            if i not in parents: break
            i=parents[i]
        return False
    def kind(i,label):
        s=token(original[i]+label)
        if "tail" in s and not on_head(i): return "FoxTail"
        if "ear" in s and not any(w in s for w in ("earring","wear","gear","hair")): return "CatEar"
        if any(w in s for w in ("hair","bang","braid","fringe","ponytail")): return "Hair"
        return None
    lines=[]
    for i,name in enumerate(original):
        if i not in mapped and kind(i,"")=="CatEar" and ("left" in name.lower() or "_l_" in name.lower()):
            nodes[i]["name"]="Ear_L_"+str(i)
    def add(i,end,category,stiff,drag,radius,depth):
        if i in used or i in mapped or end in mapped or parents.get(end)!=i: return
        used.add(i)
        n=nodes[i]["name"]
        stiff=min(6.,max(.05,float(stiff)))
        drag=min(1.,max(0.,float(drag)))
        radius=min(30.,max(0.,float(radius)*100))
        lines.append(f"S {category} {n} {nodes[end]['name']} {stiff} {drag} {radius} {depth}")
    visited=set()
    def walk(i,category,params,depth=0):
        if depth>40 or i in mapped or i in visited: return
        visited.add(i)
        for child in nodes[i].get("children",[]):
            if child not in mapped:
                add(i,child,category,*params,depth)
                walk(child,category,params,depth+1)
    def collider(idx,xyz,r):
        x,y,z=xyz
        lines.append(f"C {nodes[idx]['name']} {100*x} {100*z} {100*y} {100*r}")
    old=ext.get("VRM",{}).get("secondaryAnimation",{})
    groups=set()
    for g in old.get("boneGroups",[]):
        for i in g["bones"]:
            category=kind(i,g.get("comment","")) or ("Hair" if on_head(i) else "Spring")
            walk(i,category,(g.get("stiffiness",g.get("stiffness",1)),g.get("dragForce",.4),g.get("hitRadius",.01)))
            if category=="Hair": groups.update(g.get("colliderGroups",[]))
    for j in sorted(groups):
        g=old["colliderGroups"][j]
        for c in g["colliders"]:
            collider(g["node"],[c["offset"][k] for k in "xyz"],c["radius"])
    new=ext.get("VRMC_springBone",{})
    ids=set()
    for g in new.get("springs",[]):
        chain=g["joints"]
        if not chain: continue
        first=chain[0]["node"]
        category=kind(first,g.get("name","")) or ("Hair" if on_head(first) else "Spring")
        for depth,(a,b) in enumerate(zip(chain,chain[1:])):
            add(a["node"],b["node"],category,a.get("stiffness",1),a.get("dragForce",.4),a.get("hitRadius",0),depth)
        if category=="Hair":
            for j in g.get("colliderGroups",[]): ids.update(new["colliderGroups"][j]["colliders"])
    for j in sorted(ids):
        c=new["colliders"][j]
        for shape in c["shape"].values():
            a=shape.get("offset",[0,0,0])
            b=shape.get("tail",a)
            for t in ([0,.25,.5,.75,1] if a!=b else [0]):
                collider(c["node"],[x*(1-t)+y*t for x,y in zip(a,b)],shape.get("radius",0))
    for i in range(len(original)):
        category=kind(i,"")
        if category and i not in used and i not in mapped:
            walk(i,category,(1.4 if category=="CatEar" else .8,.4,.01))
    return lines

def limb_helpers(doc,roles):
    """Follow secondary clothing and twist joints without overriding humanoid IK."""
    nodes=doc["nodes"]
    mapped=set(roles.values())
    for idx,node in enumerate(nodes):
        c=node.get("extensions",{}).get("VRMC_node_constraint",{}).get("constraint",{})
        if idx in mapped: continue
        for mode in ("aim","roll","rotation"):
            if mode not in c: continue
            rule=c[mode]
            src=rule.get("source")
            if not isinstance(src,int) or src not in mapped: continue
            weight=float(rule.get("weight",1))
            if not 0 < weight <= 1: continue
            axis=rule.get("rollAxis","X")
            if axis not in ("X","Y","Z"): continue
            yield f"K {mode} {node['name']} {nodes[src]['name']} {axis} {weight}"

def prepare(raw):
    d,data=unpack(raw)
    roles=human(d)
    original=canonicalize(d,roles)
    lines=springs(d,roles,original)
    lines.extend(limb_helpers(d,roles))
    shapes=expression_map(d)
    mats=d.get("materials",[])
    for i,image in enumerate(d.get("images",[])): image["name"]="LifeTex%04d"%i
    for i,m in enumerate(mats):
        m["name"]="Slot%04d"%i
        old=d["extensions"].get("VRM",{}).get("materialProperties",[])
        if i<len(old) and old[i].get("shader")=="VRM/MToon":
            maps=old[i].get("textureProperties",{})
            pbr=m.setdefault("pbrMetallicRoughness",{})
            for key,dest,slot in [("_MainTex",pbr,"baseColorTexture"),("_BumpMap",m,"normalTexture"),
                                  ("_EmissionMap",m,"emissiveTexture")]:
                if maps.get(key) is not None and maps[key]>=0: dest.setdefault(slot,{"index":maps[key]})
            pbr.update(metallicFactor=0,roughnessFactor=.85)
    nodes=d["nodes"]
    pieces=[(i,n) for i,n in enumerate(nodes) if "mesh" in n]
    if not any("skin" in n for i,n in pieces): raise ValueError("A skinned humanoid is required")
    if len(pieces)>512: raise ValueError("Too many mesh instances")
    pieces.sort(key=lambda x:"skin" not in x[1])
    models=d["meshes"]
    # glTF allows multiple attachments to reference one mesh with different skins.
    d["meshes"]=[copy.deepcopy(models[n["mesh"]]) for i,n in pieces]
    for i,(_,n) in enumerate(pieces): n["mesh"]=i
    buf=Buffer(d,data)
    merge_shapes(d,buf,shapes,pieces)
    unify(d,buf,pieces)
    parts=[p for m in d["meshes"] for p in m["primitives"]]
    for _,n in pieces:
        for k in ("mesh","skin","weights"): n.pop(k,None)
    nodes.append(dict(name="CompanionBody",mesh=0,skin=0))
    d["scenes"][d.get("scene",0)].setdefault("nodes",[]).append(len(nodes)-1)
    d["meshes"]=[dict(name="CompanionBody",primitives=parts)]
    if shapes:
        d["meshes"][0].update(weights=[0.]*len(shapes),extras={"targetNames":list(shapes)})
    else:
        for p in parts: p.pop("targets",None)
    for k in ("extensions","extensionsRequired","animations"): d.pop(k,None)
    for m in mats: m.pop("extensions",None)
    d["extensionsUsed"]=["KHR_texture_transform"]
    return pack(d,data),lines
def facing(d):
    # Direction from anatomical left to right in Unreal's horizontal plane.
    # Include all parent transforms, including VRM 1 armature rotations.
    roles=human(d)
    nodes=d["nodes"]
    parents={child:i for i,n in enumerate(nodes) for child in n.get("children",[])}
    def position(i):
        v=[0,0,0]
        seen=set()
        while i is not None:
            if i in seen: raise ValueError("Invalid skeleton cycle")
            seen.add(i)
            n=nodes[i]
            if "matrix" in n:
                m=n["matrix"]
                v=[m[12+k]+sum(v[j]*m[j*4+k] for j in range(3)) for k in range(3)]
            else:
                x,y,z,w=n.get("rotation",[0,0,0,1])
                a,b,c=[v[j]*s for j,s in enumerate(n.get("scale",[1,1,1]))]
                p,q,r=2*(y*c-z*b),2*(z*a-x*c),2*(x*b-y*a)
                v=[a+w*p+y*r-z*q,b+w*q+z*p-x*r,c+w*r+x*q-y*p]
                v=[s+t for s,t in zip(v,n.get("translation",[0,0,0]))]
            i=parents.get(i)
        return v
    l=position(roles["leftUpperLeg"])
    r=position(roles["rightUpperLeg"])
    return math.pi-math.atan2(r[2]-l[2],r[0]-l[0])
