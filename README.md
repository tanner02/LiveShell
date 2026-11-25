<p align="center">
  <img src="assets/icon0.png" width="140" alt="LiveShell Engine">
</p>

<h1 align="center">LiveShell Engine</h1>

<p align="center"><b>Video and experimental real-time wallpapers for the PS5 home screen.</b></p>

<p align="center">
  <img src="https://img.shields.io/badge/version-1.7.0-white?style=flat-square" alt="version">
  <img src="https://img.shields.io/badge/platform-PS5-white?style=flat-square" alt="platform">
  <img src="https://img.shields.io/badge/video-H.264%20%7C%20HEVC%20%E2%89%A44K-white?style=flat-square" alt="video">
  <img src="https://img.shields.io/badge/license-GPL--3.0-white?style=flat-square" alt="license">
</p>

---

## Features

- **Imported wallpapers (experimental)**: convert supported Wallpaper Engine web/2D projects once on a PC, then play the local `.lsw` bundle on PS5 without a PC connection. Includes a limited Canvas2D JavaScript host and 2D image layers; see [importing and compatibility](IMPORTING.md). Colorful Matrix and Spinning Stars OLED were visually verified on PS5 at approximately 29 fps. Parent/group transforms and animated texture atlases were also verified with a partial Anime Girl Error System import at approximately 29.3 fps; the user confirmed a responsive home screen. The SceneScript milestone adds a limited host for core 2D properties. Host checks include actual Bluefire and Cat and bee scripts; their main puppets remained unsupported at that milestone. The version-3 motion test reported approximately 29.43 texture publications/s, with visible motion and a responsive home screen confirmed by the user. Version 4 adds core property timeline curves and playback controls. Its partial Bluefire import reported approximately 29.19 texture publications/s; the user confirmed swaying flames and a responsive home screen.

