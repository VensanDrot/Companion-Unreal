# Companion-Unreal

Unreal Engine 5.9 animation prototype for a Windows desktop companion. It retargets one recorded walk onto an imported character and tests a native Pose Search schema with trajectory and foot channels. The database is empty. Runtime matching, the transparent overlay, VRM facial expressions and spring physics are pending.

## Run the preview

Install Unreal Engine 5.9, PowerShell 7 and Python with pip. Use a normalized VRM 0.x model with a translation-only rest pose and matching skin joint lists. If you already have a character selected in the Companion desktop app, omit the environment variable.

```powershell
python -m pip install -r requirements.txt
python tools/PrepareWalk.py
$env:COMPANION_AVATAR = 'D:\Avatars\my-character.vrm'
pwsh -File ./unreal.ps1 -Walk
pwsh -File ./unreal.ps1 -Walk -Open
```

The launcher looks for UE_5.9 under your user profile in Epic Games. Pass `-EngineRoot 'D:\Epic Games\UE_5.9'` for a different installation. Use the launcher first so it can copy the engine configuration template. The preview opens a temporary animation in the editor. Close it without saving to regenerate it later. The entry map is empty. The generated GLB contains the avatar and stays in the ignored Saved folder.

## Animation sources

- Run `pwsh -File tools/Inventory.ps1` to index installed Unreal mannequin locomotion assets and optional binary FBX exports under `local/Mixamo`. The local CSV in artifacts records available files, not database entries.
- Use [Epic Game Animation Sample](https://www.fab.com/listings/880e319a-a59e-4ed2-b268-b32dac7fa016) as the reference for matching starts, turns, stops and landings. It is a separate download. Reserve Mixamo for specific missing gestures and dances. Export binary FBX without skin at 60 FPS and keep the files local.
- [PrepareWalk.py](tools/PrepareWalk.py) retrieves and verifies CMU trial 02_01. [BakeMotion.py](tools/BakeMotion.py) can rebuild the larger 46-clip library with the listed BVH trials in artifacts/mocap. Only the first walk is connected to the preview.

The data used in this project was obtained from mocap.cs.cmu.edu. The database was created with funding from NSF EIA-0196217. BVH conversion by Bruce Hahne (cgspeed). [Source mirror and notes](https://github.com/una-dinosauria/cmu-mocap).

## Development

Keep personal avatars, third-party content, editor-generated configuration and local exports outside source control. The prototype uses Unreal Interchange. Direct VRM4U loading crashed during initial testing. The existing Unity desktop player remains separate while locomotion, runtime imports and resource usage are evaluated.
