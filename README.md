# VocalLens for FL Studio

A complete voice chain: clean-up, smoothing, de-ess, level riding, compression, tone, warmth, room in the beat, reverb and echo. Nothing changes until you move something. It gives you tools and a fair way to hear them; it never says what is right.

**State:** version 0.3.0, tested by machine and tried once in FL Studio (2026-12-26): two copies found each other, no clicks, settings came back after reopening. An export and the Check page have not been tried there with this version. Save your project first.

**What one listener heard, blind** (0.2.0, ten songs, "Up front" with Smooth, Ride and Uncover doubled, everything equally loud): the chain beat the untouched voice 8 times in 10. Against the same chain *without* Smooth, Ride and Uncover it won 7 of 20 and lost 10. So the chain helps, and **there is no proof that the three modules that listen to voice and beat add anything**. Judge them by ear, with their power buttons.

## Install

FL Studio loads this kind of plug-in (VST3) only from one Windows folder, so copy it there:

```powershell
Copy-Item E:\VocalLens\vocal-lens-plugin\dist\VocalLens.vst3 "C:\Program Files\Common Files\VST3" -Recurse -Force
```

Then in FL Studio: **Options > File settings > Manage plugins**, and start the scan (**Find installed plugins**). VocalLens appears in the Browser under **Plugin database > Installed > Effects > New**. To remove it, delete `C:\Program Files\Common Files\VST3\VocalLens.vst3`.

## Set up, once per project

1. **A track for VocalLens.** Click the mixer track of your voice, then right-click the small arrow at the bottom of an empty track and choose **Route to this track only**. Put VocalLens on that track and leave its fader at 0 dB.
   Why: FL Studio's effects hear a track before its fader. On the voice's own track, a fader at -6 dB would make every number 6 dB wrong.
2. **The beat, the short way.** Put a second VocalLens on the mixer track of the beat, open **Clean** there and choose **On the beat**. The two find each other, with nothing to connect. That is enough for the Studio page. The check needs the long way, because this copy hears the beat before its fader.
3. **The beat, the long way.** Click the mixer track of the beat, then right-click the arrow of the VocalLens track and choose **Sidechain to this track**. (Not the one with "only": that mutes the beat.)
4. **Connect.** Only for the long way: above the VocalLens window, click the gear icon, then **Processing**. Under **Connections**, right-click the number of the second input and choose the beat's track. If VocalLens says both inputs carry the same sound, your voice is chosen there: change it, then leave the check and start again.

The beat must have no voice in it. VocalLens must be the last effect on its track.

## The Studio page

1. Play the **loudest** part of your song, usually the hook, and press **Learn**. VocalLens then knows how loud your voice arrives, and every control measures from there. If a later part comes in much louder, the window says so: learn again on that part.
2. Load a preset to start from, or move one control. **Everything is at rest until you do.**
3. Judge it fairly: **Before** plays your untouched voice exactly as loud as the result, so louder cannot fool you. **Change only** plays just what was added or removed.

| Module | What it does |
|---|---|
| Clean | Low cut, and turns down spill between the lines |
| Smooth | Holds back single tones that ring out |
| De-ess | Softens S and T, equally on quiet and loud lines |
| Ride | A slow hand on the fader. It can follow the beat |
| Press | Two compressors in a row: one for the body, one for the peaks |
| Tone | Body, Presence, Air. Drag the points in the picture |
| Warm | Harmonics, like driven tubes or tape |
| Uncover | Moves the voice's energy to where the beat covers it, at the same loudness |
| Space | Reverb and echo that step aside while you sing |

**The copy on the beat** can do something too: turn up its Uncover, and the beat steps back where the voice needs room. It needs no cable either. Up to 24 copies in one project find each other; a connected side-chain always comes first.

A and B hold two settings each with its own undo. Your own presets are plain files in `Documents\VocalLens\Presets`.

**The presets were set by machine measurements, not by ear.** Take them as places to start.

## The Check page

1. **Play your song.** The line is your voice, the lights are the beat. Where the line turns soft, the beat is louder.
2. **Start the ear check.** Play the fullest part and a quieter one until it has heard enough, then stop your song.
3. **Set the voice four times**, each time from far off. Then compare twice without knowing which is which.
4. **Use this level** or **Keep my mix**. If you change compression later, check again.

**A reference song:** drop a finished song on the window to see its tone beside yours. To see how loud its *voice* is too, use the coach page of VocalLens Core: do a check with a reference there, press **Save the reference file for the plug-in**, and drop that file on the window.

**Warnings** come up by themselves, only for four faults that can be measured: clipped peaks, hiss, mains hum, and this same take already in the beat. Each needs 10 seconds of song or more. After you fix one, stop your song and start it again: the warning goes after about 30 seconds. If the song just plays on, it can take up to two minutes. No warning does not mean that all is well.

## Please try these by hand

| Try | It should |
|---|---|
| Press Learn, load "Up front", switch between Before and the result | stay equally loud, without a click |
| Move every control while the song plays | never click or crackle |
| Save, close and reopen a project with a changed Studio | bring everything back |
| A second copy on the beat, **On the beat**, nothing connected | show the beat's lights in the copy on your voice within a second. Set up in under a minute |
| Play with the beat connected | show both, and a level that fits what you hear |
| Turn the beat's fader down 6 dB | raise the number by about 6 dB |
| Do a whole ear check | play its own part while your song stands still, with no clicks |
| Press play in FL Studio during the check | go quiet and ask you to stop the song |
| Close and reopen the window during the check | carry on where you were |
| Space, arrow keys, A and B | work when **Typing Keyboard Priority** is on (a keyboard icon above the window) |
| "Smart disable" on for VocalLens | still play the check. If not, switch it off for VocalLens and note it |
| Record a line far too loud, play it, then play a clean one | warn about clipping, and drop the warning after about 30 seconds of the clean one |
| Use a level, save, close, reopen the project | keep the level |
| Export the song | sound the same as in FL Studio, with the level in use |

## Build

`.\build.ps1` compiles, runs the chain and engine tests and pluginval, and puts the result in `dist`. The tools are in `C:\VocalLensTools` (list and licences: `vocal-lens-ai-os/ai/knowledge/phase14/install_log.md`).

| Where | What |
|---|---|
| `src/Coach.h`, `src/Studio.h` | what the window may ask of the engine: the check, and the voice chain |
| `src/engine/Chain.*` | the voice chain itself |
| `src/engine/Board.*` | controls, presets, A/B, undo |
| `src/engine/Wire.h` | how the copies in one project hear each other |
| `src/engine`, `src/PluginProcessor.*` | sound and measuring |
| `src/ui`, `src/PluginEditor.*` | the window |
| `tests/ChainTests.cpp` | what each module does to sound, by measuring it |
| `tests/EngineTests.cpp` | sound, against the same numbers as Core (`golden_ear_check.json`, `golden_faults.json`) |
| `tests/Snapshots.cpp` | every state of the window at six sizes, by mouse and by keys |
