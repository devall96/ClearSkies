# Changelog

## 0.3.1 (2026-12-23)

- **Windows: an update no longer resets your settings.** The downloads up to 0.3.0 had a `clearskies.ini` in them, so
  unzipping one over the old folder replaced yours (the chosen look, each game's place, changed settings). The download
  now has `clearskies-default.ini` instead, and Clear Skies makes `clearskies.ini` from it when there is none. (The
  AppImage was never affected: its settings are in `~/.config/ClearSkies`.)
- **Windows: folder names with letters outside the PC's own code page** (a Russian or Japanese folder name on a Western
  Windows, for example). The game loaded Clear Skies, but the layer couldn't open its settings or its log there and used
  Serfrost, and the game's saved place was lost. Paths now stay Unicode everywhere. Such letters are saved as `|XXXX`
  in `clearskies.ini`. A `clearskies.ini` saved as UTF-16 works now too (the layer used Serfrost).
- **Windows: choices that can't be saved** (Clear Skies in Program Files, a read-only `clearskies.ini`) were dropped
  without a word, and the game started with the old look. Now they count until Clear Skies is closed, and a message says
  what to do. With `--play` there's no message, only a line in the log, which is then in `%TEMP%\ClearSkies`.
- **Windows: a game path pasted with quotes** (Windows 11's "Copy as path") or with spaces around it works, and TOTK's
  path can be emptied again.
- **Windows: the game's arguments (after `--`) reach it exactly as given,** also with quotes in them, with a backslash at
  the end, and empty ones. A command line too long for Windows is refused with a message instead of being cut off.
- **Windows: running Clear Skies as administrator no longer silently does nothing.** A game started that way runs as
  administrator too, and the Vulkan loader ignores the variables that turn Clear Skies on in such a program, so the
  game kept its own look and no log was written. Clear Skies now notices and offers to restart itself without
  administrator rights. With `--play` (shortcuts, Steam) it restarts without asking. (With more than about 1000
  characters of arguments Windows can't restart it that way, and it says that.) Where that isn't possible (the
  built-in Administrator account, User Account Control turned off) it says so, and `--play` starts the game anyway and
  puts the reason in the log. `--as-admin` skips all of this.
- **Windows: a game that's set to always run as administrator** now gets a message that says so and where to turn it
  off, instead of "error 740".
- **Clear Skies says when the game didn't load it.** `clearskies.log` now starts out saying that the game hasn't loaded
  Clear Skies yet, and is replaced as soon as it does, so an older run's log can't be mistaken for this one's (Windows
  and Linux; not in a folder where Clear Skies can't write files: an old log can stay there). On Windows, after Play in the window, Clear Skies also shows a message when the game has closed without
  ever loading it (not with `--play`, not as administrator, and not when the game ran for less than 30 seconds).
  Nothing comes up while the game runs.
- **Savage Wind 0.7.2 without HDR: the presets were too bright with Video > Bloom at anything but 0 or 100%.** Savage
  Wind now draws its SDR picture with its HDR tone-mapping shader there, and Clear Skies put Clarity's HDR version in
  its place, so highlights came out too bright and clipped. The same happened with its tone mapper off (by its source,
  0.7.1 too), and in HDR with frame generation, where Savage Wind shows its SDR picture. Clear Skies now goes by what
  Savage Wind draws at that moment, so SDR looks as it does at Bloom 100% and real HDR is unchanged. Seen on Linux; on
  Windows with some AMD cards the look was missing instead, see below. (The Bloom strength itself has no effect while
  a preset is on: Clarity uses its own. Bloom at 0 still turns it off.) At Bloom 50% the sky was about 10 to 14%
  brighter than at 100% with 0.3.0, and within 1% with 0.3.1 (Savage Wind 0.7.2-beta.1 on Linux, two presets).
- **Savage Wind on Windows with some AMD cards: no look where it draws with its HDR tone-mapping shader,** seen at Bloom
  50% without HDR (0.3.0 too). With AMD's own shader compiler (going by Savage Wind's source: its Windows driver on cards
  before RDNA 3) Savage Wind has its fragment shaders optimised, which turns a division by 12.92 into a multiplication
  by 1 / 12.92, and Clear Skies looked only for 12.92. Now it knows both forms. The same shader draws with HDR on and with
  the tone mapper off. Given the same shader on Linux (`SAVAGEWIND_VK_OPT_FS=1`), 0.3.0 had no look in HDR either, and
  0.3.1 has it. HDR on Windows itself hasn't been tried. TOTK isn't
  affected, going by its source: its HDR shader is the same in every build and has both numbers.
- `clearskies.log` says "Clarity draws its SDR picture there" only when Clarity really is in the place of Savage Wind's
  HDR shader, and says so when Savage Wind draws with an HDR shader that Clear Skies doesn't recognise.
- **TOTK: no more thin lines in the sky** with five presets (Serfrost, Jamie, The Complaining Gamer, Filmic, Godot's
  Mexican). Their sharpening showed the edges of the 64-pixel tiles TOTK draws in, in the sky and on distant mountains
  (0.3.0 did with Serfrost too). In TOTK these five now draw without it, so fine edges are a little softer; the log says
  so. `lumapassing = 1` in `clearskies.ini` brings it back, for every preset and both games; without it, `sharp_strength`,
  `sharp_clamp` and `offset_bias` do nothing with these five in TOTK. The other presets, and Savage Wind, are unchanged.
- Known: `ColorMatrix_Red`, `ColorMatrix_Green`, `ColorMatrix_Blue` and `CM_Strength` change nothing, because of a mistake
  in Cemu's own pack that Clear Skies keeps. No look uses them.
- Known: right after switching HDR or frame generation while playing, one frame can come out with the wrong brightness.
- Otherwise Savage Wind 0.7.2 (0.7.2-beta.1) needed no change: how it opens Vulkan and how it restarts itself still fit
  Clear Skies.
- `tests/render_test.c` draws with every preset on a software GPU and compares the pictures: SDR with either of Savage
  Wind's shaders, HDR, and HDR with frame generation (part of `tests/run_tests.sh`). It and
  `tests/layer_test.c` also use both games' HDR shaders (stand-ins) as an optimiser leaves them, and look-alikes that
  must stay as they are.
- `tests/launcher_test.c` tests ClearSkies.exe with a fake game, also in GitHub's Windows check (whose machines run as
  administrator, so the checks for a normal start only run on a PC).
