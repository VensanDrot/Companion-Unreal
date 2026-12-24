"""Run inside Unreal's Python commandlet. Personal assets stay in memory."""
import os
from pathlib import Path

import unreal as u

import sys
sys.path.insert(0, str(Path(__file__).resolve().parent))
from AvatarPath import selected_model
model = selected_model()
task = u.AssetImportTask()
# A VRM contains a glTF binary. Interchange uses its core mesh and skin.
import tempfile
import shutil
with tempfile.TemporaryDirectory(dir=u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir())) as temp:
    preview = Path(temp) / "CompanionPreview.glb"
    if os.environ.get("COMPANION_WALK") == "1":
        preview = Path(temp).parent / "CompanionWalk.glb"
    else:
        shutil.copyfile(model, preview)
    task.filename = str(preview)
    task.destination_path = "/Game/Private/Preview"
    task.automated = True
    task.save = os.environ.get("COMPANION_SAVE") == "1"
    task.replace_existing = False
    u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    assets = task.get_objects()
if os.environ.get("COMPANION_WALK") == "1":
    sequence = next(x for x in assets if isinstance(x, u.AnimSequence))
    if not 1.08 < sequence.get_play_length() < 1.11:
        raise RuntimeError("Unexpected walk duration")
    u.log("COMPANION native animation seconds " + str(sequence.get_play_length()))
mesh = next((x for x in assets if isinstance(x,u.SkeletalMesh)), None)
if not mesh or not mesh.get_editor_property("skeleton"):
    raise RuntimeError("Missing skeletal mesh or skeleton")
u.log("COMPANION avatar PASS " + str(mesh.get_class().get_name()))
if task.save:
    (preview.parent / "AvatarPath.txt").write_text(mesh.get_path_name(), encoding="utf8")
    u.log("COMPANION saved " + mesh.get_path_name())
schema = u.PoseSearchSchema()
role = u.PoseSearchRoledSkeleton()
role.set_editor_property("skeleton", mesh.get_editor_property("skeleton"))
schema.set_editor_property("skeletons", [role])
channels = [u.PoseSearchFeatureChannel_Trajectory(outer=schema), u.PoseSearchFeatureChannel_Pose(outer=schema)]
component = u.SkeletalMeshComponent()
component.set_skeletal_mesh_asset(mesh)
names = [str(component.get_bone_name(i)) for i in range(component.get_num_bones())]
u.log("COMPANION feet " + str([n for n in names if "foot" in n.lower() or "ankle" in n.lower()]))
pose = channels[1]
bones = pose.get_editor_property("sampled_bones")
for i, side in enumerate(("l","r")):
    name = next(n for n in names if ("foot" in n.lower() or "ankle" in n.lower()) and side in n.lower().split("_"))
    ref = u.BoneReference()
    ref.set_editor_property("bone_name", name)
    sample = bones[i].copy()
    sample.set_editor_property("reference", ref)
    bones[i] = sample
pose.set_editor_property("sampled_bones", bones)
schema.set_editor_property("channels", channels)
database = u.PoseSearchDatabase()
database.set_editor_property("schema", schema)
if len(database.schema.get_editor_property("channels")) != 2:
    raise RuntimeError("Missing feature channels")
u.log("COMPANION Pose Search skeleton and channels PASS")

if "-CompanionPreview" in u.SystemLibrary.get_command_line() and os.environ.get("COMPANION_WALK") == "1":
    if not u.get_editor_subsystem(u.AssetEditorSubsystem).open_editor_for_assets([sequence]):
        raise RuntimeError("Animation preview failed to open")
    u.log("COMPANION editor preview open")
