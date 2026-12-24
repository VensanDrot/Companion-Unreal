"""Local regression fixture for the Companion importer. Does not export a distributable avatar."""
from pathlib import Path
import sys
from VrmProfile import Buffer, limb_helpers, omitted_root, expression_map, facing, human, pack, prepare, unpack, unify

def variant(raw):
    doc,data=unpack(raw)
    nodes=doc["nodes"]
    roles=human(doc)
    shapes=expression_map(doc)
    assert "LifeJoy" in shapes and "LifeBlink" in shapes
    # Exercise an anonymous humanoid, no mapped upper chest, fingers or toes,
    # VRM 1 weighted presets, one spring with a capsule and mixed materials.
    bones={k:{"node":v} for k,v in roles.items() if k not in ("upperChest","neck") and
           not k.endswith(("Toes","Shoulder","Proximal","Intermediate","Distal"))}
    def bind(name,w):
        return [dict(node=n,index=i,weight=w*b) for n,i,b in shapes[name]]
    expressions={"preset":{"happy":{"morphTargetBinds":bind("LifeJoy",.65)+bind("LifeBlink",.2)},
                           "blink":{"morphTargetBinds":bind("LifeBlink",1)}}}
    i=next(i for i,n in enumerate(nodes) if "hair" in n.get("name","").lower() and n.get("children"))
    child=nodes[i]["children"][0]
    spring=dict(colliders=[dict(node=roles["head"],shape={"capsule":{"radius":.05,"tail":[0,.04,0]}})],
                colliderGroups=[dict(colliders=[0])],springs=[dict(name="Hair",colliderGroups=[0],
                joints=[dict(node=i,stiffness=.9),dict(node=child)])])
    for i,n in enumerate(nodes): n["name"]="Joint"+str(i)
    for m in doc["materials"][1:]:
        m["extensions"]={"VRMC_materials_mtoon":dict(specVersion="1.0",shadeColorFactor=[.65,.5,.6],
            outlineWidthMode="worldCoordinates",outlineWidthFactor=.001,
            shadeMultiplyTexture=m.get("pbrMetallicRoughness",{}).get("baseColorTexture",{"index":0}))}
    doc["extensions"]={"VRMC_vrm":dict(specVersion="1.0",humanoid=dict(humanBones=bones),expressions=expressions),
                       "VRMC_springBone":spring}
    doc["extensionsUsed"]=["VRMC_vrm","VRMC_materials_mtoon","VRMC_springBone"]
    return pack(doc,data)

def test_palettes():
    d=dict(nodes=[{"children":[1]},{},{}],scenes=[{"nodes":[0]}],accessors=[],bufferViews=[],
           extensions={"VRMC_vrm":{"humanoid":{"humanBones":{"hips":{"node":1}}}}},
           skins=[dict(joints=[0,1,2]),dict(joints=[2,1,0])])
    buf=Buffer(d,bytearray())
    joints=buf.add([(0,1,2,0)],"VEC4",5123)
    d["meshes"]=[dict(primitives=[dict(attributes=dict(JOINTS_0=joints))]) for _ in range(2)]
    unify(d,buf,[(i,dict(mesh=i,skin=i)) for i in range(2)])
    assert buf.read(d["meshes"][1]["primitives"][0]["attributes"]["JOINTS_0"])==[(2,1,0,2)]
    assert d["skins"][0]["joints"]==[0,1,2]
    d["nodes"][0].clear()
    d["scenes"][0]["nodes"]=[1]
    unify(d,buf,[(0,dict(mesh=0,skin=0))])
    assert d["nodes"][3]["children"]==[1] and d["scenes"][0]["nodes"]==[3]

def test_unused_binds():
    for weights in ((1,0),(0,1),(1,1)):
        d=dict(nodes=[{"children":[1]},{}],scenes=[{"nodes":[0]}],accessors=[],bufferViews=[],
               extensions={"VRMC_vrm":{"humanoid":{"humanBones":{"hips":{"node":1}}}}},
               skins=[],meshes=[])
        buf=Buffer(d,bytearray())
        identity=tuple(float(i%5==0) for i in range(16))
        for i,w in enumerate(weights):
            shifted=(*identity[:12],float(i),0.,0.,1.)
            d["skins"].append(dict(joints=[0,1],inverseBindMatrices=buf.add([identity,shifted],"MAT4")))
            a=dict(JOINTS_0=buf.add([(0,1,0,0)],"VEC4",5123),WEIGHTS_0=buf.add([(1-w,w,0,0)],"VEC4"))
            d["meshes"].append(dict(primitives=[dict(attributes=a)]))
        try: unify(d,buf,[(i,dict(mesh=i,skin=i)) for i in range(2)])
        except ValueError as error:
            assert weights==(1,1) and "Conflicting bind" in str(error)
        else:
            assert weights!=(1,1)
            assert buf.read(d["skins"][0]["inverseBindMatrices"])[1][12]==weights[1]

def test_armature():
    d=dict(nodes=[{"children":[1]},{"name":"pelvis"},{"name":"sleeve","extensions":{
        "VRMC_node_constraint":{"constraint":{"aim":{"source":1,"aimAxis":"PositiveX"}}}}}],
        scenes=[{"nodes":[0]}],extensions={"VRMC_vrm":{"humanoid":{"humanBones":{"hips":{"node":1}}}}},
        accessors=[],bufferViews=[],skins=[dict(joints=[1])],meshes=[dict(primitives=[])])
    assert omitted_root(d)==0
    assert list(limb_helpers(d,human(d)))==["K aim sleeve pelvis X 1.0"]
    buf=Buffer(d,bytearray())
    unify(d,buf,[(0,dict(mesh=0,skin=0))])
    assert d["skins"][0]["joints"]==[1,0] and omitted_root(d) is None

def test(raw):
    test_armature()
    test_unused_binds()
    test_palettes()
    original,_=unpack(raw)
    # A parent half-turn should reverse the inferred facing.
    yaw=facing(original)
    root=original["scenes"][0]["nodes"][0]
    original["nodes"][root]["rotation"]=[0,1,0,0]
    assert abs(abs(yaw-facing(original))-3.14159265)<.001
    alt=variant(raw)
    glb,lines=prepare(alt)
    d,data=unpack(glb)
    assert sum(x.startswith("S Hair") for x in lines)==1
    assert sum(x.startswith("C ") for x in lines)==5
    assert any(n["name"]=="J_Bip_C_Head" for n in d["nodes"])
    assert set(d["meshes"][0]["extras"]["targetNames"])=={"LifeJoy","LifeFun","LifeBlink"}
    assert all(len(p["targets"])==3 for p in d["meshes"][0]["primitives"])
    doc,data=unpack(alt)
    del doc["extensions"]["VRMC_springBone"]
    del doc["extensions"]["VRMC_vrm"]["expressions"]
    empty,lines=prepare(pack(doc,data))
    assert not lines and "extras" not in unpack(empty)[0]["meshes"][0]
    del doc["extensions"]["VRMC_vrm"]["humanoid"]["humanBones"]["leftFoot"]
    try: prepare(pack(doc,data))
    except ValueError as error: assert "humanoid" in str(error)
    else: raise AssertionError("missing required foot accepted")
    print("PASS renamed VRM 1 bones, partial presets, capsule, no springs, missing mappings")
    return alt

if __name__=="__main__":
    v=test(Path(sys.argv[1]).read_bytes())
    if len(sys.argv)>2: Path(sys.argv[2]).write_bytes(v)