- The README and the website now say what HDR settings still count with a preset on, and that nobody has tried a Steam
  Deck yet.

## 0.3.0 (2026-12-06)

🎉 **Full HDR, and the TOTK PC recomp is supported!** Clarity now shines in real HDR in both games, and Clear Skies
plays Tears of the Kingdom as well as Savage Wind. **Longshot is coming soon.**

- **TOTK in the launchers.** ClearSkies.exe and the Linux AppImage have a Savage Wind / TOTK switch; each game keeps
  its own path (`game` and `totk_game` under `[launcher]`), and `play` says which one Play starts. `--game` takes a
  path whose file name has "totk" in it for TOTK. On Linux the launcher starts TOTK on Wayland when the desktop is
  Wayland (`SDL_VIDEO_DRIVER=wayland`, unless it's set already), since the port shows HDR only there. The Savage Wind
  checks (its game files, its shaderc) apply only to Savage Wind.
- **shaderc is included.** The layer builds Clarity with shaderc. Savage Wind ships a copy, the TOTK recomp doesn't,
  so both downloads now carry one, built from shaderc v2024.0 (with the glslang and SPIRV-Tools it pins). The game's
  own copy is still used first when there is one. Licenses are in LICENSES.txt and the licenses folder.
- **Clear Skies Lab** (https://devall96.github.io/ClearSkies/lab/): every preset in Savage Wind and TOTK next to
  each game's own look, captured raw in SDR and HDR at four places, with a brightness map, an "HDR adds" view and a
  wipe between any two.
- **Windows in GitHub's checks.** Every push builds ClearSkies.exe, the layer and shaderc on Windows, checks that
  shaderc compiles a shader and the window opens, and makes the zip. A tag v* makes a draft release with both
  downloads.

Tested on Linux (KDE Plasma 6, Wayland, AMD Radeon RX 9070 XT, HDR on and off) with Savage Wind and the TOTK PC
recomp, every preset captured in SDR and HDR. Windows builds are made and smoke-tested by GitHub's checks only: TOTK
on Windows hasn't been played yet, and Savage Wind on Windows was last played with 0.2.3.

- **HDR highlights with a preset on**, in Savage Wind and TOTK. With HDR on, Clarity used to stop at white: in Savage
  Wind the launchers turned its HDR tone-mapping off (`SAVAGEWIND_HDR_TONEMAP=0`), and in TOTK Clarity replaced the
  port's HDR tone-mapping with the SDR picture. Now Clarity replaces each game's HDR tone-mapping with an HDR version:
  up to the game's pivot the picture is the preset's exactly, and above it highlights go past white as the game's own
  HDR curve takes them (RenoDX's "extended vanilla"), rolling off to the display's peak, at the game's HDR brightness.
  The launchers no longer set `SAVAGEWIND_HDR_TONEMAP`; setting it to 0 by hand still gives the SDR picture.
  TOTK's port shows HDR on Linux only through Wayland (`SDL_VIDEO_DRIVER=wayland`).
  In TOTK the layer reads where the port keeps its HDR settings (game white, peak) from the port's own HDR shader, so
  a port update that moves them (byte 1440 in its first HDR version, 1472 now) doesn't cap the picture at white.
  In TOTK, Clarity's HDR version also does the port's SDR match (sRGB encoded, decoded with gamma 2.2), so below the
  highlights it looks as Clarity does in SDR: within 0.03 stops from 15 to 120 nits, measured on HDR10 captures.
  Per channel, the preset's colour is scaled by how far the game's own HDR goes past its own SDR for that pixel, so the
  preset's contrast holds through the midtones; where the preset clipped at white, the game's own HDR-minus-SDR
  difference is added instead, so intense light (fire, lamps, sun on pale walls) keeps its detail and colour rather
  than blowing out into flat white at the display's peak.
  On KDE (Plasma 6), HDR games are shown brighter by your SDR brightness / 203: set the game's paper white to 203 to
  match the desktop, and if your monitor's reported peak is higher than it really reaches, override it in KDE's
  display settings, or highlights clip on the monitor.

- **A brightness setting.** `brightness` under `[clarity]` scales the light going into the preset (1 is the preset as
  made). Clarity's presets darken night and caves more than the game does; this lets a dark preset be brought back up.
- **TOTK: Clarity as in Savage Wind.** Clarity now replaces TOTK's whole composite, its saturation step included, with
  nothing added: at seven places both games share it changes TOTK's own look as much as Savage Wind's (on average 17%
  and 16% darker with YeMaoWuXin's Vivid, and more colourful in both).
- **Ready for more games.** The layer now has a profile per game: how its port's tone-mapping shader is recognised and
  where that shader takes the HDR scene and the bloom. It picks the profile from the program's name, or from
  `CLEARSKIES_GAME`. Savage Wind works exactly as before; TOTK PC recomp is supported (its composite and its bindings); Longshot is named, and the log points to its own mods.
- **A shader dump for finding a new game's tone mapping.** `dump = 1` under `[debug]` in `clearskies.ini` (or
  `CLEARSKIES_DUMP=1`) writes the game's small fragment shaders to `clearskies-dump/` next to the ini, each once, with an
  `index.tsv`. `tools/dump_report.py` ranks them by how much they look like a tone-mapping composite and prints one
  shader's constants for writing its matcher.
- The layer also watches shaders a game hands over inside `vkCreateGraphicsPipelines` (a stage with no module and its
  SPIR-V in the stage's chain, as VK_KHR_maintenance5 and graphics pipeline libraries allow). Not tested in a game yet.
- The Linux test also checks a game without a matcher, the dump and `dump_report.py`.

## 0.2.3 (2026-11-24)

- **Presets no longer depend on Savage Wind honouring a test switch.** With HDR on, Savage Wind 0.6 draws with its own
  HDR version of the game's tone-mapping shader. 0.2.2 asked Savage Wind not to (`SAVAGEWIND_HDR_TONEMAP=0`), a test
  switch it could drop in any update. Now the layer also recognises Savage Wind's HDR version and puts the very same
  Clarity program in it, so the picture is identical either way. The launchers still set the switch, so either one alone
  is enough.
- **With a preset on, Savage Wind's custom HDR tone-mapping isn't used:** its extra-bright HDR highlights and its HDR
  picture settings don't apply, because Clarity is the tone-mapping. Savage Wind still shows Clarity in HDR, at its game
  brightness. Choose **Off** for Savage Wind's own HDR look.
- `clearskies.log` names each replacement with a checksum of the program handed to the driver: the same number means
  the same Clarity.
- The layer test adds a stand-in for Savage Wind's HDR shader and a look-alike that must be left alone, and checks
  that both replacements are one identical program (Windows, and on Linux in GitHub's check).
- Tested on Savage Wind 0.6.0-alpha.6 on Windows (AMD Radeon RX 9070 XT) with HDR on, without the switch (Savage Wind's
  HDR tone-mapping ran and was replaced with the same program as the game's), with HDR off, and on Savage Wind 0.5.3.

## 0.2.2 (2026-11-24)

- **Fixed: presets didn't show with HDR on in Savage Wind 0.6** (issues #1 and #2). With HDR on, Savage Wind 0.6
  draws the picture with its own HDR tone-mapping shader instead of the game's. Clear Skies turns the game's shader
  into Clarity, so the look was loaded (the log said so) but never drawn. Now, with a preset chosen, Clear Skies asks
  Savage Wind to keep the game's own tone-mapping (`SAVAGEWIND_HDR_TONEMAP=0`), and Savage Wind still shows it in HDR.
  With **Off**, Savage Wind's HDR tone-mapping is left alone.
- With a preset and HDR on, the picture is Clarity's at Savage Wind's game brightness, without Savage Wind's extended
  HDR highlights. For those, choose **Off**.
- `clearskies.log` now says whether Savage Wind's HDR tone-mapping was turned off for Clarity.
- The same fix is in the Windows launcher, the Linux AppImage and `clearskies.sh`.
- Tested on Savage Wind 0.6.0-alpha.6 on Windows (AMD Radeon RX 9070 XT) with HDR on and off.

## 0.2.1 (2026-11-11)

- **Linux: one AppImage with the Clear Skies window**, in place of 0.2.0's tarball and script. It opens the same
  window as ClearSkies.exe: choose a look, **Browse** to the Savage Wind AppImage (or drag it onto the window), press
  **Play**. If the Savage Wind AppImage isn't allowed to run yet, Clear Skies offers to allow it.
- Linux settings are saved in `~/.config/ClearSkies/clearskies.ini`, with the layer's log next to it.
- The AppImage also works from the command line (`--play`, `--preset`, `--game`, `--list`, `--no-play`) and as
  Steam's launch options (`ClearSkies-0.2.1-x86_64.AppImage %command%`).
- The Linux window is drawn with SDL3 and stb_truetype in Fira Sans; all three are in LICENSES.txt.
- GitHub's check builds the AppImage on Ubuntu 22.04 and tests it on 24.04: the command line, the window, every
  preset through the AppImage's own layer, and Play with a fake game standing in for Savage Wind.
- Windows is unchanged apart from the version number.

## 0.2.0 (2026-11-11)

Linux and Steam Deck support, by [Danny Rashid](https://github.com/danny-rashd).

- Linux: the layer builds as `libclearskies_layer.so` for Savage Wind's native AppImage. It uses the shaderc the
  AppImage ships, and falls back to the system's.
- Linux: `clearskies.sh`, a launcher script with the same options as ClearSkies.exe. It also works as Steam launch
  options (`clearskies.sh %command%`) for the Steam Deck.
- `build.sh` and `tests/run_tests.sh` build and test the Linux version. All 21 presets pass the layer test on
  Ubuntu 24.04 with Mesa's software Vulkan driver. It hasn't been tried in the game on Linux yet.
- A GitHub check builds the Linux version and runs that test on every push.
- The download page has a Linux download next to the Windows one.

## 0.1.0 (2026-11-07)

The first release.

- Cemu's Clarity for Breath of the Wild on Savage Wind, as a Vulkan layer: the game's tone-mapping shader is
  replaced with Clarity, and nothing in Savage Wind's folder is changed.
- All 20 presets from Cemu's graphic pack, and all 65 of Clarity's settings adjustable in `clearskies.ini`.
- ClearSkies.exe, a themed launcher: choose a look, point it at `savagewind.exe`, press Play. It also has
  command-line options, and warns when Savage Wind isn't set up yet.
- `clearskies.log` for troubleshooting.

Tested in the game on one PC (AMD Radeon RX 9070 XT, Windows 11, HDR off) with Serfrost's preset, and every preset
automatically on that GPU. NVIDIA, Intel, HDR output, Linux and Steam Deck are untested.
