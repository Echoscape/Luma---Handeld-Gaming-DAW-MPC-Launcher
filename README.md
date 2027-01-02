# Luma 8

A pocket groovebox by ECHOSCAPE: eight sound engines, drums, arps and Chop Lab's 2,100 chop recipes.
Made for the ANBERNIC RG Rotate (720 x 720, Android 12). The MPC launcher and the MPC plugin use the same sound engine.

**Status: 0.1.2, test build.**

If a button does nothing or does the wrong thing: Song > Set up buttons, then press each one once.

| Engine | Sound |
| --- | --- |
| Halo | Stacked analog saws and sub |
| Prism | Six-operator FM |
| Drift | Morphing wavetables |
| Bitboy | Console chip, with a fast chip arp |
| Wire | Modeled strings |
| Mist | Grains from a sample |
| Choir | Sung vowels |
| Cell | Sampler with chops and recipes |

Each of the 8 lanes holds an engine or a drum kit, with its own arp, chords, filter and effects, and four 16-step patterns.
Song > Buttons in the app lists what every button does.

## Get the APK

Actions > Android APK > the newest run > Artifacts. Unzip it, copy the APK to the device and open it.

To let new builds install over old ones, add the repository secrets `KEYSTORE_B64`, `KEYSTORE_PASS` and `KEY_ALIAS`
(the same ones as Chop Lab). Without them each build has its own key, and Android asks you to uninstall first, which
deletes your songs.

## On an Akai MPC

Download both from the [ECHOSCAPE Plugin Store](https://echoscape.github.io/Echoscape-MPC-plugin-manager/) or from `mpc/releases/`. Each zip has an `INSTALL.txt`. Used on an MPC Live III; other models have not been tried.

- **Launcher** (MPC OS 3.11): a tile in the mode menu. It closes the MPC software, fills the screen with Luma, and starts the MPC software again when you leave.
- **Plugin** (MPC OS 3.10.1 or later): an instrument on a track. It follows the MPC's tempo and PLAY button, and is saved with the project.

### MPC Sample (test version, not tried on a real one yet)

`mpc/releases/Luma-8-MPC-Sample-0.1.0-test.zip` runs Luma as its own app from the microSD card. It needs firmware 1.4 and Developer Mode. Akai's software stays installed and starts again when you leave Luma. Steps and controls are in the zip's `LUMA-READ-ME.txt`.

## What is where

- `engine/` the sound: `luma.h`, with Chop Lab's sample analysis and recipes in `engine/chop/`
- `web/` the screens
- `android/` the app around them
- `mpc/shared/` songs, sounds and recipes for both MPC versions
- `mpc/launcher/`, `mpc/plugin/` the two MPC versions: `build.sh` builds each, `test/` runs it with stand-ins for the MPC
- `mpc/sample/` the MPC Sample version, built and tested the same way
- `engine/test/` the tests: `engine_test.py` measures the sounds, `app_test.py` uses the whole app

Fonts: Unbounded and Azeret Mono, under the SIL Open Font License (`web/FONT-LICENSES.txt`).