- **Experimental selected GPU playback**: **Imported (GPU)** uses one shared script runtime/clock across CPU mode 4 and GPU mode 5. A running native helper renders supported selected 2D scenes at 1080p; unavailable or unsupported GPU paths use CPU compatibility playback. Fixed 3×3 blur retains its earlier native18 authored PS5 offscreen pixel proof. Source schema 14 now adds a bounded, known-source `blurprecise` reconstruction: static unmasked `BLURALPHA=1`, kernels 3/7/13 and per-axis scales 0.01–2, with two ordered RGBA8 passes and a sampled-tap work cap. Main `650c3ace…` and native21c/version `01.000.033` are installed. Their authored PS5 capture passed all 1080p pixels and RGBA channels with maximum error one byte and no exclusions; the user confirmed smooth Cat animation, a correct clock and responsive Home on the updated build. Import emits an assumptions warning because original-engine framebuffer/sampler/routing defaults remain unknown; this is no Wallpaper Engine parity claim. The user confirmed Cat text/animation on the previous build and, after the clock fix, a matching clock. Broad pacing and compatibility checks remain pending. See [scope and evidence](IMPORTING.md#selected-gpu-playback).

- **2D scene text (schema 11)**: explicitly supplied offline font atlases support dynamic single-line ASCII text through the shared scene VM and existing mesh renderer. No runtime font engine or shaping is required. The earlier native19 text release passed an authored offscreen pixel comparison; current Cat Home checks confirm visible text, a matching clock and animation. See [font-atlas conversion](IMPORTING.md#scene-text-and-explicit-font-atlases-schema-11).

- **Opacity effect alpha (schema 12)**: unmasked opacity callbacks/user bindings target a final effect slot independently of layer alpha. Current main `5653eb72…` retains this feature with the unchanged native20/version `01.000.032` helper. The native20 offscreen capture used the earlier main identified in the importing guide. An authored native20 FHD oracle passed every pixel with 128 GPU effect passes and zero CPU effect fallback; real Cat click input remains disconnected. See [scope and proof](IMPORTING.md#opacity-effect-alpha-schema-12).

- **Provided Canvas fonts (schema 13)**: web imports can explicitly bundle offline font atlases for single-line ASCII `measureText`/`fillText`. Authored and Consolas Matrix bundles passed automated console checks; the user confirmed readable, moving Matrix text and a responsive Home. Web output remains CPU 320×180. See [conversion and limits](IMPORTING.md#provided-canvas-fonts-schema-13).

- **Local clock correction**: the current main derives QuickJS local-time offsets from initialized standard calendar fields. The console diagnostic matched native time, and the user confirmed “Clock matches and animation works” in the partial Cat wallpaper. See [clock and Home evidence](IMPORTING.md#clock-correction-and-cat-home-check).

- **Script execution budget**: the installed timer update charges the nominal 24 ms frame budget to calling-thread CPU time, retaining infinite-loop interruption. It falls back to steady wall time if the CPU clock is unavailable at scope start; later invalid clock reads fail closed. A 120-second CatAndBee status soak passed. See [runtime behavior and evidence](REALTIME.md#installed-script-cpu-timer-evidence).

- **Experimental real-time backgrounds**: Aurora, Waves, and Starfield are generated locally from time and mathematical scene functions, with live speed control. No video is used for these scenes. See [real-time implementation and validation](REALTIME.md).

- **Discover**: hundreds of animated wallpapers to download right on the PS5, by category (Anime, Games, Movies, ...) the list updates by itself.
- **Library** tab with all your games and apps, to give each one its own video (experimental).
- **PS Store only**: the video shows only on the PlayStation Store tile, with its own video.
- **Playlists**: your wallpaper changes by itself through the videos you pick.
- **Sound**: videos with sound play it.
- **Game music**: a game's own theme keeps playing when its video has no sound or Sound is on Mute
- **Your clips** from internal storage or a USB drive
- **Looks**: Dim, Vignette, Haze, all combinable
- **Hide in Settings**: Settings keeps the normal PS5 background
- **Pause while a game runs**, so games get the video decoder
- **Parallax** effect when moving between games
- **Random video** on every start
- **Rest mode**: comes back on its own after waking the PS5
- **Home-screen app** to pick, delete and control everything
- **Phone / PC page** to upload, play and delete videos

## Install

Needs a jailbroken PS5 with a payload loader.

1. Copy `.mp4` files to `/data/LiveShell/video`, or to a `liveshell` folder on a USB drive.
2. Load `liveshell.elf`.
3. Open the **LiveShell Engine** on the home screen (Media).

Videos: H.264 or HEVC, 8-bit, up to 4K, with or without sound. 
4K / 2K play as the main wallpaper or in PS Store only mode, and hide while a game is open.

## Discover

1. Open the **Discover** tab.
3. Download and Press **Use**: it plays on the home screen or per game. Downloaded wallpapers also appear in **All** tab.

## A video for a game (experimental)

1. Open the **Library** tab and pick a game or app.
2. Choose its video. **Reset** gives it back the default background.

Keep all videos in one place (internal **or** USB) for the quickest switching.

**A video for every tile**

- 🎮 **Games**: PS5 and PS4
- 🧩 **Homebrew and web-app tiles**: Payload Manager, etaHEN Toolbox, and more
- 🛍️ **PlayStation Store**: with PS Store only.

## Folders on the PS5

| Path | What |
|---|---|
| `/data/LiveShell/video/` | Your videos |
| `<USB>/liveshell/` | Videos on a USB drive |
| `/data/LiveShell/video/.content/` | Imported `.lsw` bundles |
| `/data/LiveShell/config.txt` | Settings |
| `/data/LiveShell/liveshell.log` | Log |

## Building

Linux or WSL, with the [PS5 payload SDK](https://github.com/ps5-payload-dev/sdk) and the [OnionHEN](https://github.com/aydencharles/onionHEN) v0.9.0-beta2 source tree.

```sh
ONIONHEN=~/onionHEN-beta2 PS5_PAYLOAD_SDK=~/ps5-payload-sdk tools/build.sh
```

`src/` is copied into OnionHEN as `source/liveshell` and built as the `liveshell` target.

## Credits

- **[OnionHEN](https://github.com/aydencharles/onionHEN/)**: payload injector, detour library and ShellUI groundwork
- **[PS5 Payload SDK](https://github.com/ps5-payload-dev/sdk)**: toolchain and PS5 libraries

## License

GPL-3.0. See [LICENSE](LICENSE).
