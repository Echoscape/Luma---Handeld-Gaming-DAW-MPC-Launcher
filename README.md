# Luma 8

A pocket groovebox by ECHOSCAPE: eight sound engines, drums, arps and Chop Lab's 2,100 chop recipes.
Made for the ANBERNIC RG Rotate (720 x 720, Android 12). The MPC launcher and plugin will use the same sound engine.

**Status: 0.1.1, test build.**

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

## What is where

- `engine/` the sound: `luma.h`, with Chop Lab's sample analysis and recipes in `engine/chop/`
- `web/` the screens
- `android/` the app around them
- `engine/test/` the tests: `engine_test.py` measures the sounds, `app_test.py` uses the whole app

Fonts: Unbounded and Azeret Mono, under the SIL Open Font License (`web/FONT-LICENSES.txt`).
