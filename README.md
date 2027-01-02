# KSH MIDI Sequencer

KSH by ofsound is a MIDI step sequencer for macOS, iPad, and iPhone. It runs standalone or as a MIDI effect in a DAW.

## Sequencing

- Build up to 16 patterns with up to 64 steps each. Edit velocity, probability, cycle, and Split/Span per step, or use a track to send MIDI CC.
- New standalone and audio plug-in projects start with 16 tracks. The first eight are Kick, Snare, Hat and five FX sounds. Tracks 9–16 play C minor pentatonic from C3 through F4. The default order puts Kick at the bottom. Saved track order and display preferences still apply. Turning off **Show 16 Tracks** preserves the extra tracks and their playback.
- Use **Generate** to build a drum pattern or **Capture** in standalone to record one from pads, the computer keyboard, or incoming MIDI.
- In desktop standalone, incoming MIDI notes 36–43 (C2–G2) play drum modules on tracks 1–8. A track switched away from drums releases its key to the synth.
- Choose **Save As → Save as default** to use a snapshot for **New** on this device. Choose it again to replace the snapshot or restore the factory default.
- In Select mode, **Shift**-drag selected steps to duplicate them. Hold **Option** and drag one selected step vertically to adjust Chance across the selection. Release Option to return to Select.
- In iPhone portrait, tap **Select** or hold a step, then tap more steps to edit them together. Use **Roll / Triplet** to reveal shortcuts. Tap cycle numbers to extend or toggle the pattern and double-tap to reset it. Tap **Done** to close the inspector.
- Drag **Settings → Recording → Quantize** from 0% to 100%. On iPhone in portrait, drag Quantize in the menu. **Recording Offset** adjusts timing in milliseconds.
- Applying an **All Tracks** scale preset switches Sound tracks to the preset’s MIDI outputs. The sound patches remain available when you switch back.
- To change just a range, hold **Shift** or **Select** and drag vertically across the note or module buttons in the full grid. Check the highlighted track numbers in the scale inspector. Presets start at the first selected track and transpose stays within the range. Click outside or press Escape to clear it.
- Shift-drag down the power buttons or across **S** buttons to toggle solos live. Drag back to restore tracks as they leave the range.
- Click the project name or **Load** to browse projects and favorites or edit the current project’s details.

## Views and Song Mode

Use the segmented footer to switch between **Grid**, **Melodic**, **Sound Modules** and **Song**. In standalone, **1–4** select the visible buttons from left to right. For the starter kit, **1** is Grid, **2** is Melodic, **3** is Sound Modules and **4** is Song.

- In the macOS standalone editor, open **Settings** and choose a destination under **MIDI Out**. **MIDI Thru** forwards incoming notes to that output. Under **Ableton Link**, enable **Sync tempo and beat** to join a session, then optionally enable **Start/Stop Sync**. The gear pulses with MIDI activity. Compact layouts keep the MIDI tab.
- Open **Song** from the footer or compact Settings. Tap one of the 16 patterns to append it, or drag it into the arrangement. Drag a block to reorder it. Each block references the original pattern, so editing that pattern changes every occurrence.
- Right-click or hold a block to set its length, duplicate it or remove it. **1×** plays the pattern at its own step count. **0.5×** plays the first half. Fractional lengths round to the nearest step with a one-step minimum. Each block starts at the beginning of its track loops. The arrangement uses the current grid division.
- Adding the first block enables **Song Mode**. Playback loops the arrangement even after you leave the view. Turn Song Mode off to audition the selected pattern. Projects retain up to 512 blocks and the playback setting.

## Live controls

