# KSH MIDI Sequencer

KSH by ofsound is a MIDI step sequencer for macOS, iPad, and landscape iPhone. It runs standalone or as a MIDI effect in a DAW.

## Sequencing

- Build up to 16 patterns with up to 64 steps each. Edit velocity, probability, cycle, and Split/Span per step, or use a track to send MIDI CC.
- The grid, Generate, and Pads start with eight tracks. Turn on **Show 16 Tracks** in Settings to access all 16. Turning it off preserves the extra tracks and their playback.
- Use **Generate** to build a drum pattern or **Jam** in standalone to capture one from pads, the computer keyboard, or incoming MIDI.
- Set **Settings → Recording Settings → Record Quantize** to Off, 25%, 50%, 75% or 100%. **Recording Offset** adjusts timing in milliseconds.
- Applying an **All Tracks** scale preset switches Sound tracks to the preset’s MIDI outputs. The sound patches remain available when you switch back.
- Click the project name or **Load** to browse projects and favorites or edit the current project’s details.

## Live controls

- Assign **Sound** to a track to reveal the **Sound modules** mixer icon in the footer. In compact layouts, open **Sound modules** in Settings. The horizontal master fader controls the combined module output and shows stereo peaks. Double-click to type a level (80% is unity). The metronome has its own volume.
- In either sound view, tap the current module name to switch between Kick, Snare, Hat and FX. Each module remembers its patch on that track.
- The rack shows one row per track. Scroll vertically to reach additional tracks. Use Undo and Redo beside Select to review edits. The active M and S buttons use each track’s color.
- Most rack dials fill clockwise from six o’clock. Tune, Filter and Pan fill to either side of noon. Press a dial to see its value in place of the label, drag vertically to adjust it, or double-click to type. Hits light the indicator beside the track number in the rack and pulse the outline in the single-track editor.
- **Tune** changes pitch and speed together over ±24 semitones. **Decay** fades each hit before the delay and reverb sends. Enter zero for the original pitch or **Full** for the original tail.
- Hold or right-click **Filter** in either module view or Melodic to choose Classic, Ladder 12 dB or Ladder 24 dB. Turn left for low-pass, right for high-pass, or center to bypass. The 24 dB slope cuts more steeply.
- Right-click or hold **Saturation** for Soft clip, Hard clip or Foldback. Right-click or hold **Reverb** for Room, Hall or Early reflections. Drag either knob to change the amount.
- Track headers stay active while editing sounds. In standalone, Space starts and stops playback. Beside the track number, **M** mutes and **S** solos the track. Drag across tracks to sweep either control. Shift-click **S** to change the solo group on desktop. On touch, tap **S** to add or remove a track. Mute changes made during solo take effect when solo ends.
- On touch, tap **V** at the right end of a track to open manual drawing. Double-tap **Clear Track** in the track settings to clear it. On desktop, click the pulsing marker once or double-click a velocity edge or split divider to draw. Drag from the marker for a straight line. The track expands vertically while step timing stays aligned. Drag across hits to set velocity or CC values, then tap outside the enlarged track to restore the previous view. The drawing session is one undo step.
- Scroll over an active step or split hit to adjust velocity, CC value or probability. In Chance, scroll over the cycle strip to adjust length. Hold Command for larger increments. **Settings → Flip scrollwheel direction** is on by default. Turn it off to restore the previous direction for value edits. Smooth scrolling navigates when the grid is zoomed or has more tracks offscreen.
- In the full editor, toggle **Mutes** between **Pads** and **Record**. Tap a step or drag a rectangle to mute or restore hits. **M** toggles a mute and **S** solos one track. Shift-click **S** to add or remove a track. Solo overrides M until released. Saved track mutes and individual step mutes still apply.
- Drag vertically in either column to extend the range. Drag back to shrink it or press Escape to cancel. Shift-drag **M** to invert each mute. Command-click a column button to reset that column. Each pattern keeps its own temporary changes until you leave Mute Mode.

## Melodic

Open **Settings → Melodic** or choose **Melodic** in the Sound modules header. Switch it on to play all Note tracks through one 32-voice instrument. Sound tracks keep their drum modules, CC tracks keep sending controllers, and the original MIDI output remains available. The synth level feeds the same master fader and meters as the drums. The Apple MIDI FX builds have no instrument output.

- **Solo** fades the drum rack out while you audition Melodic. Switching Solo off, turning Melodic off, or closing the synth restores the rack. Solo leaves track mutes, MIDI output and saved projects alone.
- **Octave** (±3) and **Semitone** (±12) transpose the instrument, including live notes, without changing outgoing MIDI. **Filter** sweeps from low-pass through neutral to high-pass. **Delay** follows the tempo at eighth notes. Reverb and delay are stereo and independent of the rack effects. These controls save with the preset.
- **Try a chord** by setting three tracks to Note, choosing C, E and G, and enabling a step in the same column on all three. Applying an All Tracks scale is another way to switch from the starter kit to notes.
- **Play live** on the two-octave keyboard or with a MIDI controller, even while stopped. The on-screen keyboard auditions the synth locally. Incoming notes 0–16 remain reserved for pattern changes. Standalone MIDI Thru controls external forwarding independently of local sound.
- **Spectrum XY** shapes four noise-driven resonances at the fundamental and its second, third and sixth harmonics. Drag horizontally to change spectral tilt, vertically to scoop or emphasize the mids. The curve displays the spectral shape. Raise Harmonics to hear stronger changes. One drag is one undo step.
- **Presets** opens from the sound name. Choose a factory sound or use **Load** and **Save** for your own sounds. Both loading a sound and playing the on-screen keyboard turn Melodic on. Use a new name to save a copy. User presets use the `.kshmelodic` extension in the Melodic folder, with their own favorites, folders, author and description. On Mac, the local folder is `Documents/ofsound/KSH/Melodic`. iCloud appears when available.
- Each project embeds the sound and its on/off state. Moving or deleting a preset leaves existing projects playable. Older projects open with Melodic off.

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
