"""Local-only, isolated commandlet. Publish only a fully saved skeletal mesh."""
from pathlib import Path
import hashlib
import json
import re
import struct
import tempfile
import uuid


def normalize(raw, face_shapes=None):
    if raw[:8] != b'glTF\x02\0\0\0' or raw[16:20] != b'JSON':
        raise ValueError("Expected a binary VRM or GLB 2.0 file.")
    end = 20 + struct.unpack_from("<I", raw, 12)[0]
    doc = json.loads(raw[20:end])
    if len(doc.get("buffers", [])) != 1 or any("uri" in item for key in ("buffers", "images") for item in doc.get(key, [])):
        raise ValueError("Use a self-contained GLB with textures embedded in the binary.")
    if raw[end+4:end+8] != b'BIN\0':
        raise ValueError("Missing binary data.")
    nodes = doc["nodes"]
    pieces = [n for n in nodes if "mesh" in n]
    if not pieces or any("skin" not in n for n in pieces):
        raise ValueError("All model parts must be skinned to a humanoid skeleton.")
    skin = doc["skins"][pieces[0]["skin"]]
    ext = doc.get("extensions", {})
    vrm = ext.get("VRM", {}).get("humanoid", {}).get("humanBones", [])
    bones = {x["bone"]: x["node"] for x in vrm}
    bones.update({k:v["node"] for k,v in ext.get("VRMC_vrm", {}).get("humanoid", {}).get("humanBones", {}).items()})
    # Canonicalize common Mixamo, VRoid and humanoid GLB names before Interchange.
    def key(s):
        return re.sub('[^a-z0-9]', '', s.lower()).removeprefix("mixamorig")
    by_name = {key(nodes[i].get("name","")):i for i in skin["joints"]}
    def assign(role, name, *aliases, optional=False):
        idx = bones.get(role)
        if idx is None:
            idx = next((by_name[key(alias)] for alias in (name, role, *aliases) if key(alias) in by_name), None)
        if idx is None:
            if optional:
                return
            raise ValueError("Missing humanoid bone: " + role)
        nodes[idx]["name"] = name
    assign("hips", "J_Bip_C_Hips", "pelvis")
    assign("head", "J_Bip_C_Head")
    assign("chest", "J_Bip_C_Chest", "spine1", "spine_02", optional=True)
    for side in ("left","right"):
        suffix = side[0]
        for role, short, mix, ue in (
            ("UpperLeg","UpperLeg","UpLeg","thigh"), ("LowerLeg","LowerLeg","Leg","calf"),
            ("Foot","Foot","Foot","foot"), ("Toes","ToeBase","ToeBase","ball"),
            ("UpperArm","UpperArm","Arm","upperarm"), ("LowerArm","LowerArm","ForeArm","lowerarm"),
            ("Hand","Hand","Hand","hand")):
            assign(side+role, "J_Bip_"+suffix.upper()+"_"+short, side+mix, ue+"_"+suffix, optional=role=="Toes")
    parts = []
    binary = bytearray(raw[end+8:])
    zero_deltas = {}
    # The merged glTF mesh must have a delta for every shape on every part.
    # Reuse one all-zero accessor per vertex count for unaffected parts.
    def zero(count):
        if count not in zero_deltas:
            view = len(doc["bufferViews"])
            doc["bufferViews"].append(dict(buffer=0, byteOffset=len(binary), byteLength=count*12))
            binary.extend(bytes(count*12))
            zero_deltas[count] = len(doc["accessors"])
            doc["accessors"].append(dict(bufferView=view, componentType=5126, count=count,
                                         type="VEC3", min=[0,0,0], max=[0,0,0]))
        return zero_deltas[count]
    for piece in pieces:
        other = doc["skins"][piece["skin"]]
        if other["joints"] != skin["joints"]:
            raise ValueError("Export the body and clothes with the same joint list.")
        for primitive in doc["meshes"][piece["mesh"]]["primitives"]:
            original = primitive.pop("targets", [])
            if face_shapes:
                count = doc["accessors"][primitive["attributes"]["POSITION"]]["count"]
                primitive["targets"] = [
                    {"POSITION": original[index]["POSITION"]} if part == piece["mesh"]
                    else {"POSITION": zero(count)} for part, index in face_shapes.values()
                ]
            primitive.pop("extras", None)
            parts.append(primitive)
        del piece["mesh"], piece["skin"]
        piece.pop("weights",None)
    pieces[0].update(name="CompanionBody", mesh=0, skin=0)
    doc["meshes"] = [dict(name="CompanionBody", primitives=parts)]
    if face_shapes:
        doc["meshes"][0].update(weights=[0.0]*len(face_shapes), extras={"targetNames":list(face_shapes)})
        doc["buffers"][0]["byteLength"] = len(binary)
    doc["skins"] = [skin]
    for material in doc.get("materials",[]):
        material.pop("extensions", None)
        material.setdefault("pbrMetallicRoughness", {}).update(metallicFactor=0, roughnessFactor=.85)
    for k in ("extensions", "extensionsRequired", "animations"):
        doc.pop(k, None)
    doc["extensionsUsed"] = ["KHR_texture_transform"]
    header = json.dumps(doc, separators=(",",":")).encode()
    header += b" " * (-len(header)%4)
    return struct.pack("<4sIIII", b"glTF",2,28+len(header)+len(binary),len(header),0x4E4F534A)+header+struct.pack('<I4s',len(binary),b'BIN\0')+binary


