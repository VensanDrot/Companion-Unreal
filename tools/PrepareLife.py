"""Compatibility entry point for prepare-life.ps1, using the desktop importer."""
from pathlib import Path
import sys
import unreal as u

sys.path.insert(0,str(Path(__file__).resolve().parent))
from AutoVrm import import_vrm

saved=Path(u.Paths.convert_relative_path_to_full(u.Paths.project_saved_dir()))
source=Path((saved/"LifeRequest.txt").read_text(encoding="utf-8-sig").strip())
if source.suffix.lower()!=".vrm" or source.stat().st_size>200*1024*1024:
    raise ValueError("Choose a VRM file up to 200 MB")
mesh=import_vrm(source.read_bytes(),saved)
key=mesh.split("/")[4][1:]
(saved/"LifeMesh.txt").write_text(mesh)
(saved/"LifeRig.txt").write_text((saved/("Rig_"+key+".txt")).read_text())
u.log("LIFE toon ready")
