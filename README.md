# VocalLens for FL Studio

A vocal-processing VST3 plug-in for Windows, written in C++20 with JUCE 9.

**[Watch the 80-second demo](https://youtu.be/9nBHXAoYfxk)**

![The Studio page: a two-stage compressor over the spectrum of voice and beat](docs/studio.png)

![The Check page: how loud the voice is against the beat](docs/check.png)

*Both pictures were drawn by the test program from sample data.*

**Engineering highlights**

- A voice chain that measures the voice and beat, with loudness-matched comparison
- Hosts third-party VST3 plug-ins behind its own controls, and scans them in a separate process
- Tests that measure what each module does to sound (`tests/`), and a pluginval strictness 10 step in the build

**How AI was used:** this project was built with heavy help from Claude, and the commits carry co-author trailers.

A complete voice chain: clean-up, smoothing, de-ess, level riding, compression, tone, warmth, room in the beat, reverb and echo. Nothing changes until you move something. It gives you tools and a fair way to hear them; it never says what is right.

**Still in development:** things can change or break; the window says so under the name. **State:** version 0.4.0, tested by machine, and used in FL Studio to record the demo above (2026-12-30): the window, the Check page, the ear check and your own plug-ins behind the tools. An export has not been tried with this version. 0.3.0 was tried once (2026-12-26): two copies found each other, no clicks, settings came back after reopening. Save your project first.

**What one listener heard, blind** (0.2.0, ten songs, "Up front" with Smooth, Ride and Uncover doubled, everything equally loud): the chain beat the untouched voice 8 times in 10. Against the same chain *without* Smooth, Ride and Uncover it won 7 of 20 and lost 10. So this listener preferred the chain, and **there is no proof that the three modules that listen to voice and beat add anything**. Judge them by ear: switch them on and off.

## Install

FL Studio loads this kind of plug-in (VST3) only from one Windows folder, so copy it there:

```powershell
Copy-Item .\dist\VocalLens.vst3 "C:\Program Files\Common Files\VST3" -Recurse -Force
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

1. Play the **loudest** part of your song, usually the hook, and press **Learn**. VocalLens then knows how loud your voice arrives, and every control measures from there. After about 8 seconds of singing it has enough, and it goes on getting better until the song stops or you press **Stop listening**. If a later part comes in much louder, the window says so: learn again on that part.
2. Load a preset to start from, or move one control. **Everything is at rest until you do.**
3. Judge it fairly: **Before** plays your untouched voice exactly as loud as the result, so louder cannot fool you. **Change only** plays just what was added or removed.

**Reading the window.** The big word is the module you are working on. Your voice stretches its letters, and the stripes behind it are the moments you just sang. Press another name to open that module; its colour fills the window. If Windows animations are switched off, the ambient movement stops and everything else works the same.

| Module | What it does |
|---|---|
| Clean | Low cut with 12, 24, 36 or 48 dB per octave, and turns down spill between the lines |
| Smooth | Holds back single tones that ring out |
| De-ess | Softens S and T, equally on quiet and loud lines |
| Ride | A slow hand on the fader. It can follow the beat |
| Press | Two compressors in a row: one for the body, one for the peaks |
| Tone | Body, Presence, Air: each with its own frequency and steepness |
| Warm | Harmonics, like driven tubes or tape |
| Uncover | Moves the voice's energy to where the beat covers it, at the same loudness |
| Wide | Opens the voice to both sides, or folds doubles into one point. *Centre below* keeps the low part in the middle |
| Space | Reverb and echo that step aside while you sing |

**The points on the graph** (Clean and Tone): drag sideways for the frequency, up and down for the amount, turn the mouse wheel over a point for the steepness. Shift moves finely, a double-click brings the whole point back to rest. One drag is one Undo. In Tone the two small knobs beside Body and Air show the frequency and steepness of the point with the ring, which is the one you touched last.

**How wide the voice is** shows under every tool's name: the bar grows to both sides, its hollow ends are what one speaker does not play. **One speaker**, beside *Before* and *Change only*, lets you hear that. It never gets into an export. With VocalLens's own Wide, one speaker plays exactly what it played before; with somebody else's that depends on the plug-in. There is no right width, and nobody has judged by ear yet how Wide sounds.

### Your own plug-ins behind the tools

Under the big figure stands **Runs on VocalLens**. Press it, and the floor rises with every plug-in on your computer that can do this job. Choose one, or two in a row for Ride, and the tool is **mapped** to it: your dials keep their meaning, and VocalLens moves the plug-in's own controls. Swap Pro-Q 4 for a Pultec and the same setting stays the same change; the colour is the new plug-in's.

| Tool | Runs on |
|---|---|
| Clean and Tone | one EQ or channel strip, for both |
| De-ess | a de-esser |
| Ride | one compressor, or two in a row |
| Warm | a saturator or tape machine |
| Wide | a widener or doubler. One without a width control plays as it stands, and Width says how much of it is heard. Folding (left of the middle) stays VocalLens's own |
| Space | a reverb. The echo stays VocalLens's own |

Smooth, Press and Uncover stay VocalLens's own.

- **The first time** it looks through your plug-ins, about two and a half minutes for 287 files here. It remembers them.
- **Each new plug-in is learned once**, from a second to a minute, by measuring it. Until then you hear VocalLens itself. What was learned is saved in the project.
- **Opening it holds the window up for a moment**, a few seconds for some plug-ins.
- **Open its own window** and the plug-in leads: turn anything, or load one of its presets, and what you hear is what stays. Close it, and VocalLens's dial goes to where the plug-in now stands. Loudness is matched throughout, slowly while the window is open.
- **Move a frequency or a steepness** and VocalLens does that band itself at once. A second after you let go, your EQ learns the new place and takes over again behind a short dip in the sound, but only if it has a control that comes close. If not, the band stays with VocalLens.
- **What a plug-in cannot reach, VocalLens adds**, and says so. A Pultec has no presence control, so Presence stays with VocalLens.
- **Delay:** some plug-ins need time. VocalLens tells FL Studio, and everything it compares waits as long.
- **On a computer without the plug-in** VocalLens does the work itself, says what is missing and keeps its settings in the project.
- **Risk:** the chosen plug-in runs inside VocalLens. If it crashes, FL Studio goes with it. Save first; **Make bridged** in the plug-in wrapper's menu should keep both apart from FL Studio (not tried).
- **Cannot be chosen:** FL Studio's own effects, and plug-ins that only exist as VST2.

**The copy on the beat** can do something too: turn up its Uncover, and the beat steps back where the voice needs room. It needs no cable either. Up to 24 copies in one project find each other; a connected side-chain always comes first.

A and B hold two settings each with its own undo. Your own presets are plain files in `Documents\VocalLens\Presets`. **They carry the whole chain:** your plug-ins, their settings and what was learned about them come back with the preset, without learning again. A name you have used already is replaced only after a second Enter. One Undo brings the previous chain back. The built-in presets leave your plug-ins alone. A and B share the same plug-ins.

**The presets were set by machine measurements, not by ear.** Take them as places to start.

## The Check page

1. **Play your song.** The coloured line is your voice, the dots are the beat. In the filled parts the beat is louder.
2. **Read the level.** Two bars show voice and beat on one scale: only while you sing, without the deep bass, over about the last 30 seconds of singing. The number between them is the distance.
3. **Say what you want and press Match.** The slider beside the bars is your wish, the full triangle shows it on the scale, and a hollow one shows a reference if it knows its voice. *Match* moves the voice there, *Undo* takes it back. VocalLens has no opinion about the right distance.
4. **Type your faders.** No DAW tells a plug-in where its faders stand. Type what yours shows, or the reading is off by that much. If the beat comes from the other VocalLens, the level appears once the beat's fader is typed.
5. **Start the ear check.** Play the fullest part and a quieter one until it has heard enough, then stop your song.
6. **Set the voice four times**, each time from far off. Then compare twice without knowing which is which.
7. **Use this level** or **Keep my mix**. If you change compression later, check again.

**A reference song:** drop a finished song on the window to see its tone beside yours. To see how loud its *voice* is too, use the coach page of VocalLens Core: do a check with a reference there, press **Save the reference file for the plug-in**, and drop that file on the window.

**Warnings** come up by themselves, only for four faults that can be measured: clipped peaks, hiss, mains hum, and this same take already in the beat. Each needs 10 seconds of song or more. After you fix one, stop your song and start it again: the warning goes after about 30 seconds. If the song just plays on, it can take up to two minutes. No warning does not mean that all is well.

## Please try these by hand

| Try | It should |
|---|---|
| Press Learn, load "Up front", switch between Before and the result | stay equally loud, without a click |
| Move every control while the song plays | never click or crackle |
| Save, close and reopen a project with a changed Studio | bring everything back |
| A second copy on the beat, **On the beat**, nothing connected | show the beat's dots in the copy on your voice within a second. Set up in under a minute |
| Play with the beat connected | show both, and a level that fits what you hear |
| Turn the beat's fader down 6 dB | raise the number by about 6 dB |
| Do a whole ear check | play its own part while your song stands still, with no clicks |
| Press play in FL Studio during the check | go quiet and ask you to stop the song |
| Close and reopen the window during the check | carry on where you were |
| Space, arrow keys, A and B | work when **Typing Keyboard Priority** is on (a keyboard icon above the window) |
| "Smart disable" on for VocalLens | still play the check. If not, switch it off for VocalLens and note it |
| Record a line far too loud, play it, then play a clean one | warn about clipping, and drop the warning after about 30 seconds of the clean one |
| Use a level, save, close, reopen the project | keep the level |
| **Runs on** under Tone: choose an EQ, turn the dials, then swap it for another EQ | keep the same change, with another colour and no click |
| Ride on two compressors, save, close and reopen | bring both back at once, without learning again |
| Export the song | sound the same as in FL Studio, with the level in use |

## Give it to testers

`.\package.ps1` puts the tested plug-in, `testers\Read me first.txt` and the licences into one ZIP in `VocalLens testers` in your user folder. It stops if a name or folder of this computer is inside, or if the plug-in would need Microsoft's runtime installed. JUCE's free Starter licence covers this up to 20,000 USD a year (read on 2026-12-27; not legal advice).

## Build

On Windows, with MSVC, CMake, Ninja and a [JUCE 9.0.7](https://github.com/juce-framework/JUCE) checkout, from an **x64 Native Tools Command Prompt**:

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DJUCE_DIR=C:/path/to/JUCE
```

```powershell
cmake --build build
```

```powershell
ctest --test-dir build
```

The plug-in is then in `build\VocalLens_artefacts\Release\VST3`. The engine tests take several minutes. The chain tests include a CPU-time limit (`cost`), which can fail on a slower or busy computer.

`.\build.ps1` compiles, runs the chain and engine tests and pluginval, and puts the result in `dist`. It needs MSVC, CMake, Ninja, JUCE 9.0.7 and pluginval in one tools folder (`-Tools <folder>`, default `C:\VocalLensTools`; see `build.ps1` for the layout) and a build folder (`-BuildDir <folder>`).

| Where | What |
|---|---|
| `src/Coach.h`, `src/Studio.h` | what the window may ask of the engine: the check, and the voice chain |
| `src/engine/Chain.*` | the voice chain itself |
| `src/engine/Board.*` | controls, presets, A/B, undo |
| `src/engine/Wire.h` | how the copies in one project hear each other |
| `src/Picker.h`, `src/engine/Cast.*` | the user's own plug-ins behind the tools: loading, playing, swapping, saving |
| `src/engine/Bench.*` | measures such a plug-in and maps VocalLens's controls to its own |
| `src/engine/PlugInList.*`, `tools/Scan.cpp` | finds the plug-ins, each file opened in a program of its own |
| `src/engine`, `src/PluginProcessor.*` | sound and measuring |
| `src/ui`, `src/PluginEditor.*` | the window: `Stage` paints both pages, `Glyphs` is the typeface, `Say` holds the sentences |
| `tests/ChainTests.cpp` | what each module does to sound, by measuring it |
| `tests/EngineTests.cpp` | sound, against the same numbers as Core (`golden_ear_check.json`, `golden_faults.json`) |
| `tests/RealPlugins.cpp` | by hand: the same settings through plug-ins that are installed here |
| `tests/Snapshots.cpp` | every state of the window at six sizes, by mouse and by keys |

## Licence

© 2026 Tyrese Flash. All rights reserved. The source is here to be read; no permission is given to reuse or redistribute it beyond what GitHub's terms allow. JUCE is used under its own terms ([juce.com](https://juce.com)). The IBM Plex Sans fonts are under the SIL Open Font License (`assets/fonts/IBMPlexSans-OFL.txt`). VST is a trademark of Steinberg Media Technologies GmbH.
