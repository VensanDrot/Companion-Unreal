# Companion-Unreal

Windows desktop prototype using Unreal 5.9. Epic's Game Animation Sample CMC character drives the animation blueprint and Pose Search databases. The desktop and Motion Lab share Unreal's IK Retargeter for each imported VRM. Plain GLBs without a matching rig use the original limb-direction mapper. A small layered Win32 window presents an orthographic scene capture with per-pixel transparency.

## Desktop

### Install the standalone Windows app

On a Windows x64 PC with a compatible DirectX 11 GPU, copy the private **Companion-0.3.0-x64.msi** and double-click it. Choose **Install**, then open **Companion** from the Start menu or the desktop. Setup installs for the current Windows account. Windows Settings → Apps → Installed apps can remove it.

The MSI includes the Unreal Shipping runtime, the one character selected at build time, its prepared rig and materials, Epic locomotion content, 204 motion clips, four hand tracks, Studio, the .NET runtime and local Whisper. There is no separate engine, SDK, model or animation download on the destination PC. The installer is unsigned. Only use a file you obtained privately from a trusted build.

Animation and local speech recognition work offline. To use AI chat and spoken replies, enter your own keys in **Settings → Keys** and connect to the internet. The installer leaves out the developer's credentials, chats, personal preferences, original VRM and other saved characters. Uninstalling the app leaves local user data in place. The cooked avatar is still private content. Keep the MSI out of public releases.

**Changing the bundled model** requires the development build. Choose a different prepared VRM there and build a new MSI. The standalone app does not run the editor's VRM or GLB importer. Use a higher version for an upgrade.

### Build a private installer

On the Windows development PC, first complete the source setup below, including Whisper. Close Companion and run the following from the project root with PowerShell 7. The script uses the existing UE 5.9 toolchain and downloads WiX 5.0.2 into the build directory via NuGet.

```powershell
pwsh -File ./build-installer.ps1 -Version 0.3.1
```

The build creates an isolated project under `artifacts/installer/<version>/`. Use a new version or move the previous build directory before repeating it. Keep free space for a full copy of the sample, cooked data, compilation, the MSI and test extraction. The cook includes only the active VRM and its matching private retargeter. Setup uses the installed motion banks and local Whisper model. The script builds the editor module and Shipping executable, cooks and compresses Unreal content, publishes self-contained Studio and embeds app-local dependencies.

After packaging it extracts the MSI into a temporary directory, compares every deployed file with the staged build and runs the offline animation, voice bridge and Studio checks. These tests briefly display the overlay. Transfer only the verified MSI. The adjacent SHA-256 file lets you compare a copy after transfer. Keep the generated files and any private assets outside Git.

### Move the development project to a new Windows PC

If you already have the private **Companion-NewPC.zip**, do step 2, extract the archive to a short path and open **Companion.cmd** in the extracted folder. The source and motion pack are already together. Choose a VRM if prompted.

A Git clone contains the application code. For the same animation library, bring a **private transfer ZIP** and create Epic's sample locally. Setup uses Unreal's built-in Python to import the character. The desktop app needs neither Unity nor a separate Python installation.

