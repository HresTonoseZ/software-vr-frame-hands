# FrameHands

[![Release](https://img.shields.io/github/v/release/HresTonoseZ/software-vr-frame-hands)](https://github.com/HresTonoseZ/software-vr-frame-hands/releases/latest)
[![Build](https://github.com/HresTonoseZ/software-vr-frame-hands/actions/workflows/build.yml/badge.svg)](https://github.com/HresTonoseZ/software-vr-frame-hands/actions/workflows/build.yml)

Hand tracking for the **Steam Frame**.

![FrameHands](docs/home.png)

## About

FrameHands tracks your hands with the Steam Frame's own cameras and gives them to SteamVR: hands in the dashboard
and in games, and a laser to point. The tracking is taken from
[UmeFrame](https://github.com/Minty245/UmeFrame) and tracks exactly as UmeFrame does; FrameHands packages it like
FrameAwake and FrameFX. The gestures are FrameHands' own (below, and the window's **Gestures** page).

- A Steam-style window with large controls and controller haptics. Open it from the **+** menu.
- **Hands**: pick the hand you see in the dashboard: bones, a ghost hand, a solid hand or Valve's slim glove.
- **Hand tracking** on and off with one switch. Tracking runs while the window is open; closing it
  stops tracking. **Start with the headset**: the window opens when SteamVR starts.
- **Gestures** (`gesture_set = framehands`). You point with SteamVR's own head pointer (a dot where you look, as the
  headset's side button turns it on). Right hand: a quick pinch clicks there; a pinch held holds the click
  (drag) until you let go; meanwhile a left pinch held is a second hold for apps (to turn and move what you carry). Left hand: open palm towards you, then a fist, opens and closes the dashboard; open
  palm, then the OK sign, toggles passthrough (the palm first keeps them from firing by chance). Both open hands with the palms towards
  you, held, recenter. Nothing else clicks. `framehands gestures off` (or the Gestures page) leaves only the hands.
  (`pointer_gun = 1`: a gun with the right hand switches to the hand's own laser and back.)
- **Sleep** to keep the headset cool while you don't need hands (typing at a PC, say): make a triangle with both
  hands, thumb tip to thumb tip and index tip to index tip, other fingers straight, and hold it for a second. The
  hands go away and the hand model runs only a few times a second; tracking starts this way (`sleep_on_start`), so hold the triangle to bring them; the same triangle brings them back
  (`sleep_gesture` and friends in `handtracking.conf`). With no hand in view (and no controller in a hand) for 30 s
  it also sleeps by itself and wakes as soon as a hand is back; the **Gestures** page sets how long (or never).
- **UmeTrack's models** are built on the headset with one button (a few minutes; nothing to install on a PC).
- A JSON API, so other apps and scripts can control FrameHands.
- **Gestures for apps with their own pointer** (an overlay that points with your gaze, say): the right hand also has
  `/input/gesture_click` (a quick pinch) and `/input/gesture_hold` (a pinch held; on the left hand, its pinch while the
  right one holds) for SteamVR Input bindings, on the
  headset and on a PC. Nothing binds them by default, so games and SteamVR's menus are unchanged.
- Update, roll back and uninstall from the window. No root, and uninstalling leaves nothing behind.
- **Hands in PC games** while the Frame streams to a PC: a small SteamVR driver on the PC gets them straight from the
  headset (Steam Link doesn't carry them). Nothing to start on the PC: SteamVR loads the driver.
- The camera mode, the IR light and SteamVR's settings are never changed.

Developer: **HresTonoseZ**

## Credits and licences

FrameHands is built on other people's work:

| What | By | Licence | Used for |
|---|---|---|---|
| [UmeFrame](https://github.com/Minty245/UmeFrame) | Minty and Lumince | MIT | the camera tap, the tracker, the SteamVR driver, the model build scripts (`engine/`, `tracking/`) |
| [UmeTrack](https://github.com/facebookresearch/UmeTrack) | Meta | **CC BY-NC 4.0** | the hand tracking network |
| [MediaPipe Hands](https://github.com/google-ai-edge/mediapipe) | Google | Apache-2.0 | finding the hands (lite models in `tracking/mediapipe/`) |
| [Ultraleap GenericHand](https://github.com/ultraleap/UnityPlugin) | Ultraleap | Apache-2.0 | the Ghost and Solid hands |
| [SteamVR VR glove](https://github.com/ValveSoftware/steamvr_unity_plugin) | Valve | BSD-3-Clause | the Glove hands |
| [stb_image](https://github.com/nothings/stb) | Sean Barrett | MIT / public domain | hand textures |
| [ncnn](https://github.com/Tencent/ncnn) | Tencent | BSD-3-Clause | runs the networks' image backbones |
| [ONNX Runtime](https://github.com/microsoft/onnxruntime) | Microsoft | MIT | runs the networks |
| [OpenVR](https://github.com/ValveSoftware/openvr) | Valve | BSD-3-Clause | SteamVR driver headers |

**UmeTrack is for non-commercial use only** (CC BY-NC 4.0). FrameHands never ships UmeTrack's weights: the headset
downloads Meta's public release and builds the models itself (**Build UmeTrack's models**). Neither FrameHands nor
the models built with it may be used commercially. Without UmeTrack's models FrameHands tracks with MediaPipe alone.

The licence texts are in `third_party/`, `tracking/umetrack/LICENSE` and `tracking/mediapipe/LICENSE`, and on the
headset in `~/.local/share/framehands/app/licenses/`.

## Install

**On the headset:** switch to Desktop Mode, open **Konsole** and run

```bash
curl -fsSL https://raw.githubusercontent.com/HresTonoseZ/software-vr-frame-hands/main/packaging/get.sh | bash
```

**From a PC:** on the headset enable **Settings → System → Developer Mode** and SSH. Download the
[source code](https://github.com/HresTonoseZ/software-vr-frame-hands/archive/refs/heads/main.zip), double-click
**`Install.bat`** and enter the headset address (Enter = `frame.local`).

Both install the [latest release](https://github.com/HresTonoseZ/software-vr-frame-hands/releases/latest).
`Install.bat` also sets up the PC (see **Hands in PC games** below); `Install.bat --pc-only` does only that,
`Install.bat --no-pc` only the headset.
After that, open **FrameHands** from the **+** menu:

1. Turn **Hand tracking** on.
2. **Build UmeTrack's models** (a few minutes, ~1 GB downloaded and deleted afterwards).
3. **Restart SteamVR** once, so it loads the camera tap and the hand driver.

- **Update:** About → Check for updates, or run `Install.bat` again. Your settings and built models are kept.
- **Roll back:** About → Go back to the previous version (kept after each update).
- **Uninstall:** About → Uninstall, or run `Uninstall.bat` on the PC.

Every download is checked against the release's `.sha256`. An update puts the new version next to the old one and
switches over in one step, so a cut-off update leaves the old version working.

## Hands in PC games

Steam Link carries the Frame's controllers to the PC but refuses other hand devices, so FrameHands sends the hands to
the PC itself. `Install.bat` installs the PC part:

- the driver, copied to `%LOCALAPPDATA%\FrameHands\pc\framehands` and registered with SteamVR (`vrpathreg`), with
  `framehands-handview.exe` next to it: the hand you see in SteamVR's own space and over its menus, as on the headset
  (the driver starts it; it uses SteamVR's `openvr_api.dll` and the graphics driver's Vulkan; its log:
  `handview.log` in the driver folder; its look follows the headset's, which the tracker sends over: `headset_look.txt` there, and `hand_model` etc.
  in `%LOCALAPPDATA%\FrameHands\driver.txt` win; while the headset's own menu is open over the stream, the
  headset draws the hands and the PC hides its own, so there is one pair);
- a Windows Firewall rule letting the hands in: inbound UDP 27870 from the local network (one administrator prompt).

Then just stream: SteamVR on the PC loads the driver when it starts, the driver announces the PC on the local
network every 2 s, and the tracker on the headset sends the hands there while hand tracking is on. Games get them
like Valve Index hands (the skeleton, and games' Index and Touch bindings remapped); a controller picked up takes
its hand's place, as on the headset. Steam Link's own limit stays: a controller reaches the PC only if it is on when
the stream starts.

- **Updates: one button for both.** The PC follows the headset. Update now (About) updates the PC first (driver
  and hand view), while you stream with hand tracking on (the progress bar shows it), then the headset; SteamVR on
  the PC then restarts by itself to use it (closed as its own window's close button does, started again through
  Steam; the stream reconnects). A PC that wasn't reachable then, or a rollback on the headset, catches up the next time
  you stream; About shows where the PC is. The driver downloads only that
  release's `framehands-win64.zip` from this repository's releases, checked against its `.sha256`, and only when the
  Frame it gets hands from asks (its log: `%LOCALAPPDATA%\FrameHands\pc\framehands\update.log`).
- **Network that drops broadcasts:** set the PC's address on the headset (`pc_host = 192.168.x.y` in
  `handtracking.conf`) or the headset's on the PC (`frame_host = ...` in `%LOCALAPPDATA%\FrameHands\driver.txt`).
- **Is it working?** SteamVR's `vrserver.txt` on the PC shows `[framehands] first hand packet received`; the
  tracker's log on the headset shows `PC output: sending hands to ...`.
- **Remove:** `Uninstall.bat --pc-only` (or `Uninstall.bat` for both) takes out the driver, its folder and the
  firewall rule.
- **Build it yourself:** `packaging\package_pc.ps1` (Visual Studio with C++) makes `dist\framehands-win64.zip`;
  `packaging\pc_driver.ps1` installs this folder's build when no release has one yet.

## Screenshots

| Hands | Developers | About |
|---|---|---|
| ![Hands](docs/hands.png) | ![Developers](docs/developers.png) | ![About](docs/about.png) |

## API

```bash
framehands status                    # current state
framehands enable | disable | toggle [--restart-steamvr]
framehands autostart on | off        # open the window (and so tracking) when SteamVR starts
framehands restart-steamvr           # loads / unloads the camera tap and the driver
framehands hands ghost               # the hand you see: off | capsules | ghost | solid | glove
framehands gestures on | off         # gestures in SteamVR; gestures sleep on | off: the sleep triangle
framehands restart                   # restart the tracker
framehands models build              # build UmeTrack's models on the headset
framehands apply | release           # start tracking / stop it (the window does this)
framehands update [--install]        # check releases for a newer version / install it
framehands rollback                  # go back to the version before the last update
```

The command is `~/.local/bin/framehands`. Every command prints one JSON object; add `--pretty` to indent it.
On an error it prints `{"ok":false,"error":"..."}` and exits with code 1. Bad usage exits with code 2.
An open window shows changes made through the API at once.

## How it works

Hand tracking is four pieces, all from UmeFrame:

1. **camtap** (`libframehands_camtap.so`) is loaded into SteamVR's camera service (XRService) through a systemd
   drop-in that adds it to `LD_PRELOAD`. It only reads the camera frames and passes them to the tracker over a
   Unix socket; it changes nothing in XRService.
2. **The tracker** (`framehands-tracker`, a systemd user service) finds the hands with MediaPipe, tracks them with
   UmeTrack (8-bit, its image backbone in ncnn) and sends the poses to the driver over UDP on 127.0.0.1.
3. **The SteamVR driver** (`driver_framehands`, registered in `openvrpaths.vrpath`) turns them into SteamVR hands:
   the skeleton, pinch input, the laser, and handing over to the controllers when you pick them up. While the Frame
   streams to a PC, the same driver built for Windows does that on the PC, with the hands the tracker sends it over
   UDP 27870 (it finds the PC by its announcements on UDP 27871); head poses go back to the tracker so it places
   the hands in the room.

4. **The hand view** (`framehands-handview`, started by the driver) draws the hand you see in the dashboard and while
   no game draws its own: an OpenVR overlay at each hand, drawn with Vulkan. **Hands** picks the look
   (`hand_model` in `driver.txt`); your own rigged `.glb` goes in `~/.local/share/framehands/user/hands/`.

SteamVR loads camtap and the driver when it starts, so turning hand tracking on or off takes one SteamVR restart.
The tracker runs while the window is open; **Start with the headset** opens the window when SteamVR starts. Settings:
`~/.local/share/framehands/user/handtracking.conf` (tracker) and `driver.txt` (driver), with UmeFrame's defaults.

## Files on the headset

| Path | What |
|---|---|
| `~/.local/share/framehands/app/` | the program, the driver, camtap, the MediaPipe models; an update replaces it as a whole |
| `~/.local/share/framehands/app.previous/` | the version before the last update, for a rollback |
| `~/.local/share/framehands/user/` | settings and UmeTrack's built models |
| `~/.local/share/framehands/logs/` | the tracker's, the hand view's and the model build's logs |
| `~/.local/share/applications/framehands.desktop` | the **+** menu entry |
| `~/Desktop/FrameHands.desktop` | desktop shortcut |
| `~/.local/bin/framehands` | the API command |
| `~/.config/systemd/user/steamvr.service.d/framehands-camtap.conf` | only while hand tracking is on: loads camtap |
| `~/.config/systemd/user/framehands-tracker.service` | only while hand tracking is on: the tracker |
| `~/.config/systemd/user/framehands-autostart.service` | only with **Start with the headset**: opens the window |
| `~/.config/openvr/openvrpaths.vrpath` | only while hand tracking is on: one entry in `external_drivers` |
| `~/.config/openvr/config/framehands/` | an empty folder SteamVR makes when it loads the driver |
| `/run/user/<uid>/framehands*` | sockets and markers in RAM, gone after a reboot |
| `~/.cache/framehands-modelbuild/` | only while UmeTrack's models are being built |

Names: **FrameHands** where you read it (window, menu, shortcut), `framehands` for files, commands and services.
No root: the read-only system partition is never touched. Uninstalling removes all of the above and restarts SteamVR
if it had camtap or the driver loaded.

## Repository

| Path | What |
|---|---|
| `src/` | core: hand tracking on and off, autostart, the API (`main.cpp`) |
| `panel/` | the window |
| `tools/` | `make_icon.py`: the icon, in one style with the other Frame apps' |
| `engine/` | from UmeFrame: camtap, the tracker, the SteamVR driver, the hand view and their tests |
| `tracking/` | the MediaPipe lite models and the scripts that build UmeTrack's models |
| `config/` | default `handtracking.conf` and `driver.txt` |
| `packaging/` | `get.sh`, `install.sh`, `uninstall.sh`, `update.sh`, `package.sh`, `build_models.sh`, `deploy.ps1`, `build.ps1` |
| `tests/` | unit tests of the core |
| `third_party/` | licences of UmeFrame, Ultraleap's hand, Valve's glove; stb_image |
| `docs/` | screenshots |

CI builds and tests every push.

A version tag (`vX.Y.Z`, matching the version in the source) publishes a **release**. The installers and in-app
updates use the latest release.

Local builds:
- `bash packaging/package.sh` builds natively on aarch64.
- `packaging\build.ps1` builds with Docker.
- `packaging\deploy.ps1 -FromSource` builds this checkout on the headset, installs it and deletes the sources and
  the build (in `~/.cache`) afterwards, also when the build fails.

The scripts in `packaging/` are the same in FrameAwake, FrameFan, FrameFX and FrameHands apart from the app's names and
the part of `install.sh` marked as the app's own.

`framehands --snapshot out.png [page]` renders the window without a display.

## The Frame apps

| App | What it does |
|---|---|
| [FrameAwake](https://github.com/HresTonoseZ/software-vr-frame-awake) | Keeps the headset awake when you take it off |
| [FrameFan](https://github.com/HresTonoseZ/software-vr-frame-fan) | Runs the fan your way, never below a safety floor |
| [FrameFX](https://github.com/HresTonoseZ/software-vr-frame-fx) | Sharpness, colour and levels for the whole image |
| [FrameHands](https://github.com/HresTonoseZ/software-vr-frame-hands) | Hand tracking with the headset's own cameras |

The same window, install, updates and JSON API in all four.
