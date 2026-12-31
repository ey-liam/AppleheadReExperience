<h1 align="center">Applehead Re-Experience</h1>

<p align="center">
  <a href="https://github.com/ey-liam/AppleheadReExperience/releases/latest"><img alt="Download for Windows" src="https://img.shields.io/github/v/release/ey-liam/AppleheadReExperience?style=for-the-badge&label=Download%20for%20Windows&color=7fb8e8&logo=windows"></a>
  <a href="https://github.com/ElGuslml/NativeXRenderer"><img alt="Powered by NativeXRenderer" src="https://img.shields.io/badge/Powered%20by-NativeXRenderer-AC162C?style=for-the-badge&logo=vulkan&logoColor=white"></a>
</p>

<p align="center">
  🕺 <b>Play <i>Michael Jackson: The Experience</i> (Xbox 360) on your PC, natively.</b><br>
  The Xbox 360 game, recompiled: no emulator to set up. Dance with your real Kinect v1 or with
  mouse and keyboard, sing with any microphone, and enjoy sharper graphics at high frame rates.
</p>

> [!IMPORTANT]
> 💿 **You need your own copy of the game.** This project does not include any of the game's files, and never will.
> - You need an Xbox 360 copy of *Michael Jackson: The Experience* that you own (Title ID `55530851`).
> - Put your extracted copy in `assets/` (see [`assets/README.md`](assets/README.md)), point the game at it with
>   `--title.game_root`, or install it through [RecompLauncher](https://recomplauncher.com/).
> - Please do not ask for the game's files, and do not share them or links to them.
>
> This project is not affiliated with or endorsed by Ubisoft, Triumph International / Estate of Michael Jackson or Microsoft.

## 🎮 Start playing in 3 steps

1. **Download it for your computer:** get the latest release from
   [GitHub Releases](https://github.com/ey-liam/AppleheadReExperience/releases/latest) (portable, or through
   RecompLauncher). Windows 10/11 64-bit and a Vulkan 1.3 graphics card are all you need.
2. **Bring your own copy.** Extract your disc into `assets/` so `assets/Default.xex` exists, or just double-click
   **`Jugar Applehead Re-Experience.lnk`** and pick your folder/`.iso` the first time.
3. **Dance!** 🪩 With a real Kinect v1 the game tracks your skeleton and draws you on stage. Without one,
   **Virtual Kinect** lets you play everything with mouse and keyboard (the HUD at the bottom left has clickable
   buttons — no shortcuts to memorize).

🎤 **Sing with** the Kinect array, your laptop microphone or any USB mic: pick it in
**Configuración → Audio → Micrófono para cantar** (applies on next launch).

> ⚠️ **Alpha software.** This is an early alpha (`v0.1.0-alpha.14`): most of the game is playable, but bugs remain.
> See [known issues](#-known-issues).

## ✨ What you get

> [!TIP]
> ⚡ **Powered by [NativeXRenderer](https://github.com/ElGuslml/NativeXRenderer)**, which draws the game's graphics
> natively with Vulkan instead of emulating the Xbox 360 GPU — that's how it holds a steady 60 FPS (1% low
> ~57–58 FPS in heavy songs on an integrated Radeon Vega 8) with no audio dropouts.

**🖥️ It looks better**

- 🖌️ **Native graphics:** drawn by your graphics card at your screen's resolution, with SMAA, FXAA, NIS, FSR 1.0
  and CAS sharpening.
- 📺 **Real widescreen & ultrawide:** Hor+ panoramic modes (16:10, 21:9, 32:9) fill the screen without stretching
  the dancers or the HUD.
- 🌗 **Modern effects, live:** Yeti blur/bloom and stage reflections you can reduce or disable on the fly, Intel
  **XeGTAO** ambient occlusion calibrated to the engine, sharper shadow maps up to 4×.
- 🧩 **HD texture packs:** drop replacement textures named by their 16-hex hash into `textures/`; they hot-reload
  while you edit them. Built-in DDS dump tool for creators.

**🎮 It plays your way**

- 🕺 **Your body:** real **Kinect v1** (skeleton tracking, hot-plug, depth+color streams for the player
  projection). Sensor in the HUD tells you what it sees: `Kinect (sin jugador / detectado / N jug.)`.
- 🖱️ **No Kinect? No problem:** Virtual Kinect maps mouse + keyboard 1:1 to both arms — radial menus, the White
  Glove two-step confirm, wave-to-skip, guide pause, and quick poses (`1`–`4`, `Q`, `E`). An on-screen **OPCIONES ◆**
  entry sits in the main menu, like the game's own buttons.
- 🎤 **Your microphone:** any Windows recording device mapped as the Xbox 360 USB mic, with gain control and an
  anti-stutter audio mode (0.0% empty periods in testing).
- 👤 **Your name:** set your gamertag in `Configuración → General`; your saves stay untouched.

**🏠 It feels at home on PC**

- ⚙️ **Settings inside the game** (`F2`, the **OPCIONES ◆** main-menu entry, or the HUD button): 8 tabs —
  General, Pantalla, Gráficos, Efectos, Texturas (Mods), Audio, Kinect y Controles, Partidas y Carpetas — every
  row explains itself in the right-hand panel, and changes that need a restart say so (with a restart button that
  only appears when something actually changed).
- 🚀 **RecompLauncher-ready:** `--prepare` validates your copy and `--play` launches it, so it installs in one
  click from [recomplauncher.com](https://recomplauncher.com/) (`recomplauncher.json`).
- 🌍 **Your language:** the game follows Windows (Spanish included) or pick it in settings.

## 🧭 Settings at a glance

| Tab | What you find there |
|---|---|
| ⚙️ **General** | Player name, game language, intro skipping, HUD toggles, restart button. |
| 🖥️ **Pantalla** | Monitor, window mode, resolution (540p–4K), aspect/Hor+, FPS limit, V-Sync. |
| 🎨 **Gráficos** | Renderer (NativeXRenderer Vulkan / Xenos fallbacks), render scale, scene scale, SMAA/FXAA, NIS/FSR/CAS, sharpness, present mode, anisotropic filtering, LOD bias. |
| ✨ **Efectos** | Yeti blur/bloom and reflections (live), XeGTAO quality/resolution/strength, shadow-map resolution. |
| 🧩 **Texturas (Mods)** | HD pack loading by hash, live reload, VRAM budget, DDS dump and hash logging for creators. |
| 🔊 **Audio** | Output device, channels, volume, anti-stutter mode, singing microphone + gain. |
| 🎮 **Kinect y Controles** | Real Kinect v1 vs Virtual Kinect, mouse control, quick-keys guide, live sensor status. |
| 💾 **Partidas y Carpetas** | Open saves/logs/textures folders, clear only the shader cache, change game folder. |

## ⌨️ Controls (no Kinect)

| Action | Input |
|---|---|
| Menus & buttons | **Mouse** — point at the item (reticle turns ice-blue when the game sees you); hold **Left Click** on the White Glove to confirm |
| Wave (skip intro / title) | **Saludar** HUD button, or `Space` / `Enter` / `W` (auto-wave on by default) |
| Pause / Guide | **Pausa / Guía** HUD button, `P`, `Esc` or Right Click |
| Settings | **OPCIONES ◆** (main menu), **Configuración** HUD button, or `F2` |
| Advanced overlays | `F4` (runtime), `F3` (FPS), `F7` (achievements) |
| Fast poses (in song) | `1` `2` `3` `4` `Q` `E` |

Useful flags: `--applehead.gpu_backend=native|d3d12|vulkan`, `--applehead.perf_profile=performance|balanced|accurate`,
`--applehead.audio_mode=stable|balanced|low_latency`, `--applehead.player_name=...`,
`--applehead.force_virtual_kinect=true|false`, `--applehead.aspect_mode=auto|stretch|16:9|16:10|21:9|32:9|4:3`.
Full list in the in-game help and in [`CHANGELOG.md`](CHANGELOG.md).

## 💻 Open source: make it yours

**It's open source (GPLv3).** Read the code, build improvements, make texture packs and share them — just never
share the game's own files.

- 🧩 **Make texture packs:** enable `Volcar texturas` + `Registrar hashes` in Texturas (Mods), upscale the dumped
  DDS files, and drop them into `textures/` named by hash. See `textures/LEEME-TEXTURAS.txt` in-game.
- 🔧 **Build it yourself:** clone recursively, apply the local submodule patches, then build with the preset:

  ```powershell
  git clone --recursive https://github.com/ey-liam/AppleheadReExperience.git
  cd AppleheadReExperience
  git -C native_x_renderer apply ..\patches\native_x_renderer-shader-guard.patch
  git -C native_x_renderer/thirdparty/diligent-core apply ..\..\..\patches\diligent-core-vulkan-patches.patch
  cmake --preset win-amd64-release
  cmake --build --preset win-amd64-release
  ```
  Needs LLVM/Clang, CMake ≥ 3.25, Ninja, Python 3 and Windows SDK 10. Details in [`patches/README.md`](patches/README.md)
  and [`docs/`](docs/).
- 📚 **Under the hood:** a *static recompilation* — the Xbox 360 code is translated to C++ by the
  [ReXGlue SDK](https://github.com/ElGuslml/rexglue-sdk) (fork with USB-microphone support) and drawn natively by
  [NativeXRenderer](https://github.com/ElGuslml/NativeXRenderer) on DiligentCore/Vulkan. Kinect support is a
  high-level `Nui*` bridge (`Kinect10.dll` loaded dynamically — never redistributed).

## 💡 Tips

- 🎤 **To sing well:** in `Audio`, pick your mic and set the gain until the game hears you clearly; laptop mics
  usually need +6/+12 dB. Changes here apply on next launch.
- 🕺 **For the Kinect to see you:** 1.5–2.5 m away, facing the sensor with your body in frame, and
  `Forzar Virtual Kinect` **off** in `Kinect y Controles`. The HUD label tells you what the sensor sees
  (`Kinect (detectado)` while it finds you, `Kinect (N jug.)` once it tracks your skeleton).
- 📺 **For 60 FPS on integrated graphics:** Gráficos → Escala de render `1.0x` + SMAA + NIS, and
  `Escala 3D` at 85% if needed. Live effects in `Efectos` (blur/reflections off) are free FPS.
- 🛡️ **"Windows protected your PC"?** Builds are not company-signed. Click **More info → Run anyway**.
- 📦 **Missing `VCRUNTIME140.dll`?** Install the
  [Microsoft Visual C++ Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe).
- 🎮 **Steam Big Picture:** add `Applehead Re-Experience.exe` as a non-Steam game.

## 🐞 Found a problem?

Open an [issue](https://github.com/ey-liam/AppleheadReExperience/issues) with:
- where in the game it happened, and a screenshot if you can;
- the newest `logs/AppleheadReExperience_NNN.log` next to the game.

If something looks wrong, try the other renderer (`Gráficos → Renderizador → D3D12/Vulkan Xenos`) and say whether
it happens there too.

## ⚠️ Known issues

- 🌐 The original Xbox Live / online features do not exist here (local play only).
- 🕺 The player-projection silhouette with a real Kinect is still being polished: depth and color frames are
  delivered (corrected in Alpha.13), the game accepts and tracks the real player (Alpha.14, verified in live play),
  and the visual result in song select still needs on-camera tuning.
- 🎤 Singing pitch scoring with arbitrary PC/USB microphones is not yet fully validated; Virtual Kinect has no
  player video (by design — no camera).
- 📦 No portable `.zip` release yet (source-only pre-releases for now); Kinect v2/webcam and `--prepare` ISO
  extraction are future work.

## 🙏 Thanks

- The [ReXGlue SDK](https://github.com/rexglue/rexglue-sdk) and its fork by ElGuslml, whose runtime derives from
  [Xenia](https://xenia.jp); [NativeXRenderer](https://github.com/ElGuslml/NativeXRenderer) and DiligentCore;
  [GHWoR: Ultimate Edition](https://github.com/ElGuslml/GHWoR-Ultimate-Edition) for the settings/launcher ideas and
  this README's inspiration; [Free-Riders-Recompiled](https://github.com/YuutaTsubasa/Free-Riders-Recompiled) for
  the Kinect HLE approach; and the RecompLauncher project. Full notices in
  [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).

## 📜 License

GPLv3-only — see [`LICENSE`](LICENSE) and the additional terms in [`ADDITIONAL-TERMS.md`](ADDITIONAL-TERMS.md)
(required when linking NativeXRenderer). Third-party notices: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