1. **On the original PC**, use the existing `local/Companion-Transfer.zip` or run the export command below from the project root. Copy that ZIP privately to the new PC. It contains the 204 prepared motion clips and four hand tracks. Add `-Model` to include one VRM you have permission to transfer. Without it, the installer asks you to choose a VRM on first use.
2. **On the new PC**, install 64-bit [PowerShell 7.2+](https://learn.microsoft.com/powershell/scripting/install/installing-powershell-on-windows), the [.NET 10 SDK](https://dotnet.microsoft.com/download/dotnet/10.0) with Windows desktop support, Visual Studio 2022 or Build Tools with MSVC x64/x86, Windows SDK 10.0.26100 and .NET Framework 4.8 SDK. Use Epic Games Launcher to install Unreal Engine 5.9 and create a UE 5.9 [Game Animation Sample](https://www.fab.com/listings/880e319a-a59e-4ed2-b268-b32dac7fa016) project. Leave room for a second copy of the sample (about 6 GB), Unreal caches, builds and your models.
3. **Clone this repository** into a short path, e.g. `C:\Dev\Companion-Unreal`. Put the ZIP beside `Companion.cmd` or select it when prompted. Double-click **Companion.cmd**. On the first run it calls **Setup.cmd**, checks prerequisites, verifies the motion data, copies missing Epic content, downloads and verifies multilingual Whisper, builds both apps, prepares the VRM, runs offline checks and opens Studio. The first shader build may take several minutes. Later launches skip setup.
4. **For chat and speech**, enter your own keys in **Settings → Keys**. The ZIP excludes API keys, conversation history, settings, other models, raw motion files and Epic assets. Keep it private and only use a pack you trust. It is unencrypted. Neither the VRM nor the motion data belongs in Git.

### PowerShell options

Export on the PC with the installed library. An existing ZIP is never overwritten. Use `-Pack` to choose a new destination.

```powershell
pwsh -File ./tools/MotionPack.ps1 -Export
# Optional alternative including one avatar
pwsh -File ./tools/MotionPack.ps1 -Export -Model 'D:\Models\Avatar.vrm' -Pack 'D:\Private\Companion-Transfer-Avatar.zip'
```

For unattended setup put `Companion-Transfer.zip` in the root or `local/`, plus `local/Avatar.vrm` if the ZIP omits the avatar. Alternatively pass `-Pack` and `-Model` with file paths. The default sample folder is `Documents\Unreal Projects\GameAnimationSample`. For custom paths use `-Sample` with the project folder and `-Engine` with your UE_5.9 installation. Supply `-Engine` to subsequent launches too if Epic has no record of that installation.

```powershell
pwsh -File ./setup.ps1 -CheckOnly
pwsh -File ./setup.ps1 -Verify -Run
# Alternative with custom paths
pwsh -File ./setup.ps1 -Engine 'D:\UE_5.9' -Sample 'D:\GameAnimationSample' -Pack 'E:\Companion-Transfer.zip' -Model 'E:\Avatar.vrm' -Verify -Run
```

Exit Companion before running setup again. It keeps the current working character unless you supply `-Model`. It preserves existing sample files and refuses to overwrite conflicting motion files. **Setup.cmd** reruns the build and checks. `-CheckOnly` checks prerequisites and motion data without writing files. `-SkipWhisper` skips the speech recognition download. Install it later with `./setup-whisper.ps1`. `-Verify` runs the conversation self-test, validates the motion library on the saved rig and exercises several transitions. See `artifacts/build-desktop.log`, `artifacts/life.log`, `artifacts/setup-voice-test.txt` and `artifacts/desktop.log`.

For development, `./desktop.ps1 -Setup` calls the same installer. Rebuild code with `./desktop.ps1 -Build`, run the general desktop test with `./desktop.ps1 -Smoke` or open Studio with `./desktop.ps1 -Menu`. The standalone editor preview below still uses Python and a CMU walk.

## Companion Studio

The purple cat lives in the Windows notification area while Companion runs. Click it to reopen Studio or right-click for quick actions, including **Exit Companion**. Windows controls whether it appears beside the clock or under the hidden-icons arrow. Closing Studio leaves the tray icon active.

Right-click the desktop character or launch with `./desktop.ps1 -Menu`. Escape or the close button hides Studio and leaves the companion running. Shift + right-click opens quick actions, including window travel, seating, monitor changes and direct loading.

- **Models** shows saved VRMs, humanoid GLBs and the original model. Choose **Use model** or double-click a card to change appearance. Changing the model keeps the conversation, name, personality and voice. The pencil edits the gallery label only. Set the name she answers to in **Settings → Profile**.
- **Import model** opens a local file picker. Choose a self-contained, skinned VRM or humanoid GLB up to 200 MB. Let the Unreal importer finish. Studio adds the result to the library and selects its preview. Your active character stays in place until you switch.
- **Behavior** changes size and mode for this session. The six switches persist across launches in `Saved/DesktopOptions.txt`. Turning off an automatic activity ends it and prevents new starts in Explore. An active prop is packed away. Explicit requests still work. Cursor gaze controls idle tracking. Spring motion depends on the rig.
- **Animations** filters the installed motion library by title or category. Click a result to play it on the desktop character. **Portal props** starts an interaction or puts the item away.
- **Chat** and **Settings** open the shared conversation panel. **Voice & mic** controls speech and microphone preferences. Use ▶ beside a voice to hear its existing sample without selecting it or using speech credits. **Generate preview** uses ElevenLabs credits for a custom mood. [Voice setup](docs/Conversation.md) covers the model options.

Unreal renders each missing portrait offscreen using the saved mesh. It caches the full-body image and local library index under `apps/Companion.Unreal/Saved/Gallery`. Studio uses these files for gallery cards and still previews. Behavior, Animations and Portal props show the live character from Unreal's transparent avatar buffer. The live view runs at up to 30 FPS and pauses when hidden. Only the overlay render is shared. Separate window effects such as the swirling portal can appear only on the desktop.

Studio highlights the current motion and reports its playback progress. **Stop** cancels a pending motion or ends a playing clip. A standing request may first require standing up, stowing an item or landing. The latest manual selection takes priority. **Put item away** ends a prop routine. The phone, book, coffee, umbrella and yo-yo actions use the prop controls. An animation from the motion list plays its skeletal motion alone. No chat account or network connection is needed to browse characters.

After the thumbnails are ready, run `dotnet artifacts/voice/Companion.Core.dll --studio-test artifacts/studio` to render all four pages and check their controls. Run `./desktop.ps1 -VoiceSmoke` to verify the private connection, resize, behavior flags, a switch to another saved VRM when available, and a return to the original before the expression test. Add `-Menu -Model 'D:\Avatars\test.vrm'` to exercise the preview import path. The import can add a library entry. Smoke mode preserves the active character and saved switches.

With the full local motion bank and saved models, run `./desktop.ps1 -StudioSmoke` after closing the overlay. This starts a temporary Unreal instance and drives the WPF controls. It checks character switching and restoration, option acknowledgments, size, all modes, changing preview pixels, search, stop, shuffle, prop use, and a confirmed start for every listed motion. The test interrupts each clip after it starts. Check `artifacts/studio/live.txt` for the last step. Run `-LibrarySmoke` separately for full-bank pose validation and longer transition checks.

## Conversation and voice

Install the .NET 10 SDK with Windows desktop support. Use `./desktop.ps1 -Build -Talk` or right-click the avatar and choose **Chat**. Run `./setup-whisper.ps1` once for local hold-to-talk. In **Chat**, choose the name button or **Always listen** to start hands-free. Click the small mic next to the avatar to stop. **Settings → Check-ins** controls conversation frequency. In **Settings → Screens**, check **Include screens with every message** and click **Start sharing all screens** to share fresh images with typed and spoken questions for this session. **Chat → History** searches the local archive. Saved chats have no message count limit. Search for an OpenAI model in **Settings → Profile**. Use **My key** to filter the list to supported models listed for your saved key. Click **Save and chat**. Each option shows standard input and output prices in USD per million tokens. ElevenLabs provides optional speech. See [Phase 3 setup and data flow](docs/Conversation.md) for controls, privacy, troubleshooting and the offline voice test.

## Desktop controls

| Input | Result |
| --- | --- |
| Drag the character | Pick her up, swing her and release near a window edge or floor |
| Shift + vertical drag | Resize the live render |
| Right-click | Open Companion Studio |
| Shift + right-click | Open quick actions for travel, gestures and direct character switching |
| Middle-click | Exit |

**Explore desktop (automatic)** is the default. She wanders, notices pointer movement, sometimes waves for attention, plays a short game of chase, or sits down to rest. A game ends after two catches, a few seconds of stillness, low energy or a 6–11 second time limit. Invitations and travel have separate cooldowns. Movement, idle time and a local energy value drive these choices. The character does not need an AI service, camera or screen capture.

**Stay here** suspends automatic activities. Selecting **Explore desktop (automatic)** resumes them. Dragging interrupts play. You can also use the following Shift + right-click actions to try the props immediately.

| Action | Behavior |
| --- | --- |
| Pull up a chair / Sit at bottom of screen (chair) | Open a swirling portal, reach for the chair and pull it into place. In Explore this also happens automatically when no suitable window edge is available on the current display. |
| Stand up | Stand and send the chair back through the portal. |
| Climb to screen above / Climb to screen below | Extend a ladder through a portal, climb and retract it through a second portal at the destination. The menu shows available directions when screens share enough horizontal space for the character. |
| Jump to next monitor | Use the original jump even with a screen above. |

### Portal props

In **Explore desktop (automatic)** she can take a break when the cursor is still for eight seconds or she has been seated for four. There is a 14–30 second cooldown after putting a prop away. She shuffles the five activities and finishes the set before starting another. A quiet break can happen while standing, sitting on a chair or perched on a window.

Use **Right-click → Portal props** to try a specific activity in any mode. Choose **Put item away** to end it early. Picking her up or losing her window interrupts the activity. When she finishes on her own, she opens a second portal and returns the item. The handheld projector is part of each routine. She turns through the spine and chest, then raises the projector. On the return shot she lowers the item to leave room for the beam. Her wrist turns the prop toward the opening on either side of the screen. She lowers the projector, guides the item into the portal and opens her fingers before withdrawing her hand.

The desktop uses Unreal Full Body IK to distribute reaching between the spine, shoulders, hips and limbs. It pins the seated pelvis and restores standing foot targets. A second pass aligns each wrist. Switching avatars rebuilds the solver from the new skeleton.

The hand solver measures each mapped finger and estimates pad thickness from knuckle spacing. It starts with a pose for the activity, then adjusts individual bends, spread and thumb opposition against the moving prop. Collision tests use simple shapes from the rendered prop parts. The flat ladder uses virtual rails. Steam, flashes and the beam do not block fingers. Loose gloves, unusual skin weights and fast changes of grip can still show some clipping. Missing finger chains retain their base pose. Hands without sufficient knuckle mappings use wrist placement.

| Activity | What to look for |
| --- | --- |
| Phone and selfie | Swipes, extends her arm, smiles and poses. The flash is a visual effect. The phone never takes a photo or accesses the camera. |
| Read a book | Supports the cover with both hands, follows the lines and flips a page. |
| Sip coffee | Keeps the cup level as she carries it, tips it around the rim for a sip and turns the handle back toward the portal. |
| Twirl an umbrella | Unfolds the canopy, raises it and looks up as it spins. |
| Play with a yo-yo | Flicks her wrist and follows the spinning toy down and back. |

The portal is a transparent, click-through effect behind the props. The application generates the spiral, animated rim and sparks locally. The chair, hand pose and gaze share a reversible timeline. Sitting on an exposed window edge still works without summoning furniture.

Select **Chase cursor** or start with `./desktop.ps1 -Run -Chase` to keep her attention. Move slowly for a walk and pull away quickly to trigger a run. Long pursuits can trigger a sprint. Hold the pointer just to either side at shoulder height for a catch. Dodge during the swipe to make her miss. Catching is visual only. The companion never warps, locks or clicks the pointer. Eye movement needs mapped eye bones. Smiling, ear flicks and tail swishes use the features available on the selected model.

Window seating needs an exposed top edge wide enough for the character with headroom above it. When no suitable edges are exposed, the menu offers a chair at the bottom of the display and a jump across the desktop. Choosing the bottom seat puts the companion in Stay here mode. Restore or move a window to expose a seat. The companion tracks changes in window geometry and drops from the current seated height when its window closes or disappears. A fall uses the airborne loop and landing recovery, with no stand-up, jump impulse or takeoff animation. The scanner reads window bounds, visibility and stacking order. It does not inspect text or capture desktop images.

### Desktop animation library

Right-click the avatar and open **Animations**. Choose **Surprise me** for a contextual gesture, search for a specific take or use **Stop** to release the pose. Try **Attention → Two-hand wave**, **Dances → Twist** and **Seated → Thumbs up**. A seated request can bring out a chair first. Full-body previews return to the desktop floor. In **Stay here**, previews are manual. A direct preview during **Chase cursor** switches to Stay here. Select **Explore desktop (automatic)** to resume wandering.

Explore chooses gestures based on posture, recent clips and pointer stillness. It leaves hands free during travel, follows a prop or ladder's timing while busy and picks short breaks between actions. Full-body dancing requires floor support. Larger stunts, combat and death reactions are available as explicit previews. These previews play in place. Use the portal menu for interactions with actual objects.

For the local [before and after player](artifacts/review-after/index.html), search by category or title, choose a clip and use the arrows to inspect frames. The silent comparison is generated on this machine and stays outside version control. [Full motion review](docs/MotionReview.md) explains the checks and regeneration steps. The [gallery report](artifacts/gallery-review/index.html) compares full plays and midpoint interruptions across saved characters.

The transfer ZIP restores `DesktopMotions.bytes` and `HandMotion.bytes` in `apps/Companion.Unreal/Saved`. It pins the reference set by SHA-256. Rebuilding the clips from source is optional. With `local/Mixamo/Collection/sources.csv` and the matching FBXs, the desktop launcher refreshes the bank when the collection or bake tools change. Run `python -B tools/BakeLibrary.py` to force a refresh. Update the reference sizes and hashes in `tools/MotionPack.ps1` after deliberately changing the library. Native desktop behaviors use Epic content and can still run separately. Full setup requires the reference library.

```powershell
./desktop.ps1 -Build -LibrarySmoke
./desktop.ps1 -LibrarySmoke -Model 'D:\Avatars\my-character.vrm'
./desktop.ps1 -Smoke
```

The focused test checks the 204-take collection against the active skeleton, measures upper-body rotation steps during playback and exercises automatic choice, switching, stopping and chair transitions. Inspect `ShotMotionAuto.bmp`, `ShotMotionWave.bmp`, `ShotMotionDance.bmp` and `ShotMotionSeat.bmp` under Saved. Smoke tests use a click-through avatar. See [motion sources and selection](docs/Mixamo-selection.md) for the offline viewer and retargeting details.

### Hand motion from Mixamo

The desktop samples four local Y Bot clips. **Breathing Idle** and **Sitting Idle** provide independent, looping finger poses. The latter also gives the hand position along each thigh. **Aim Pistol** supplies the seated lift. A reversed segment of **Pistol Aim** supplies the standing draw. The companion fits those timing curves to its own reach, then aims at the portal. The index follows the switch, while the other fingers curl around the handle. Epic Pose Search still handles travel.

To rebuild this optional layer, save the following [Mixamo](https://www.mixamo.com/) exports to `local/Mixamo/` as Collada ZIPs with **Without Skin**, **30 FPS**, **no keyframe reduction**, the default trim and no mirroring. Clip variants matter.

| ZIP file | Mixamo description |
| --- | --- |
| Breathing Idle.zip | Breathing Idle |
| Sitting Idle.zip | Sitting in chair, hands resting on thighs |
| Aim Pistol.zip | Aim pistol while sitting |
| Pistol Aim.zip | Pistol aim to holster idle |

Run `python tools/BakeHands.py` from the repo root with NumPy installed. Restart Companion to pick up `apps/Companion.Unreal/Saved/HandMotion.bytes`. Keep both the source and the cache local. A missing cache falls back to procedural poses. Re-bake after clearing Saved. Check for `HAND motion=Mixamo` at startup.

The smoke tests capture `ShotLap.bmp` and `ShotGun*-*.bmp` in Saved. With mapped fingers, they check the forearm-to-palm angle and alignment with the barrel during both shots. The focused test also records the draw and release as `ShotDraw*.bmp`. Geometric tests use estimated pads and prop shapes. Inspect the preview frames for each outfit, especially bulky gloves and sleeves.

## Local avatars

To switch immediately on import, choose **Load VRM or GLB...** from the Shift + right-click menu or launch with `-Run -Model 'D:\Avatars\my-character.vrm'`. The current avatar stays visible while a separate Unreal commandlet imports the new mesh. The menu shows when import is in progress. The previous animation keeps running while you browse. Selecting a saved character supersedes an outstanding import, and choosing another file queues it behind the current import. Open **Saved models** to switch back to the original or reuse any model imported here. Re-selecting the same file reuses saved assets. A successful selection persists in Saved/AvatarPath.txt. Imported assets stay under Content/Private. Both views keep the selected mesh at the highest level of detail and request its full texture mip chain. Large avatars can require more GPU memory. See Saved/AvatarImport.log if import fails.

Use a self-contained humanoid VRM 0.x or 1.0 with embedded resources up to 200 MB. Plain GLB remains a separate basic path for skinned humanoids with recognizable bone names and matching skin palettes.

## Automatic VRM setup

Shift + right-click the character, choose **Load VRM or GLB...** and select a VRM. The first import builds the mesh, materials and retargeter in a separate Unreal process. Allow time for shader compilation. The existing avatar remains available. On success the desktop switches characters. Open or reopen Motion Lab to compare the saved character with Epic's mannequin. For VRMs imported before this feature, choose the source file once to upgrade its saved entry.

| Feature | What the importer reads |
| --- | --- |
| IK | VRM human bone assignments, rest orientation and limb chains. The importer aligns arms and legs with Epic's source rig. It skips absent optional shoulder, neck, toe and finger mappings. |
| Hair and accessories | VRM 0 secondary animation or VRM 1 spring joints, stiffness, drag, radii and body colliders. Capsules use a row of spheres. Named hair, ear and tail chains can also work without authored springs. |
| Expressions | Weighted VRM blend shape groups or morph binds for supported facial presets. The importer combines contributions across meshes and uses separate left and right blinks for a combined blink when needed. |
| Materials | Each MToon slot receives its own textures, shade ramp, rim, emission and optional outline. Other material slots keep their imported materials. |

An avatar must include a skinned humanoid with hips, spine, head and both arm and leg chains. Meshes may use different joint orders. Only joints carrying vertex weights must agree on their inverse bind transforms. Use an upright rest pose. Missing facial geometry, extra bones and textures cannot be inferred. Material-only expressions, custom shaders, conflicting bind transforms, exact spring simulation and pixel-identical MToon rendering are outside the current implementation. Shading uses a camera-relative light and approximates transparency and outline widths.

The importer keys generated assets by file contents and profile version. Mesh and shader assets live in `Content/Private/Life` and IK assets in `Content/Private/Retarget`. Per-model `Motion_*.txt`, `Rig_*.txt`, `Yaw_*.txt` and `Mesh_*.txt` files in Saved link these assets to the runtime. The desktop and lab resolve the selected mesh's own rig before trying the legacy global pointer. Keep Saved and Content/Private together. The optional `prepare-life.ps1 -Model <file>` command uses the same importer offline.

## Motion Lab

After selecting the avatar in the desktop app, run the lab directly. The first command runs automated checks. The second opens the interactive lab.

```powershell
pwsh -File ./playground.ps1 -Test
pwsh -File ./playground.ps1 -Run
```

The launcher requests a DPI-aware window and sizes it in physical pixels using the display resolution, up to 3600×2250 by default. Pass `-Width 2560` for a smaller 2560×1600 window. The lab requests 100% render resolution and tracks the refresh rate of the display containing its window. The FPS readout measures game frames over a two-second interval. The corresponding log includes the 95th percentile frame time. Screenshot capture during automated tests temporarily lowers throughput.

The left pad shows Epic's UEFN mannequin and the right pad shows the selected avatar. Both use the same source pose and clock. The lab samples specific clips in place to isolate retargeting from desktop travel and Motion Matching. It preserves vertical movement and turning. Jump blends between takeoff and landing. Grab adds a procedural movement to idle. With Loop enabled, Sit down and Stand up alternate to keep the motion continuous. The bench follows each skeleton's hip position to illustrate the seated pose.

| Control | Action |
| --- | --- |
| Motion buttons | Compare idle, walking, running, turning, jumping, sitting down, standing up, crouching and grabbing |
| Space or Play / Pause | Start or pause both characters |
| Drag the timeline or use left / right arrows | Pause and scrub or step one source frame |
| R or Restart | Return to the start of the current clip |
| V or the view buttons | Cycle through front, three-quarter, side and back |
| Face (F) or Feet (B) | Follow the avatar in close-up. Press the active control again for the side-by-side comparison |
| E or Expression | Cycle Auto, Neutral, Smile, Joy, Surprise, Angry, Sorrow, Wink and Blink |
| P or Physics | Toggle secondary motion |
| T or Ear twitch | Trigger a flick and resume playback |
| Y or Tail swish | Trigger a swish and resume playback. Try Back view |
| I or the retargeting button | Compare IK + FK with FK only on the same avatar |
| Loop and speed buttons | Toggle repetition and choose 0.25×, 0.5×, 1× or 1.5× |
| Escape | Close the lab |

For manual debugging only, `-Rig` reads `Saved/AvatarPath.txt`, creates local source and target IK rigs in `Content/Private/Retarget` and writes `Saved/RetargetPath.txt`. Re-running it resets the generated retargeter's operations and target pose. Duplicate that asset before customizing it manually. The lab requires a matching mesh. The desktop uses the native solver when the saved rig matches and keeps its existing grounding and interaction layers.

`-Test` checks for an IK pose difference on each motion, samples the entire jump at 60 Hz for out-of-bounds hips and writes `Saved/Lab0.png` through `Saved/Lab10.png` and `artifacts/lab-smoke.log`. For the enhanced profile, it also checks the facial poses and secondary motion, and captures Lab11 through Lab15. To inspect foot contact, pause Walk in Side view, step through heel strike and toggle IK. Check the separate desktop build for sliding during actual travel.

## Motion and validation

Epic's animation blueprint searches locomotion, jump and landing databases. The desktop controller steers the physical character and maps flight to the chosen screen target. Bench entry, seated idle and exit sample Epic's authored bench sequences, blended with the live pose. Drag reactions, waving, reaching and named ear and tail bones use procedural layers. Uploaded VRMs use their own generated profile. The launcher runs UnrealEditor in game mode. The frame limiter tracks the display containing the avatar. Four asynchronous GPU staging slots feed the Win32 layered window. The quick actions menu reports successful frame submissions per second alongside the monitor refresh rate. This measures overlay updates, not the frames ultimately displayed by the Windows compositor. Larger render surfaces can reduce throughput.

The dual-display smoke test creates two temporary framed windows, visits both, closes the second while seated, checks the fall and recovery poses, moves to the other display and simulates cursor pursuit and pickup. It checks gait changes, gaze, both wrists, a close catch and a deliberately missed swipe. The final stages exercise an invitation, an automatic chase, automatic and manual chair seating, standing up, and climbing both ways on stacked displays. On stacked displays, the test also checks both chair portal transitions and all four ladder transitions, including portal visibility, click-through style, bright pixels and final cleanup. The `ShotPortal*.bmp` previews combine only Companion layers over a solid background. The test uses simulated input without moving the user's mouse, resizes to 1400 px and briefly opens the quick actions menu beside the avatar. The log includes the menu bounds and the horizontal space reserved for the avatar. Pass `-Smoke -Model <path>` to try an import without replacing the saved selection. The final prop sequence starts an automatic activity, then checks seated and standing gestures, wrist targets, both portal passes and cleanup. The CONTACT lines report mapped digits, body solver activity, standing foot drift and per-prop contact during established grips. Penetration measures the estimated deepest intersection per tested digit before and after correction, averaged in percent of the capture width. It is a proxy for skin contact. A requested test model must load successfully for either test to pass. The TRANSFER lines record the portal side, yaw and upright alignment on pickup and return. Both tests check the direction of each item, limit angular speed during transfers and check that the mug stays level between sips. The MOTION summary reports the peak sampled arm joint speed in degrees per animation second, plus the maximum handle and barrel alignment errors in percent of the capture width during full beam extension. To exercise the mirrored poses, run the game with both `-CompanionSmoke` and `-PocketSmoke`. This focused test writes extra `ShotMotion*.bmp` previews. Preview frames are named `ShotPocket0.bmp` through `ShotPocket5.bmp`. The test writes frames to Saved and logs to artifacts/desktop.log.

## Run the preview

Install Unreal Engine 5.9, PowerShell 7 and Python with pip. Use a normalized VRM 0.x model with a translation-only rest pose and matching skin joint lists. If you already have a character selected in the Companion desktop app, omit the environment variable.

```powershell
python -m pip install -r requirements.txt
python tools/PrepareWalk.py
$env:COMPANION_AVATAR = 'D:\Avatars\my-character.vrm'
pwsh -File ./unreal.ps1 -Walk
pwsh -File ./unreal.ps1 -Walk -Open
```

The launcher looks for UE_5.9 under your user profile in Epic Games. Pass `-EngineRoot 'D:\Epic Games\UE_5.9'` for a different installation. Build the project module first with desktop.ps1 -Build, then use the launcher so it can copy the engine configuration template. The preview opens a temporary animation in the editor. Close it without saving to regenerate it later. The entry map is empty. The generated GLB contains the avatar and stays in the ignored Saved folder.

## Animation sources

See the [Mixamo shortlist and playback priorities](docs/Mixamo-selection.md). On the development machine, open [Motion library](artifacts/mixamo/index.html) and choose **Recommended first** to review 19 clips. Rebuild the offline preview from the local FBXs with `python tools/IndexMixamo.py`. Check it with `python tools/TestMixamo.py`.

- Run `pwsh -File tools/Inventory.ps1` to index installed Unreal mannequin locomotion assets and optional binary FBX exports under `local/Mixamo`. The local CSV in artifacts records available files, not database entries.
- Desktop locomotion uses [Epic Game Animation Sample](https://www.fab.com/listings/880e319a-a59e-4ed2-b268-b32dac7fa016) for native motion matching. It is a separate download. Use the Collada settings under [Hand motion from Mixamo](#hand-motion-from-mixamo) for the four hand tracks. For the separate FBX inventory, export binary FBX without skin at 60 FPS and keep the files local.
- [PrepareWalk.py](tools/PrepareWalk.py) retrieves and verifies CMU trial 02_01. [BakeMotion.py](tools/BakeMotion.py) can rebuild the larger 46-clip library with the listed BVH trials in artifacts/mocap. Only the first walk is connected to the preview.

The data used in this project was obtained from mocap.cs.cmu.edu. The database was created with funding from NSF EIA-0196217. BVH conversion by Bruce Hahne (cgspeed). [Source mirror and notes](https://github.com/una-dinosauria/cmu-mocap).

## Development

Keep personal avatars, third-party content, editor-generated configuration and local exports outside source control. The prototype uses Unreal Interchange. Direct VRM4U loading crashed during initial testing. The existing Unity desktop player remains separate.