- Assign **Sound** to a track to reveal the **Sound modules** mixer icon in the footer. In compact layouts, open **Sound modules** in Settings and tap the rack icon in the header to close it. The horizontal master fader controls the combined module output and shows stereo peaks. Double-click to reset to unity (80%). The metronome has its own volume.
- In either sound view, press the module name, drag to Kick, Snare, Hat or FX and release. A tap opens the list for a second tap. Each module remembers its patch on that track.
- The rack sits below the main header and shows one row per track. On iPhone it opens at tracks 1–4 in the current track order. Each drum track limits sample peaks to −0.1 dBFS before mixing. Watch the master meter for summed peaks. Scroll vertically to reach additional tracks. Use Undo and Redo beside Select to review edits. The active M and S buttons use each track’s color.
- Rack dials show the value in the outer third of the ring. Most fill clockwise from six o’clock. Tune, Filter and Pan fill to either side of noon. Press a dial to see its value in place of the label, drag vertically to adjust it, or double-click to reset. Drag the **Sample** number vertically to browse, tap − or + to move one sample at a time, or click the number and use the Up and Down arrows. Hits light the indicator beside the track number in the rack.
- **Tune** changes pitch and speed together over ±24 semitones. **Decay** shows the sample after the fade at its current tuning. Drag up to lengthen the tail or down to shorten it. The fade runs before the delay and reverb sends. Double-click Tune for the original pitch or Decay for the full tail. Right-click or hold Decay to choose a Natural, Linear, Fast or Extra fast slope. The Filter menu also offers Resonance. Both options are saved per track.
- Right-click on desktop or touch and hold **Filter** in either module view or Melodic to choose Classic, Ladder 12 dB or Ladder 24 dB. In the desktop single-drum view, click the filter name above the spectrum to choose a type. Turn left for low-pass, right for high-pass, or center to bypass. The 24 dB slope cuts more steeply.
- Right-click or touch and hold **Drive** for Soft clip, Hard clip, Foldback or Bitcrusher. Bitcrusher reduces bit depth and sample rate together. Try 35% for grit, 65% for lo-fi drums or 100% for a jagged digital texture. Right-click or touch and hold **Reverb** for Room, Hall or Early reflections. Drag either knob to change the amount.
- Use **Solo** in the single-track Sound panel to hear that track alone. Track headers stay active while editing sounds. In standalone, Space starts and stops playback. Beside the track number, **M** mutes and **S** solos the track. Drag across tracks to sweep either control. Shift-click **S** to change the solo group on desktop. On touch, tap **S** to add or remove a track. Mute changes made during solo take effect when solo ends.
- On touch, tap the pencil on a MIDI-only track to open manual drawing. On Sound and Melodic tracks, tap the curve icon and choose **Velocity**. Double-tap **Clear Track** in the track settings to clear it. On desktop, click the pulsing marker once or double-click a velocity edge or split divider to draw. On drum and synth tracks the marker opens Mod with **Vel** selected. The bars pulse as hits play. Drag from the marker for a straight line. The track expands vertically while step timing stays aligned. Drag across hits to set velocity or CC values, then tap outside the enlarged track to restore the previous view. The drawing session is one undo step.
- Scroll over an active step or split hit to adjust velocity, CC value or probability. In Chance, scroll over the cycle strip to adjust length. Hold Command for larger increments. **Settings → Flip scrollwheel direction** is on by default. Turn it off to restore the previous direction for value edits. Smooth scrolling navigates when the grid is zoomed or has more tracks offscreen.
- In the full editor, toggle **Mutes** between **Pads** and **Record**. On iPhone, tap the speaker in the header to toggle **Mute Mode**. Tap the lit speaker in place of Select to exit. Tap a step or drag a rectangle to mute or restore hits. **M** toggles a mute and **S** solos one track. Shift-click **S** to add or remove a track. Solo overrides M until released. Saved track mutes and individual step mutes still apply.
- Drag vertically in either column to extend the range. Drag back to shrink it or press Escape to cancel. Shift-drag **M** to invert each mute. Command-click a column button to reset that column. Each pattern keeps its own temporary changes until you leave Mute Mode.

## Mod

