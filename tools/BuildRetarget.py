from pathlib import Path
import sys, os, math
import unreal as u
sys.path.insert(0,str(Path(__file__).resolve().parent))
from AvatarRig import rig_for
saved=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir()))
life=os.environ.get("COMPANION_RIG_SOURCE")=="LifeMesh.txt"
path=(saved/("LifeMesh.txt" if life else "AvatarPath.txt")).read_text(encoding="utf-8-sig").strip()
key=path.split("/")[4][1:] if path.startswith("/Game/Private/Life/V") else ""
yaw_file=saved/("Yaw_"+key+".txt")
rig=rig_for(u.load_asset(path),float(yaw_file.read_text()) if yaw_file.exists() else math.pi)
(saved/("LifeRig.txt" if life else "RetargetPath.txt")).write_text(rig)
if key: (saved/("Rig_"+key+".txt")).write_text(rig)
u.log("LAB ready "+rig)
