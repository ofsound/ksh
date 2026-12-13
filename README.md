# KSH MIDI Sequencer

KSH by ofsound is a MIDI step sequencer for macOS, iPad, and landscape iPhone. It runs standalone or as a MIDI effect in a DAW.

## Sequencing

- Build up to 16 patterns with up to 64 steps each. Edit velocity, probability, cycle, and Split/Span per step, or use a track to send MIDI CC.
- The grid, Generate, and Pads start with eight tracks. Turn on **Show 16 Tracks** in Settings to access all 16. Turning it off preserves the extra tracks and their playback.
- Use **Generate** to build a drum pattern or **Jam** in standalone to capture one from pads, the computer keyboard, or incoming MIDI.
- Click the project name or **Load** to browse projects and favorites or edit the current project’s details.

## Live controls

- Open **Module view** in Settings for vertical instrument controls, pan, volume, output meters and note activity. Below each fader, **M** mutes and **S** solos the track. Shift-click **S** to change the solo group on desktop. On touch, tap **S** to add or remove a track. Mute changes made during solo take effect when solo ends.
- Double-click or double-tap a velocity edge or split divider to open manual drawing. The track expands vertically while step timing stays aligned. Drag across hits to set velocity or CC values, then tap outside the enlarged track to restore the previous view. The drawing session is one undo step.
- Scroll over an active step or split hit to adjust velocity, CC value or probability. In Chance, scroll over the cycle strip to adjust length. Hold Command for larger increments. **Settings → Flip scrollwheel direction** is on by default. Turn it off to restore the previous direction for value edits. Smooth scrolling navigates when the grid is zoomed or has more tracks offscreen.
- In the full editor, choose **Mute Mode** in Settings. Tap a step or drag a rectangle to mute or restore hits. On/Off temporarily changes track power. **M** toggles a mute and **S** solos one track. Shift-click **S** to add or remove a track. Solo overrides M until released. Power and individual step mutes still apply.
- Drag vertically in any of the three columns to extend the range. Drag back to shrink it or press Escape to cancel. Shift-drag **M** to invert each mute. Command-click a column button to reset that column. Each pattern keeps its own temporary changes until you leave Mute Mode.

## Formats and routing

- In Logic, insert the AU in a **MIDI FX** slot before the instrument.
- In Ableton Live, insert the VST3 in the instrument slot of a MIDI track. On a second track with a synth, set **MIDI From** to the KSH track, select **KSH** as the source, and set monitoring to **In**.
- The macOS Ninja build produces Standalone, AU, VST3, and CLAP. Xcode builds AUv3. See the [iOS build instructions](docs/iphone-release.md) for iPad and iPhone presets.

## Build and test

On macOS, install Xcode or its Command Line Tools, CMake, and Ninja.

```sh
git submodule update --init --recursive
cmake -B Builds -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build Builds
ctest --test-dir Builds --output-on-failure
```

The Debug standalone bundle is at `Builds/KSH_artefacts/Debug/Standalone/KSH.app`. With `KSH_COPY_PLUGIN_AFTER_BUILD` enabled, CMake copies desktop plugins to `~/Library/Audio/Plug-Ins/`. Use a Release build for performance testing.

### Ableton Link

Link shares tempo and beat phase in standalone. In the full editor, open **Link** in the footer. On iPhone, use **Menu → Settings**.

- For macOS builds, point `KSH_ABLETON_LINK_SOURCE_DIR` at the Ableton Link C++ SDK checkout with its Asio submodule.
- For iOS builds, point `KSH_LINKKIT_SDK_DIR` at the extracted LinkKit SDK. The app’s provisioning profile needs Apple’s multicast networking entitlement, and peer discovery requires Local Network access.

## Development and releases

KSH uses JUCE 8, C++23, CMake, and Catch2. The sequencer engine lives in `source/engine/` and the native editor in `source/ui/`. The audio thread reads immutable playback snapshots and evaluates steps in real time. See [Playback](docs/native-playback.md) and [UI synchronization](docs/ui-sync.md).

GitHub Actions runs build and validation jobs for macOS and iOS. See [TestFlight](docs/testflight.md) for signed builds and archive verification.
