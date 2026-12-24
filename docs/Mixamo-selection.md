# Mixamo clips for Companion

Open [the local motion browser](../artifacts/mixamo/index.html) after running the indexer. Choose **Recommended first** for the initial shortlist. Drag to rotate the preview, scroll to zoom, or pick a hand to inspect a grip. The player loops each take for review. A looping preview does not imply that the ends of the source take match.

The collection contains 204 distinct FBXs from 45 individual selections and seven packs. All ten motions in Female Locomotion Pack also appeared in Female Basic Locomotion Pack. The collection keeps one copy of each distinct set of connected animation curves. The existing Standing Greeting FBX and the four Collada hand tracks are separate.

## Playback priorities

| Priority | Candidate actions | Use and acceptance checks |
| --- | --- | --- |
| 1 | Shift weight, Neck roll, Stretch arms, Yawn | Give quiet moments some variety. Keep the feet planted, suppress large gestures while the user is interacting, and allow immediate interruption. |
| 1 | Two-hand wave, Reach for cursor, Reach over ledge, Beckon | Pick an invitation based on whether she is seated or standing. Aim the final reach with the existing cursor solver. Check both sides and cancel on drag. |
| 1 | Sit down, Stand up, Swing legs, Fidget feet | Pair the two chair transitions and align the hips with the seat. Try the small loops on window ledges, checking that the shoes clear the window. |
| 2 | Ladder mount, climb, two rungs, dismount | Match the hands and feet to the real rung spacing. Retain the existing descent until a downward take is tested. |
| 2 | Seated drink, Standing text, Pick up object, Pull chair | Mark the contact frames and fit the wrists and fingertips to the prop. The drink take starts standing. Trim the entry when she is already seated. |
| 2 | General conversation, One-hand question, Head Nod Yes, Relieved Sigh | Use short upper-body sections tied to dialogue. Preserve eye direction and avoid repeating gestures on every sentence. |
| 3 | Listening groove, Timid shuffle, Salsa side step, Arm wave | Try small celebratory motions on open floor space. Reserve large breakdance moves for explicit playback and check for off-screen limbs. |
| Reference | Projector, Magic, Magic movement, Gait and Action Adventure | Compare shoulder turns and portal casting, then audition jumps and landings. Keep the current gun socket, collision pass and Epic locomotion search in place during evaluation. |

## Local files

- Source takes live in `local/Mixamo/Collection/<category>/`. The adjacent `sources.csv` records original names, packs and curve signatures. Similar names have distinct aliases.
- Rebuild with `python tools/IndexMixamo.py`, then run `python tools/TestMixamo.py`. Use the NumPy and SciPy dependencies in requirements.txt. The review page is self-contained and includes sampled joint positions. Keep it and the exports local.
- The [clip list](../artifacts/mixamo/clips.csv) reports duration, the longest channel's key count, timing, moving joints and moving finger joints. Variable timing includes takes containing subframe keys. A finger counts if a local Euler channel changes by more than 0.25 degrees.
- The Y Bot previews center horizontal travel and use 30 samples per second, preserving vertical movement. They show the source skeleton without a mesh, props, retargeting or runtime IK. A static finger can still hold a pose. Motion counts alone cannot establish a good grip.

## Desktop playback

The desktop build samples all 204 source takes from a 60 Hz bank. Epic's Pose Search continues to choose locomotion. The desktop layer applies component-space rotation differences to the current VRM bind pose. It aligns the limbs and palms at load time, preserves bone lengths and skips missing optional joints. The separate Collada hand tracks and contact solvers still control the final prop grip.

Exploration uses a weighted choice, a recent history of eight clips and a cooldown. Attention, conversation, fidgets and small dances can play during a break. The bench, ladder, chair and portal states also sample matching actions at their own pace. Travel, loss of support, grabs and explicit commands take priority. When testing a new avatar, inspect a raised hand, a turn and a seated action. Numerical checks cannot guarantee clearance around every accessory or piece of clothing.

The right-click animation list offers every take, including previews that do not trigger a corresponding desktop action. Raw movement previews stay centered. To move between displays, summon objects or catch the pointer, use the actual desktop controls.
