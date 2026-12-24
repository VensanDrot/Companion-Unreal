# Reviewing desktop motion

Open [Motion review](../artifacts/review-after/index.html) locally. This page plays two silent videos of the saved VRM rendered in Unreal. Keep both MP4s beside the HTML file. Use the search field to find a title or category. Switching **Before** and **After** restarts that chapter since the recovery can change the length. Use **Repeat**, the speed selector or the arrow keys for close inspection. These are 192 × 192 diagnostic captures. Live desktop rendering still follows avatar size and display refresh rate.

## Saved characters and interruptions

After building the desktop app, open it once to populate the gallery and then close it. Run the following in the project root with Python, NumPy and OpenCV available.

```powershell
./tools/TestGallery.ps1
python -B tools/CheckGallery.py
```

Open the [local comparison](../artifacts/gallery-review/index.html) to browse snapshots by clip and character. The top row samples the full action. The bottom row starts with the pose immediately before the switch. The following timestamps are relative to the replacement command. Some requests wait for a safe exit from a handstand or a change of seat. The CSV includes the actual time to the new action.

The test selects each gallery mesh through the normal model switch in smoke mode and checks the saved selection afterwards. Each character plays all 204 actions to completion. A second pass traverses the bank in steps of 73, replacing each clip halfway through its playback span, including lead and release. This exercises one destination per clip. It does not exhaust all ordered pairs. Every simulation frame runs at a fixed 24 Hz. Render samples use the avatar camera only.

The checker verifies finite pose data, the duration of each play, acceptance of every replacement, visible pixels and border contacts. It flags a body joint step over 33 degrees or a hip step over 9% of the capture width in a full play or transition. These review thresholds help locate abrupt motion. Inspect hand contact, foot slide and fabric visually. Raw samples under `Saved/RigReview` take about 420 MiB per character and are overwritten on the next run. Keep the report and samples local.

To repeat a single case use `./tools/TestGallery.ps1 -Avatar XXXXXXXX` and `python -B tools/CheckGallery.py XXXXXXXX` with the eight-character ID from the report. For an already prepared test profile absent from the gallery, add `-ReviewFixture` to the PowerShell command. It uses the cached mesh without adding the test model to the library.

## What to look for

| Search term | Expected movement |
| --- | --- |
| Breakdance 1990 | A standing approach, a supported spin and an exit onto the feet |
| Flair, Footwork, Crossleg Freeze | Adjacent takes share a facing direction at the cut. Watch the support hand, hips and tail |
| Crouch Walk, Crouch Turn, Pistol Kneeling | Lower into the stance, perform the requested action, then rise |
| Standing React Death | Finish the fall and recover through a tuck or forward roll. Only chosen manually |
| Shift weight, Pick up object, Text while walking | Hips and legs follow the motion |
| Crouched Sneaking, Ladder | Preserve the captured knee bend even when the torso faces away from the viewer |
| Listening groove, Shopping cart | Play through the full dance unless interrupted |
| Seated | Let the desktop chair or ledge handle contact. The seat transition uses its own clock |

Studio lists raw prop and traversal poses for in-place preview. Use **Portal props** for actual items and desktop actions for climbing and window travel. Explore leaves stunts, falls, magic and combat moves out of ordinary idle behavior. It also avoids random angry or dismissive reactions. **Stop** and choosing a new animation release the current pose through a short blend.

## Reproduce the check

Close the overlay first. Use the local motion bank and a saved VRM. The analyzer needs Python, NumPy and OpenCV. Video assembly also uses PyAV with libx264. The render needs several GB of scratch space per version.

1. Run `./desktop.ps1 -Build -LibrarySmoke` to check source samples, assembled section clocks, pose continuity and live interruptions.
2. On a build you want to keep as a baseline, run `./desktop.ps1 -MotionReview Before`. This overwrites the local baseline captures. Use the same saved character and motion ordering for both passes.
3. Rebuild the changes and run `./desktop.ps1 -MotionReview After`. Each command writes raw frames and pose samples under `apps/Companion.Unreal/Saved/ReviewBefore` or `ReviewAfter`. It makes contact sheets and a measurements CSV in the corresponding `artifacts/review-*` folder. Each row shows up to 40 consecutive frames. The first column is the zero-based clip index and first frame. Blue marks setup or release, green marks playback and red flags a joint change above 33°.
4. With both raw captures present, run `python -B tools/ReviewReel.py` to encode the videos, decode them for validation and generate the local player. The finished player and frame sheets work independently of the raw files.
5. Run `./desktop.ps1 -VoiceSmoke` separately to check the offline speech fixtures and the Unreal expression bridge.

The review uses the ordinary desktop pose stack at a fixed 24 fps. It requests each menu item in order, waits for it to start and finish, records another 11 frames and then advances. It checks the preparation and release of each clip. Arbitrary mid-motion interruptions, every pairing, other avatars, and geometry contacts such as hand-to-cloth penetration need separate testing.

In `stats.csv`, **peak** measures the largest single-frame local rotation change among mapped body joints excluding fingers. **edge** uses the setup, first and final eight active frames, and release. **clipped** counts frames where a pixel above half opacity touched the outer boundary. This flag can include harmless contact. The measurements help locate discontinuities and do not score acting quality. Treat all captures as private local artifacts.
