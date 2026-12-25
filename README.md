# VocalLens for FL Studio

Listens to your voice and your beat while your song plays. It shows how loud the voice is over the beat, and helps you find the level that sounds right **to you**, by ear and without numbers. It never says what is right.

**State:** tested by machine, and tried once in FL Studio (2026-12-25): the voice had landed on the beat input, which step 3 of the set-up fixes. A whole check in FL Studio has not been reported yet. Save your project first.

## Install

FL Studio loads this kind of plug-in (VST3) only from one Windows folder, so copy it there:

```powershell
Copy-Item E:\VocalLens\vocal-lens-plugin\dist\VocalLens.vst3 "C:\Program Files\Common Files\VST3" -Recurse -Force
```

Then in FL Studio: **Options > File settings > Manage plugins**, and start the scan (**Find installed plugins**). VocalLens appears in the Browser under **Plugin database > Installed > Effects > New**. To remove it, delete `C:\Program Files\Common Files\VST3\VocalLens.vst3`.

## Set up, once per project

1. **A track for VocalLens.** Click the mixer track of your voice, then right-click the small arrow at the bottom of an empty track and choose **Route to this track only**. Put VocalLens on that track and leave its fader at 0 dB.
   Why: FL Studio's effects hear a track before its fader. On the voice's own track, a fader at -6 dB would make every number 6 dB wrong.
2. **The beat.** Click the mixer track of the beat, then right-click the arrow of the VocalLens track and choose **Sidechain to this track**. (Not the one with "only": that mutes the beat.)
3. **Connect.** Above the VocalLens window, click the gear icon, then **Processing**. Under **Connections**, right-click the number of the second input and choose the beat's track. If VocalLens says both inputs carry the same sound, your voice is chosen there: change it, then leave the check and start again.

The beat must have no voice in it. VocalLens must be the last effect on its track.

## Use

1. **Play your song.** The line is your voice, the lights are the beat. Where the line turns soft, the beat is louder.
2. **Start the ear check.** Play the fullest part and a quieter one until it has heard enough, then stop your song.
3. **Set the voice four times**, each time from far off. Then compare twice without knowing which is which.
4. **Use this level** or **Keep my mix**. If you change compression later, check again.

**A reference song:** drop a finished song on the window to see its tone beside yours. To see how loud its *voice* is too, use the coach page of VocalLens Core: do a check with a reference there, press **Save the reference file for the plug-in**, and drop that file on the window.

**Warnings** come up by themselves, only for four faults that can be measured: clipped peaks, hiss, mains hum, and this same take already in the beat. Each needs 10 seconds of song or more. After you fix one, stop your song and start it again: the warning goes after about 30 seconds. If the song just plays on, it can take up to two minutes. No warning does not mean that all is well.

## Please try these by hand

| Try | It should |
|---|---|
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

`.\build.ps1` compiles, runs the engine tests and pluginval, and puts the result in `dist`. The tools are in `C:\VocalLensTools` (list and licences: `vocal-lens-ai-os/ai/knowledge/phase14/install_log.md`).

| Where | What |
|---|---|
| `src/Coach.h` | what the window may ask of the engine |
| `src/engine`, `src/PluginProcessor.*` | sound and measuring |
| `src/ui`, `src/PluginEditor.*` | the window |
| `tests/EngineTests.cpp` | sound, against the same numbers as Core (`golden_ear_check.json`, `golden_faults.json`) |
| `tests/Snapshots.cpp` | every state of the window at six sizes, by mouse and by keys |