- In **Sound Modules**, the single Sound editor or **Melodic**, arm **Record Mod** and move a dial during playback. Each step you pass while adjusting the dial records its value. A second pass overwrites only the controls you move. The base sound stays intact. Leaving the editor disarms recording. In the rack, use **Select** to select multiple controls. Hold Shift while dragging for fine adjustment.
- When Melodic is on, Note tracks share a **Melodic** mixer row. The first Note track hosts the shared Mod lanes in Grid. Impact and Motion line up with Sample and Tune. Release and Width replace Decay and Pan. Select controls across the synth and drum rows to adjust or record them together.
- Each Sound track has lanes for Sample, Tune, Decay, Filter, Env, Drive, Reverb, Delay, Sync, Pan and Volume. A Mod value lasts one step. Empty steps can change effects without playing a hit. Sample, Tune and Decay apply when a hit starts.
- In Grid, click the curve at the right of the track and choose a parameter. Switch between **Draw** and **Steps** in the editor. **Clear** removes that parameter’s modulation from the current pattern. In the curve menu, **Clear all** removes all Mod values for the track or shared synth. **Clear steps** removes the track’s hits and keeps modulation.
- Tap an existing Mod value to select it without changing its value. Hold **Shift** or **Select** to select several Mod values. Tap **Glide** in the inspector to glide from the previous point into each selected value of that parameter. Right-click a Mod value to toggle its glide directly. A connecting line shows the ramp. Sample, Tune and Decay use the interpolated value at each hit. Sync moves through the available divisions.
- For Classic and Ladder, move Filter off centre, then turn **Env** either way to sweep the cutoff with a separate 150 ms envelope that restarts on each sample hit. Larger amounts add resonance on sample modules. **Sync** sets delay time in beats. Reverb uses a quadratic send curve for finer control at low levels.

## Melodic

With a Note track, use the XY icon in the footer to open Melodic. When the footer button is unavailable, use **Settings → Melodic** on supported builds. Switch it on to play all Note tracks through one 32-voice instrument. Sound tracks keep their drum modules, CC tracks keep sending controllers, and the original MIDI output remains available. The synth level feeds the same master fader and meters as the drums. The Apple MIDI FX builds have no instrument output.

