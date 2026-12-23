"""Transfer the captured walk to a normalized VRM 0.x bind pose for the UE editor."""
from pathlib import Path
import json
import struct

import numpy as np
from scipy.spatial.transform import Rotation as R


def aim(source, target):
    origin = source / np.linalg.norm(source)
    target = target / np.linalg.norm(target, axis=1, keepdims=True)
    axis = np.cross(origin, target)
    return R.from_quat(np.column_stack((axis, 1 + target @ origin)))


def generate():
    root = Path(__file__).resolve().parents[1]
    from AvatarPath import selected_model
    raw = selected_model().read_bytes()
    end = 20 + struct.unpack_from("<I", raw, 12)[0]
    doc = json.loads(raw[20:end])
    bones = {x["bone"]: x["node"] for x in doc["extensions"]["VRM"]["humanoid"]["humanBones"]}
    nodes = doc["nodes"]
    if any("rotation" in n or "matrix" in n or "scale" in n for n in nodes):
        raise ValueError("Preview requires a normalized translation-only VRM 0.x rest pose")
    # Interchange otherwise previews only the first skinned piece (often the face).
    pieces = [n for n in nodes if "mesh" in n]
    skin = doc["skins"][pieces[0]["skin"]]
    combined = []
    for piece in pieces:
        other = doc["skins"][piece["skin"]]
        if other["joints"] != skin["joints"] or "translation" in piece:
            raise ValueError("Walk preview needs matching skin joints and mesh origins")
        for primitive in doc["meshes"][piece["mesh"]]["primitives"]:
            primitive.pop("targets", None)
            primitive.pop("extras", None)
            combined.append(primitive)
        del piece["mesh"], piece["skin"]
    pieces[0].update(name="CompanionBody", mesh=0, skin=0)
    doc["meshes"] = [dict(name="CompanionBody", primitives=combined)]
    doc["skins"] = [skin]
    for material in doc["materials"]:
        material.pop("extensions", None)
        material["pbrMetallicRoughness"].update(metallicFactor=0, roughnessFactor=0.85)
    doc.pop("extensions", None)
    doc.pop("extensionsRequired", None)
    doc["extensionsUsed"] = ["KHR_texture_transform"]
    binary = bytearray(raw[end + 8:])
    with (root / "artifacts/Locomotion.bytes").open("rb") as f:
        if f.read(8)[:4] != b"CMU2":
            raise ValueError("Expected CMU2")
        count, _, _, seconds, length = struct.unpack("<ifffB", f.read(17))
        if f.read(length) != b"Walk":
            raise ValueError("Missing captured walk")
        data = np.frombuffer(f.read(count * 204), "<f4").reshape(count, 17, 3)
    # VRM 0.x left points toward negative X in this GLB.
    data = data * [-1, 1, 1]
    anim = {"name": "CompanionWalk", "channels": [], "samplers": []}
    doc["animations"] = [anim]

    def append(values, kind):
        values = np.asarray(values, dtype="<f4")
        if not np.isfinite(values).all():
            raise ValueError("Nonfinite track")
        binary.extend(bytes(-len(binary) % 4))
        doc["bufferViews"].append(dict(buffer=0, byteOffset=len(binary), byteLength=values.nbytes))
        binary.extend(values.tobytes())
        item = dict(bufferView=len(doc["bufferViews"]) - 1, componentType=5126, count=count, type=kind)
        if kind == "SCALAR":
            item.update(min=[0], max=[seconds])
        doc["accessors"].append(item)
        return len(doc["accessors"]) - 1

    times = append(np.linspace(0, seconds, count), "SCALAR")

    def track(bone, values, path="rotation"):
        if path == "rotation":
            values = values.as_quat()
            for i in range(1, count):
                if values[i] @ values[i-1] < 0:
                    values[i] *= -1
        if not np.allclose(values[0], values[-1], atol=1e-4):
            raise ValueError("Open loop on " + bone)
        anim["channels"].append(dict(sampler=len(anim["samplers"]), target=dict(node=bones[bone], path=path)))
        anim["samplers"].append(dict(input=times, output=append(values, "VEC4" if path=="rotation" else "VEC3"), interpolation="LINEAR"))

    def offset(bone):
        return np.array(nodes[bones[bone]]["translation"])

    hips = aim([-1,0,0], data[:,0])
    torso = aim([-1,0,0], data[:,2]) * aim([0,1,0], data[:,1])
    track("hips", hips)
    track("spine", hips.inv() * torso)
    track("head", torso.inv())
    ground = []
    for side, start in (("left",3), ("right",8)):
        foot = hips.apply(offset(side+"UpperLeg"))
        for suffixes, idx, parent in ((("UpperLeg","LowerLeg","Foot","Toes"), start, hips),
                                      (("UpperArm","LowerArm","Hand"), start+3, torso)):
            for j, (bone, child) in enumerate(zip(suffixes, suffixes[1:])):
                rest = offset(side+child)
                dest = data[:,idx+j].copy()
                if bone == "UpperArm":
                    dest[:,0] += -.10 if side == "left" else .10
                world = aim(rest, dest)
                track(side+bone, parent.inv()*world)
                parent = world
                if idx == start:
                    foot += world.apply(rest)
                    if bone == "Foot":
                        ground.append(foot[:,1])
    height = np.tile(offset("hips"), (count,1))
    height[:,1] = -np.minimum(*ground)
    track("hips", height, "translation")
    doc["buffers"][0]["byteLength"] = len(binary)
    header = json.dumps(doc, separators=(",",":")).encode()
    header += b" " * (-len(header)%4)
    out = root / "apps/Companion.Unreal/Saved/CompanionWalk.glb"
    out.parent.mkdir(parents=True, exist_ok=True)
    with out.open("wb") as f:
        f.write(struct.pack("<4sIIII",b"glTF",2,28+len(header)+len(binary),len(header),0x4E4F534A))
        f.write(header)
        f.write(struct.pack("<II",len(binary),0x004E4942))
        f.write(binary)
    print("Walk", count, "frames,", len(anim["channels"]), "closed tracks")


if __name__ == "__main__":
    generate()