def import_avatar(saved):
    import unreal as u
    source = Path((saved/"ImportRequest.txt").read_text(encoding="utf-8-sig"))
    if source.suffix.lower() not in (".vrm",".glb") or source.stat().st_size > 200*1024*1024:
        raise ValueError("Select a VRM or GLB up to 200 MB.")
    data = source.read_bytes()
    key = hashlib.sha256(data).hexdigest()
    cache = saved/("Model_"+key+".txt")
    def remember(asset):
        cache.write_text(asset)
        cache.with_suffix(".label").write_text(source.stem,encoding="utf8")
        return asset
    if source.suffix.lower()==".vrm" or any(tag in data[:20+struct.unpack_from("<I",data,12)[0]] for tag in (b'"VRMC_vrm"',b'"VRM"')):
        import sys
        sys.path.insert(0,str(Path(__file__).resolve().parent))
        from AutoVrm import import_vrm
        return remember(import_vrm(data,saved))
    if cache.exists():
        path = cache.read_text()
        if path.startswith(("/Game/Private/Models/","/Game/Private/Life/")) and u.load_asset(path):
            return remember(path)
    with tempfile.TemporaryDirectory(dir=saved) as tmp:
        file = Path(tmp)/"Avatar.glb"
        file.write_bytes(normalize(data))
        task = u.AssetImportTask()
        task.filename = str(file)
        task.destination_path = "/Game/Private/Models/M"+uuid.uuid4().hex
        task.automated = True
        task.save = True
        u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
        meshes = [obj for obj in task.get_objects() if isinstance(obj,u.SkeletalMesh)]
        if len(meshes)!=1:
            raise ValueError("Interchange could not import a single skeletal mesh.")
        mesh = meshes[0]
        component = u.SkeletalMeshComponent()
        component.set_skeletal_mesh_asset(mesh)
        names = {str(component.get_bone_name(i)) for i in range(component.get_num_bones())}
        if not {"J_Bip_C_Hips","J_Bip_C_Head","J_Bip_L_Foot","J_Bip_R_Foot"} <= names:
            raise ValueError("Missing required humanoid bones after import.")
        path = mesh.get_path_name()
        return remember(path)


if __name__ == "__main__":
    import unreal as u
    saved = Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir()))
    try:
        result = import_avatar(saved)
        (saved/"ImportResult.txt").write_text(result)
        u.log("COMPANION imported " + result)
    except Exception as exc:
        (saved/"ImportResult.txt").write_text("Error: "+str(exc), encoding="utf8")
        raise
