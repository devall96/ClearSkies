<p align="center"><img src="docs/art/banner.png" alt="Clear Skies"></p>

<p align="center"><a href="https://ko-fi.com/devall96"><img src="https://img.shields.io/badge/Ko--fi-Support%20my%20work-FF5E5B?logo=ko-fi&logoColor=white" alt="Support me on Ko-fi"></a></p>

**Clear Skies** is a mod for [Savage Wind Recomp](https://github.com/Revivedx/SavageWindRecomp), the native PC version of *The Legend of Zelda: Breath of the Wild*, and for the **TOTK PC recomp** of *Tears of the Kingdom*. It brings over **Clarity**, the much-loved look from Cemu's Breath of the Wild graphic pack, with **all 20 of its presets**, in SDR and full HDR. You get less haze, less blown-out bloom and richer colour, without changing a single game file.

> 🔧 **New in 0.3.1:** right colours in Savage Wind 0.7.2 without HDR, no more silent "nothing happens" when Clear Skies runs as administrator, and updates keep your settings ([what changed](CHANGELOG.md)).

> 🎉 **Since 0.3.0: full HDR, and Tears of the Kingdom!** Clarity shines in real HDR, and the launcher plays the TOTK PC recomp as well as Savage Wind. **Playing Longshot?** It has the twenty Clarity looks built in, so you don't need Clear Skies there. See every preset in both games, SDR and HDR, in the **[Clear Skies Lab](https://devall96.github.io/ClearSkies/lab/)**.

**[⬇ Download Clear Skies](https://devall96.github.io/ClearSkies/)** · [Clear Skies Lab](https://devall96.github.io/ClearSkies/lab/) · [All releases](https://github.com/devall96/ClearSkies/releases) · [Install it](#how-to-install) · [The presets](#the-presets) · [Help test it](#help-test-it)

> [!CAUTION]
> **No game files are included, and none ever will be**: not in the code, the releases, the issues or the wiki. Clear Skies doesn't include Savage Wind or the TOTK recomp either. You need your own working copy of the game, set up with your own game files, dumped from your own Switch. Please don't post game files, dumps, keys or an installed copy here.

> [!IMPORTANT]
> **Made with AI.** Every line of code in Clear Skies, every test, the icon, the banner and this page were written or made by Claude, Anthropic's AI, through Claude Code. A human, [devall96](https://github.com/devall96), came up with the idea and directs it, but no human reviews the code line by line. [Who did what](#who-did-what) has the details. If you don't want to run code written that way, don't run this. As with anything on the internet, you run it at your own risk.

> [!WARNING]
> **Early, and tested on very few PCs**, all with AMD cards. On Linux (KDE Plasma 6, Wayland, Radeon RX 9070 XT), Savage Wind and TOTK were checked with every preset, with and without HDR. On Windows 11 with an older AMD card, Savage Wind was checked with Serfrost's preset, without HDR. **HDR on Windows hasn't been checked with this version, and TOTK on Windows hasn't been played yet.** NVIDIA, Intel, other Linux distributions and the **Steam Deck** haven't been tried yet: the Deck instructions below are how it should work, not something anyone has checked. Clear Skies doesn't touch your saves, but it's still worth keeping a copy of any you care about.

> [!NOTE]
> **Not official.** Clear Skies is a fan-made mod. It isn't made by, affiliated with or endorsed by the Savage Wind Recomp team, the TOTK recomp's team, the Cemu team or Nintendo. Please don't report Clear Skies problems to them: [open an issue here](https://github.com/devall96/ClearSkies/issues) instead.

## Why this exists

This Clarity port started in a personal, experimental build of Savage Wind, as a proof of concept. Clarity can't be added to Savage Wind itself, and that's fine: Savage Wind doesn't need to be everything to everyone. Clear Skies is for the people who loved Cemu's Clarity and want it back.

So instead of a fork, it's a separate, add-on mod. It works with Savage Wind as it is and keeps up with its updates, it can be turned off by starting the game normally, and it brings every one of Cemu's presets along, not just the three the proof of concept had.

## Screenshots

| | |
| --- | --- |
| ![A golden evening in Hyrule Field](docs/images/golden-field.jpg) | ![Morning in Hyrule Field](docs/images/morning-field.jpg) |
| ![The Great Plateau](docs/images/plateau.jpg) | ![The road to Hyrule Castle](docs/images/castle-road.jpg) |
| ![Kakariko Village](docs/images/kakariko.jpg) | ![Hateno Village](docs/images/hateno.jpg) |
| ![Rito Village](docs/images/rito.jpg) | ![Gerudo Desert](docs/images/gerudo.jpg) |

These were taken with Serfrost's preset in a personal, experimental build of Savage Wind, the proof of concept this Clarity port started in. If you take good before-and-after shots with Clear Skies, [share them in an issue](https://github.com/devall96/ClearSkies/issues).

<p align="center"><img src="docs/launcher.png" alt="The Clear Skies launcher: choose a look, point it at savagewind.exe, press Play" width="576"></p>

## What it adds

**The look**
- Cemu's **Clarity** for Breath of the Wild in place of the game's own tone mapping: Clarity GFX by Jamie and Kiri with Crementif
- **All 20 presets** from Cemu's graphic pack, from Serfrost's recommended preset to Filmic, Survival of the Wild and Hexaae's Clear
- **All 65 of Clarity's settings**, with the same names as in Cemu's pack, adjustable on top of any preset: bloom, fake HDR, sharpening, ten tone maps, levels, Technicolor, colour matrix, filmic pass, DPX, curves, lift / gamma / gain and vibrance

**The launcher**
- A small themed window: choose a look, choose **Savage Wind** or **TOTK** and point it at the game, press **Play**
- Remembers your choices (each game's location too), warns you if Savage Wind isn't set up yet, and has command-line options for shortcuts

**How it stays out of the way**
- **Nothing in Savage Wind's folder is changed.** Clear Skies runs as a Vulkan layer, switched on only for the game it starts. Start `savagewind.exe` directly and you get the original look.
- **Nothing is installed system-wide.** Delete the folder and it's gone.
- **Your saves aren't touched.** The layer only replaces one shader on its way to your graphics card.
- **Works with Savage Wind's updates**, as long as the game keeps building that shader the same way (the log tells you if it doesn't)

## How to install

1. Have a working **[Savage Wind](https://github.com/Revivedx/SavageWindRecomp)** or **TOTK PC recomp** first: set up with your game files, and started at least once. For the smoothest first run, also use **Precompile shaders** in Savage Wind Configuration.
2. **[Download the newest Clear Skies](https://github.com/devall96/ClearSkies/releases)** and unzip the `ClearSkies` folder anywhere you can save files (not in Program Files). Its files must stay together.

   **For a new version:** close the game and Clear Skies, open the zip, and drag the `ClearSkies` folder in it to where your old `ClearSkies` folder is (next to it, not into it). Windows asks: choose **Replace the files in the destination**. Your looks and settings are kept (up to 0.3.0 they were reset).
3. Run **ClearSkies.exe** (normally, not as administrator), choose a look, choose **Savage Wind** or **TOTK**, click **Browse** to find the game's `.exe`, and press **Play**.

From then on, start the game with ClearSkies.exe whenever you want Clarity. To change the look, pick another preset and press Play again: the game needs a restart to switch.

**Shortcuts and command line**

| | |
| --- | --- |
| `ClearSkies.exe --play` | Start straight away with the saved preset |
| `ClearSkies.exe --preset filmic --play` | Choose a preset (it's saved) and start |
| `ClearSkies.exe --game "D:\Savage Wind\savagewind.exe"` | Choose the game (a file name with "totk" in it is taken for TOTK) |
| `ClearSkies.exe --as-admin` | When run as administrator: carry on without offering to restart (the game keeps its own look) |
| `ClearSkies.exe -- --config` | Anything after `--` goes to the game |

**Uninstalling:** delete the `ClearSkies` folder. Nothing else was changed.

### On Linux and Steam Deck

> [!NOTE]
> **Nobody has tried Clear Skies on a Steam Deck yet.** It has been used on Ubuntu 26.04 LTS. If you try it on a Deck, please [say how it went](https://github.com/devall96/ClearSkies/issues).

Savage Wind runs natively on Linux as an AppImage, and so does Clear Skies: **one file**, `ClearSkies-<version>-x86_64.AppImage`, with the same window as on Windows. It works the same way too: the layer is switched on only for the game it starts, and nothing is installed system-wide.

1. Have a working **Savage Wind AppImage** (`Savage_Wind-…-x86_64.AppImage`) or **TOTK PC recomp** first, set up with your game files and started at least once.
2. **[Download the newest Clear Skies](https://github.com/devall96/ClearSkies/releases)** for Linux (`ClearSkies-<version>-x86_64.AppImage`) and put it anywhere.
3. Allow it to run: right-click it, open **Properties**, and tick **Allow executing file as program** (or run `chmod +x ClearSkies-*-x86_64.AppImage`). Then open it.
4. Choose a look, choose **Savage Wind** or **TOTK**, click **Browse** to find your Savage Wind AppImage or TOTK's `totk` program, and press **Play**. If the game isn't allowed to run yet, Clear Skies offers to allow it. On a Wayland desktop, TOTK is started on Wayland, where its HDR works.

From then on, open Clear Skies whenever you want Clarity. Your choices are saved in `~/.config/ClearSkies/clearskies.ini` (an AppImage can't change itself), and the layer's log, `clearskies.log`, is written next to it. **Edit settings** opens that file.

**Command line**

| | |
| --- | --- |
| `./ClearSkies-*.AppImage --play` | Start straight away with the saved preset and game |
| `./ClearSkies-*.AppImage --preset filmic --play` | Choose a preset (it's saved) and start |
| `./ClearSkies-*.AppImage --game ~/Games/Savage_Wind-…-x86_64.AppImage --no-play` | Only save the choice |
| `./ClearSkies-*.AppImage --list` | List the presets |
| `./ClearSkies-*.AppImage --game ~/Games/TOTK/totk --play` | Choose TOTK and start |
| `./ClearSkies-*.AppImage --play -- --config` | Anything after `--` goes to the game |

**Steam and Steam Deck:** add the **Savage Wind** AppImage to Steam as a non-Steam game (native, without Proton), then set its launch options to:

```
/home/deck/Applications/ClearSkies-0.3.1-x86_64.AppImage %command%
```

Use the path where you keep Clear Skies. The game then starts with your saved preset. To change it, open Clear Skies in Desktop Mode, pick another look and close the window (or run it with `--preset <name> --no-play`).

Clear Skies builds its shader with shaderc. It uses the game's own copy when the game ships one (Savage Wind does), and otherwise the copy that comes with Clear Skies (since 0.3.0), so nothing else needs to be installed. `clearskies.log` says which copy it used. The Troubleshooting table below applies on Linux too.

## The presets

| `preset =` | From Cemu's pack |
| --- | --- |
| `serfrost` | Serfrost's Preset (Recommended), the default |
| `serfrost_dim` | Serfrost's Preset (Dim Display) |
| `serfrost_bright` | Serfrost's Preset (Bright Display) |
| `bruz` | Bruz's Preset |
| `cellhunter` | CellHunter's Preset |
| `jamie` | Jamie's Preset |
| `t3nka` | t3nka Neutral+ |
| `complaining_gamer` | The Complaining Gamer's Preset |
| `viskclarity` | ViskClarity Preset |
| `contrasty` | Contrasty Preset |
| `filmic` | Filmic Preset |
| `sotw_warmer` | Silentverge's Survival of the Wild Preset (Warmer) |
| `sotw_colder` | Silentverge's Survival of the Wild Preset (Colder) |
| `godot_mexican` | Godot's Mexican Preset |
| `hexaae_clear` | Hexaae's Clear Preset |
| `maranbr` | MaranBr Preset (Little More Intense) |
| `yemaowuxin_bright` | YeMaoWuXin's Preset (Bright colors) |
| `yemaowuxin_vivid` | YeMaoWuXin's Preset (Vivid and clear) |
| `cobalt` | Cobalt's Preset (Saturated & Bright) |
| `custom` | User-Defined Preset: Cemu's starting values, for building your own |
| `off` | The game's own look |

### Making your own

`clearskies.ini` (the launcher's **Edit settings** button; Clear Skies makes the file when it first starts) lists every one of Clarity's settings, using the names from Cemu's pack. (`ColorMatrix_Red`, `ColorMatrix_Green`, `ColorMatrix_Blue` and `CM_Strength` change nothing, because of a mistake in Cemu's own pack that Clear Skies keeps; `cmatrix` itself works. In Tears of the Kingdom, Serfrost, Jamie, The Complaining Gamer, Filmic and Godot's Mexican draw without their sharpening, `lumapassing`, because it shows as thin lines in the sky there. `lumapassing = 1` brings it back, but then for every preset and both games, also for presets made without it. While it's off, `sharp_strength`, `sharp_clamp` and `offset_bias` do nothing.) Remove the `;` in front of a setting to change it on top of the chosen preset:

```ini
[clarity]
preset = serfrost
bloomFactor = 0.2
VibranceRGBBalance = 1.0, 1.0, 1.4
Tone_map = 9
```

Switches are `1` (on) or `0` (off), and colours are three numbers. `Tone_map` picks the tone map: -1 none, 0 BotW, 1 ReShade, 2 linear, 3 Reinhard, 4 luma Reinhard, 5 white-preserving Reinhard, 6 RomBinDaHouse, 7 filmic, 8 Uncharted 2, 9 ACES. Changes apply the next time the game starts. If a value can't be used, the log says so and that one setting keeps the preset's value.

## How it works

Breath of the Wild finishes every frame with one shader. It adds the bloom to the HDR image and tone-maps the result for your screen. On the Wii U, Cemu's Clarity pack replaces that shader. Clear Skies replaces the same shader in Savage Wind:

1. **ClearSkies.exe** starts `savagewind.exe` with the Vulkan loader told to load the Clear Skies layer, for that one process only.
2. **clearskies_layer.dll** sits between the game and the graphics driver and looks at every shader the game creates. It recognises the tone-mapping shader by what's inside it: its two textures, and the constants BotW's tone map uses (the 10000 clamp, the 0.2989 luma weight and −log₂ e).
3. When it finds it, the layer builds Clarity with your preset's settings, using shaderc (the game's own copy, or the one that comes with Clear Skies), and hands that to the driver instead. Every other shader passes through untouched.
4. **With HDR on (Savage Wind 0.6 and newer, and TOTK)**, the game draws with its own HDR version of that shader. The layer recognises that one too and puts an HDR version of Clarity in its place: the preset's look up to the midtones, and highlights that go past white the way the game's own HDR takes them.
5. **Savage Wind 0.7.2 draws its normal picture with the HDR shader too** at some settings (Bloom at anything but 0 or 100%, the tone mapper off). The layer goes by what the game is showing at that moment, so Clarity draws its normal picture there.

> [!IMPORTANT]
> **With a preset on, Clarity is the tone mapping, in HDR too.** Your game's HDR brightness settings still count: how bright the game and the menus are, your display's peak, and in Savage Wind where the highlights begin (**SDR blend**). The rest of Savage Wind's HDR picture settings (tone mapper, exposure, highlights, shadows, contrast, saturation and so on) and the strength of its Bloom don't, because the preset has its own. For Savage Wind's own HDR look, choose **Off**.

The Clarity code itself comes from Cemu's pack: `tools/gen_presets.py` reads the presets and the shader's functions straight out of Cemu's files (kept unchanged in `third_party/cemu`), so nothing is retyped by hand. The only changes to the shader are what Savage Wind needs: its inputs, the pixel size, and clamps that match the game's own shader ([LICENSES.txt](LICENSES.txt) lists them). One setting differs from Cemu's: in Tears of the Kingdom, five presets draw without their sharpening ([above](#making-your-own)).

## Troubleshooting

Every run writes **`clearskies.log`** next to `clearskies.ini`, if Clear Skies can save files there. A working run looks like this:

```
Clear Skies loaded into C:\...\savagewind.exe
game: Savage Wind
preset: serfrost (Cemu's "Serfrost's Preset (Recommended)")
watching shaders on a new Vulkan device
Clarity compiled (32660 bytes of SPIR-V)
Clarity replaces the tone-mapping composite (shader 1, program e7704588)
```

With HDR on you also see `Clarity compiled for HDR` and `Clarity replaces Savage Wind's HDR tone-mapping`, with another program number: that is Clarity's HDR version. `Savage Wind draws SDR with its HDR tone-mapping` is normal too (step 5 above).

| What you see | What it means |
| --- | --- |
| Savage Wind opens its setup screen | That copy of Savage Wind isn't set up yet. Finish its setup, then use Clear Skies. |
| The game looks as if you'd started it without Clear Skies | Look at `clearskies.log` first: it says whether the game loaded Clear Skies. The next rows say what to do. |
| Clear Skies says it's **running as administrator** | Let it restart without. Windows starts the game with the same rights as Clear Skies, and Vulkan ignores add-ons like this one in a program that runs as administrator, so the game would keep its own look. If it always opens as administrator: right-click `ClearSkies.exe`, choose **Properties**, then **Compatibility**, and untick **Run this program as an administrator**. With an extremely long command line for the game (over about 1000 characters) Clear Skies can't restart without those rights: the game starts with them, so with its own look, and the log says why. |
| Clear Skies says the **game** is set to run as administrator | The same setting, on `savagewind.exe`: untick it there (look under **Change settings for all users** too). |
| The log says the game **hasn't loaded Clear Skies yet**, or there's no log | With the game running, Clear Skies isn't on. Start the game from ClearSkies.exe, not as administrator, keep all of Clear Skies' files together in a folder you can save files in, and check that your antivirus hasn't removed `clearskies_layer.dll`. |
| Windows says **Smart App Control** blocked Clear Skies | Clear Skies isn't signed, so Smart App Control may refuse to run it, and it has no exception for a single program. As long as it blocks Clear Skies, Clear Skies can't run on that PC. |
| Your looks or settings were reset by an update to 0.3.0 or older | That was a mistake in those downloads, and what was reset can't be brought back unless you have a copy of the old folder (its `clearskies.ini` goes back in). Choose your look and game once more: from 0.3.1 on, updates keep them. |
| After an update, your settings look reset, or nothing changed | Look for a `ClearSkies` folder **inside** your `ClearSkies` folder: then the update went one folder too deep. The old version still starts from its old place, and the new one inside has settings of its own. To put it right, close the game and Clear Skies and move everything **except `clearskies.ini`** (Windows may show it as just `clearskies`, with **Configuration settings** as its type; not `clearskies-default`) from the inner folder into the outer one, with **Replace the files in the destination**. Your settings from before the update are in the outer folder's `clearskies.ini`. The inner folder still has a `clearskies.ini` if you started Clear Skies there, with what you chose since the update: to keep those choices instead, move it too. Delete the inner folder only when Clear Skies starts from the outer one with the settings you want. (Right-click `ClearSkies.exe`, **Properties**, **Details** shows its version.) |
| Clear Skies says it **can't save your choices** | Its folder is one where programs can't save files, like Program Files, or `clearskies.ini` is read-only. Your choices still count until you close Clear Skies. To keep them, move the whole `ClearSkies` folder somewhere else, like Documents. The log of a game started that way is in `%TEMP%\ClearSkies`; one in Clear Skies' own folder can be from an older start. |
| One wrong-looking frame right after switching HDR or frame generation | For a moment Clear Skies can't tell yet which picture Savage Wind is about to show. The next frame is right. |
| `failed to compile` | A value in `clearskies.ini` can't be used. The message says which. Remove that line. |
| Loaded, but never `Clarity replaces` | Your Savage Wind builds that shader differently. Please [report it](https://github.com/devall96/ClearSkies/issues) with the log. |
| The log says Savage Wind draws with an HDR tone-mapping that Clear Skies **doesn't recognise** | The look doesn't show with HDR on, or without HDR at some Bloom settings. Please [report it](https://github.com/devall96/ClearSkies/issues) with the log. Until it's fixed, the look shows with HDR off, Bloom at 100% and the tone mapper on. |
| Stutters the first time you see places | That's Savage Wind compiling shaders. Run **Precompile shaders** in Savage Wind Configuration. |

## Help test it

So far Clear Skies has been tested on very few PCs (see the top of this page), so **reports from other hardware are the most useful thing you can send.** That goes for NVIDIA and Intel cards, older AMD cards, HDR monitors, laptops, other Linux distributions and the Steam Deck. Good news helps too: "it works on this card" tells me what works.

To report, [open an issue](https://github.com/devall96/ClearSkies/issues) with:
- Your graphics card and driver version
- Which preset, and whether HDR is on in Savage Wind
- `clearskies.log` from the Clear Skies folder, and `savagewind.log` from Savage Wind's folder
- A screenshot if something looks wrong

**Never attach game files, dumps, keys or saves.**

### Help bring Clear Skies to another game

Clear Skies supports Savage Wind and the TOTK PC recomp. (Longshot doesn't need it: it has the Clarity looks built in.) For each game it has to learn
what that game's tone-mapping shader looks like, and the layer can collect what's needed:

1. In `clearskies.ini`, set `dump = 1` under `[debug]`.
2. Start the game with Clear Skies and play for a minute, outside in daylight.
3. `clearskies-dump/` now sits next to `clearskies.ini`. Run `python3 tools/dump_report.py clearskies-dump` and
   [open an issue](https://github.com/devall96/ClearSkies/issues) with its output and `clearskies.log`. The dump holds
   only shader programs, no game files, but don't attach the `.spv` files unless asked.
4. Set `dump = 0` again.

## Build it yourself

On Windows you need [Zig](https://ziglang.org/download/) (a complete C compiler in one download) and [Python 3](https://www.python.org/downloads/):

```bash
git clone https://github.com/devall96/ClearSkies
```

```bash
powershell -ExecutionPolicy Bypass -File build.ps1 -Zig C:\path\to\zig.exe
```

This writes the mod to `dist\ClearSkies`. To test the layer on your own GPU against every preset, point the test at a Savage Wind folder (it uses that folder's `libshaderc_shared.dll`):

```bash
powershell -ExecutionPolicy Bypass -File tests\run_tests.ps1 -SavageWind "C:\Games\Savage Wind"
```

To test ClearSkies.exe itself, with a fake game (no graphics card needed; it opens and closes the window by itself):

```bash
build\launcher_test.exe dist\ClearSkies build\launcher-test
```

**The Linux AppImage** is built on Ubuntu 22.04 (glibc 2.35, like Savage Wind's), as GitHub's check does: install the packages listed in the `appimage` job of `.github/workflows/linux.yml`, then run the build. It downloads SDL 3.4.16, appimagetool and the AppImage runtime (each checked against its SHA-256) and writes `dist/ClearSkies-<version>-x86_64.AppImage`. The second command tests it the way players use it, with a fake game standing in for Savage Wind:

```bash
bash tools/appimage.sh
sh tests/appimage_test.sh dist/ClearSkies-*-x86_64.AppImage
```

**Just the Linux layer**, without the window, needs only a C compiler (gcc or clang) and, optionally, Python 3 to regenerate the presets. This writes it to `dist/ClearSkies-linux`, with `clearskies.sh`, a launcher script for the command line:

```bash
./build.sh
```

To cross-compile from another OS (macOS, for example) with Zig, targeting the same glibc as Savage Wind's AppImage:

```bash
CC="zig cc -target x86_64-linux-gnu.2.35" ./build.sh
```

The Linux test runs the layer against every preset. It needs a Vulkan driver (Mesa's software driver, lavapipe, is enough) and shaderc: either the system's, or the AppImage's after `./Savage_Wind-*.AppImage --appimage-extract`:

```bash
tests/run_tests.sh squashfs-root/usr/lib
```

| | |
| --- | --- |
| `src/clearskies_layer.c` | The Vulkan layer: finds the tone-mapping shader and swaps in Clarity |
| `src/clarity_shader.h` | Clarity's inputs and `main()` for Savage Wind |
| `src/cemu_presets.h` | Generated: every preset and Clarity's functions, from Cemu's files |
| `src/launcher.c` | ClearSkies.exe |
| `src/launcher_sdl.c` | The Linux launcher window (in the AppImage), drawn with SDL3 like ClearSkies.exe |
| `tools/appimage.sh`, `tools/linux/` | Build the Linux AppImage |
| `tests/appimage_test.sh` | Tests the AppImage: command line, window, every preset, and Play with a fake game |
| `tests/launcher_test.c` | Tests ClearSkies.exe with a fake game: the log, the messages, and running as administrator |
| `src/clearskies.sh` | A launcher script for the command line, with `build.sh` |
| `build.sh`, `tests/run_tests.sh` | The Linux layer's build and test |
| `tools/gen_presets.py` | Generates `cemu_presets.h` and `clearskies.ini` from `third_party/cemu` |
| `tools/make_icon.py`, `tools/make_banner.ps1` | Draw the icon and this page's banner |
| `tests/` | The layer test, run on a real GPU |

## Who did what

**devall96, the human:** the idea, the name, what it should and shouldn't do, testing in the game, and deciding what stays.

**Claude (Anthropic's AI, Claude Opus 5.5 through Claude Code):** all of the code, the tests, the preset generator, the icon and banner (drawn by scripts), the license research and this page. That includes porting Cemu's Clarity shader to Savage Wind and working out how to recognise the game's tone-mapping shader. No human has reviewed the code line by line.

**[Danny Rashid](https://github.com/danny-rashd):** Linux and Steam Deck support: the Linux build of the layer, `clearskies.sh`, `build.sh` and the Linux test (also written with Claude). The Linux window and the AppImage came after, from Claude.

**Cemu's graphic pack authors:** Clarity itself and every preset. **Savage Wind and its contributors:** everything Clear Skies builds on.

## Credits

- **Clarity** from the [Cemu graphic packs](https://github.com/cemu-project/cemu_graphic_packs) (CC0 1.0): Clarity GFX by Jamie (main code) and Kiri (code and ReShade logic), with Crementif. Presets by Serfrost, Bruz, CellHunter, Jamie, t3nka, The Complaining Gamer, Visk, Silentverge, Godot, Hexaae, MaranBr, YeMaoWuXin and Cobalt. Contrasty, Filmic and the User-Defined starting values come with the pack without a named creator. Several passes are ports of ReShade effects, as they appear in the pack.
- **[Savage Wind Recomp](https://github.com/Revivedx/SavageWindRecomp)** by Revivedx and contributors, built on **[LAS Recomp](https://github.com/peiikai/LASRecomp)** by Peiikai (MIT). Not included: Clear Skies works with your own copy.
- [Fira Sans](https://github.com/mozilla/Fira) by the Mozilla Foundation and Telefónica (SIL Open Font License 1.1, `third_party/fonts/FiraSans`): the banner's lettering, and the Linux window's text.
- The Linux window uses [SDL3](https://github.com/libsdl-org/SDL) (zlib license) and [stb_truetype](https://github.com/nothings/stb) by Sean Barrett (public domain or MIT, `third_party/stb`).
- The few Vulkan declarations the layer needs follow the Khronos [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) (Apache-2.0 or MIT). Vulkan is a registered trademark of the Khronos Group Inc.
- *The Legend of Zelda: Breath of the Wild* is © Nintendo. *Nintendo Switch* and *The Legend of Zelda* are trademarks of Nintendo. This project is not affiliated with or endorsed by Nintendo.

## License

Clear Skies' own code is under the [MIT License](LICENSE). Material from others keeps its own license: Cemu's Clarity pack is CC0 1.0, Fira Sans is OFL 1.1, SDL3 is zlib and stb_truetype is public domain or MIT. [LICENSES.txt](LICENSES.txt) has the full list, including exactly what was adapted.

---

<p align="center"><a href="https://ko-fi.com/devall96"><img src="https://img.shields.io/badge/Support_me_on-Ko--fi-FF5E5B?logo=ko-fi&logoColor=white&style=for-the-badge" alt="Support me on Ko-fi"></a></p>