- **Solo** fades the drum rack out while you audition Melodic. Switching Solo off, turning Melodic off, or closing the synth restores the rack. Solo leaves track mutes, MIDI output and saved projects alone.
- **Octave** (±3) and **Semitone** (±12) transpose the instrument, including live notes, without changing outgoing MIDI. **Filter** sweeps from low-pass through neutral to high-pass. **Delay** follows the division chosen in **Sync**. Reverb and delay are stereo and independent of the rack effects. These controls save with the preset.
- **Try a chord** by setting three tracks to Note, choosing C, E and G, and enabling a step in the same column on all three. Applying an All Tracks scale is another way to switch from the starter kit to notes.
- **Play live** with a MIDI controller, even while stopped. Incoming notes 0–16 remain reserved for pattern changes. Standalone MIDI Thru controls external forwarding independently of local sound.
- Drag **Glide** vertically beside **Voice** to set the time from 0 to 500 ms. The first half of the range covers 0 to 80 ms. Project and preset values use the updated timing curve, so older patches with glide may sound different.
- **Amp envelope** uses circles for attack, decay and release. Drag right to lengthen a stage. Move the sustain line vertically to change level, or drag the decay circle diagonally to adjust both. Drag a square or scroll over an attack, decay or release curve to adjust its slope. Hold **Shift** for fine adjustments. Drag the Attack, Decay, Sustain or Release value vertically under the graph to adjust that stage. Each drag is one undo step.
- **Noise Spectrum** shapes four noise-driven resonances at the fundamental and three upper partials. Drag horizontally to change spectral tilt, vertically to scoop or emphasize the mids. The curve displays the spectral shape. Raise Material to hear stronger changes. One drag is one undo step.
- The **C3** waveform previews a 125 ms note with the current patch and effects. It uses a separate synth and produces no audible output.
- **Material** moves from pure (0) through hollow (50) to bright (100). Only the levels change. The overtones stay at 2, 3 and 6 times the played frequency.
- **Impact** turns airy sustain into a focused, ringing hit. It tightens the resonances as it shortens the noise burst.
- **Motion** puts the overtones at the front of the note on the left and swells them in on the right. The center is steady. For a soft mallet, start at Material 33, Impact 82, Motion −72.
- **Record Mod** captures all three dials independently. Try holding Impact around 80 while alternating Motion between negative and positive values.
- Adjust **Attack**, **Decay**, **Sustain** and **Release** with the four dials under the envelope or drag the graph directly. The small squares adjust the slope of each time stage.
- **Filter Res** controls the peak at the filter cutoff independently of Noise Spectrum resonance. Classic and Ladder use low-pass on the left and high-pass on the right with bypass at center. Right-click or hold **Filter** on any module to choose **Bandpass Wide**, **Bandpass Medium**, or **Bandpass Narrow**. The dial sweeps from 62.5 Hz to 16 kHz and stays active at 1 kHz in the center. **Filter Env** sweeps cutoff up or down by as much as five octaves, following each note’s amp envelope independently. At zero, the original shared filter processes the mix.
- **Effects** share the sound modules’ menus. Right-click or touch and hold **Filter** for style and filter resonance, **Drive** for soft clip, hard clip, foldback or bitcrushing, **Reverb** for room, hall or early reflections, and **Delay** for Single, Short, Medium or Long feedback. Click or tap **Sync** to choose the tempo division. Filter resonance is independent of the three timbre dials.
- Use the arrows beside the sound name to cycle through **Local Presets → Factory**. An asterisk marks edits. KSH installs 25 editable sounds once, leaving existing files alone. In the full synth browser, save over the selected sound to update it. Select a factory sound in the load browser and choose **Remove from Factory** to move it to **Local Presets → Removed**. Deleting a file in Finder or Files also removes it from the rotation.
- **Presets** opens from the sound name in landscape or full view. Choose a factory sound or use **Load** and **Save** for your own sounds. Loading a sound turns Melodic on. Use a new name to save a copy. User presets use the `.kshmelodic` extension in the Melodic folder, with their own favorites, folders, author and description. On iPhone in portrait, select a Note track in **Sounds** and tap **Scale** to map Note tracks from the first Note track’s pitch. On Mac, the local folder is `Documents/ofsound/KSH/Melodic`. iCloud appears when available.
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

Link shares tempo and beat phase in standalone. On Mac, open **Settings → Ableton Link**. In iPhone portrait use **Menu → Ableton Link**. For transport control enable **Start/Stop Sync** on each participant and press Play after they connect. Starts line up to the four-beat boundary. Loading a project stops KSH locally without stopping peers.

If Live on this Mac connects but other devices do not, check **System Settings → Privacy & Security → Local Network → KSH**. Local development builds can have separate entries. For stable network permissions across Ninja builds configure `-DKSH_MAC_LINK_SIGN_IDENTITY="Apple Development: …"` with your signing identity. The default signs the completed bundle ad hoc.

- For macOS builds, point `KSH_ABLETON_LINK_SOURCE_DIR` at the Ableton Link C++ SDK checkout with its Asio submodule.
- For iOS builds, point `KSH_LINKKIT_SDK_DIR` at the extracted LinkKit SDK. The app’s provisioning profile needs Apple’s multicast networking entitlement, and peer discovery requires Local Network access.

## Development and releases

KSH uses JUCE 8, C++23, CMake, and Catch2. The sequencer engine lives in `source/engine/` and the native editor in `source/ui/`. The audio thread reads immutable playback snapshots and evaluates steps in real time. See [Playback](docs/native-playback.md) and [UI synchronization](docs/ui-sync.md).

GitHub Actions runs build and validation jobs for macOS and iOS. See [TestFlight](docs/testflight.md) for signed builds and archive verification.
