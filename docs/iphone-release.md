# iPhone release

KSH has a dedicated compact native editor optimized for the iPhone 14 Pro Max in landscape. The reference screen is 932 × 430 points, with an 814 × 409 point content area after landscape safe-area insets. The interface uses the existing engine, controller, undo history, host parameters and strict v:1 project format.

## Standalone portrait

Rotate an iPhone upright to work on one track at a time. Rotation keeps the current project, transport, Capture session and undo history. The landscape editor and portrait editor share one controller. The factory template starts with eight percussion tracks in portrait and six in landscape. A local template saved with **Save As → Save as default** takes precedence in both orientations. AUv3 continues to use its host layout.

- **Grid** shows 16 steps in reading order. Tap a step to toggle it, drag vertically for velocity or CC value, or hold to inspect it. Tap **Select** or hold a step, then tap other steps to edit them together. Drag inspector values vertically or tap cycle beats. The strip on each step shows its cycle. Tap **Done** to leave selection.
- Swipe the pattern strip or track strip horizontally to see more choices. Swipe the grid or tap the range below it to change pages on long patterns. Tap the miniature or **Overview** to edit several tracks together. Tap a track name to return to focus.
- **Pads** triggers sounds on touch-down. Fixed velocity is 100. Tap **Capture**, play, then finish on the next downbeat.
- **Sounds** edits the selected drum module or shared melodic sound. **Test** auditions a drum. Drag **Glide** vertically to adjust its time in milliseconds on the synth. Kit buttons change multiple sound tracks together. Use Undo to restore the previous kit.
- **Song** appends the selected pattern. Select a block to move it, change its length or remove it. The song switch controls arrangement playback.
- Tap the gear for projects, recording quantize, grid length, grid division, swing and step values.

### Device checks before release

With rotation lock off, cold-launch upright and sideways on an SE and a Max. Rotate while playing a 64-step pattern, during a pad take, with a project browser open and during a velocity drag. Confirm that an unfinished drag cancels, completed edits still undo, and playback position advances. Save and reload a project containing landscape-only edits. Check safe areas, multi-touch and the iOS keyboard. Run the native regression cases with `./Builds/Tests "[portrait]"`.

## Landscape editing

- The grid starts with eight tracks and 16 steps. In **Settings**, use **Tracks** to set the track count (4–16) and **Zoom** to choose how many tracks fit on screen. Showing fewer tracks makes them taller. Drag the vertical scrollbar to reach the remaining tracks; mouse/trackpad wheel scrolling also works. The step headings and inspector stay fixed while scrolling. This device preference is remembered on iPhone and does not change the musical project, desktop or iPad layout.
- Tap to toggle cells, drag across a track to paint, and drag vertically to edit velocity or probability. Hold a cell to select it, or latch Select and tap/drag a selection. Done clears the selection and returns to drawing. Done and Copy appear when selection is active; Copy enables duplication while moving selected cells without a hardware modifier key. Record is directly accessible in the editing toolbar.
- The single-line inspector places labels beside values and adjusts selected enabled cells together: relative velocity, relative chance, timing nudge, roll, cycle length and eight cycle beats. The compact cycle length has its own numeric control instead of the desktop's narrow drag handle.
- Patterns of 17–32 steps use explicit 1–16 and 17–32 pages. Playback continues across both pages; page changes are manual so the grid does not move underneath a finger.
- The numbered pad to the left of each channel name plays that track immediately on touch-down at velocity 100, using the same lock-free MIDI/recording path as ASDFGHJK. Each track can be played independently; holding, dragging or releasing a pad does not repeat the hit. Pads work with transport stopped; recording requires Record to be armed and transport running, and writes into the armed pattern with the current quantization/offset and recording undo. Pads follow their channel when tracks are reversed and hide when that channel is removed. The shared desktop/iPad layout has the same pads. Track names focus the shared channel tools; the numbered pads audition.
- Tap a channel name to audition, power to mute, or its `...` button for note, name, loop start/length, direction, ping-pong, solo, clear and reset.
- **Pads** opens eight large performance pads in two lines below a read-only preview of the current pattern. The preview shows all steps, the playhead and activity while the pads are open. Tap **Pads** again to return to grid editing. You can play the pads with recording off.
- Pattern 1/2/etc. replaces the grid and inspector with an eight-by-two pattern bank, leaving the toolbar accessible. Each slot shows its note count or Empty, and the current pattern has a colored marker. A pattern tap always selects, regardless of cell-selection mode. Duplicate Pn explicitly starts a copy: choose a destination and confirm Copy to Pn. Cancel copy returns to navigation; the close button, the toolbar Pattern button or Escape dismisses without copying. Mute patterns is a separate labeled action. Replacing the document or resizing dismisses a pending copy.
- Settings opens Project, Pattern, Feel, Generate, View and Help pages and remembers the last tab. These pages replace the grid and selection inspector, leaving transport and undo/redo accessible. Channel settings opens contextually from a track and has no unrelated tabs. Generate scrolls to its output preview; View groups channel colors, graphical values, track order, accent and hardware-keyboard preferences. Done returns to the grid. Pattern settings separates grid length/division, recording/quantization and shift/clear actions. Timing options opens recording strength/offset choices without requiring a secondary click. Clearing a pattern requires a second, explicitly labeled confirmation; changing the pattern or document cancels that confirmation.
- The project browser handles Open, first Save, and Save As inside KSH. Use **New Folder** to create a folder at the current location and **Favorites** to find starred projects. Save As collects the project name, author, and description before writing the file. **Files / iCloud** opens projects from other document providers.
- The standalone defaults to `KSH Output`. Choose that MIDI source in a receiving app on the same device. For Network MIDI, USB or another destination, use **Settings → View → MIDI Output** on iPhone, or **MIDI Out** in the full layout's footer on iPad/desktop. Select **Network Session** on iOS to opt in to Network MIDI and connect from the Mac's Audio MIDI Setup. Opening the menu alone leaves Network MIDI off. While the route is selected, a session KSH starts accepts connections from peers on the local network. Choose **KSH Output** or another destination to leave the session. The Mac's receiving app listens to its Network Session. Output selection is saved with standalone device settings. KSH excludes its own output from input discovery and forwarding to prevent a MIDI feedback loop. External controller inputs remain available. AUv3 uses its host's transport and MIDI routing.

Compact geometry is independent of saved desktop UI/pattern zoom. On iOS, landscape viewports up to 1100 × 500 points and iPad AUv3 panes narrower than 700 points use the compact layout. Smaller windows scale down from the 814 × 390 minimum compact design area. The iPad standalone requests full-screen compatibility. Both standalone and AUv3 fit their content inside their view's safe area.

Resize, page changes, auxiliary panel switches and focus loss cancel active editing gestures through the existing conflict-aware controller. External recording and document replacement retain the existing conflict rules.

## Project storage and optional iCloud

Personal Team builds default to private storage in each sandbox. The standalone
uses Documents/KSH, visible in Files. Each AUv3 identifies its own private folder.
Use Share to export a project from an extension in these builds.

TestFlight enables the shared local library for the standalone, KSH and KSH MIDI.
Register `group.com.ofsound.ksh` and enable App Groups on all three App IDs and
profiles. For development, `KSH_IOS_APP_GROUP_ENABLED` follows
`KSH_IOS_ICLOUD_ENABLED` unless explicitly set. Set the group option to ON
to test shared local storage without iCloud. The shared folder lives inside
the App Group. Use Share or iCloud Drive to access new files outside KSH.

On upgrade, launch each extension once in its host as well as the standalone.
Each imports its own private projects, melodic presets, colors and scales once.
Originals stay in place. Matching copies merge and different files with the same
name get an Imported suffix. Old private save destinations are detached, so use
Save As or reopen the imported project. Existing iCloud files stay in place.

To restore the shared library later, configure the relevant preset with
`-DKSH_IOS_ICLOUD_ENABLED=ON` and use a paid Apple Developer Program team.
With that option enabled, the iPhone and iPad app, including AUv3, use the fixed document container
`iCloud.com.ofsound.ksh`. It creates `Projects`, `Melodic`, `Scales` and `Colors` in the **KSH Library** folder
in iCloud Drive. Open and first Save / Save As start in `Projects` for new projects. Use **Local Projects**
and **iCloud Drive** to switch between locations. Devices signed into the same Apple
account with iCloud Drive enabled see the same library. The iPhone-only preset
uses this same container; it does not create a separate phone library.

Scale **Save As** offers **On This Device** and **iCloud Drive** when the cloud
folder is available. The scale **Open** menu shows both locations and includes
local presets from the previous folder. In the project browser, use the parent
breadcrumb to find projects saved before the `Projects` folder was introduced.

When iCloud is unavailable, KSH uses the local `KSH/Projects` and `KSH/Scales`
folders. When iCloud becomes available, open a local project and choose
**Save As → iCloud Drive** to copy it into the shared library.

On Mac, choose **Save As → iCloud Drive** and select the destination folder.
Choose **KSH Library → Projects** in iCloud Drive to use the same project files as an iPhone or iPad
with the shared library enabled. The display name changed from KSH to KSH Library without moving any files.
A manually created iCloud Drive/KSH folder is separate. On Mac, Finder’s Go to Folder
can open `~/Library/Mobile Documents/iCloud~com~ofsound~ksh/Documents/` directly.

Cloud discovery uses a metadata query so the library includes files that have
not downloaded yet. Downloads, coordinated reads and coordinated atomic writes
run on a background queue. Save compares the last opened/saved content digest
and checks unresolved file versions before replacing a file. If another device
changed it, Save refuses to overwrite it: use Save As to preserve your edits,
then reopen the original. This is file synchronization, not simultaneous editing.
Downloaded files remain usable offline, subject to iOS's file availability.

**Share** exports a self-contained `.kshproject` copy using the native share
sheet (AirDrop, Messages, Save to Files, etc.). It does not change the current
save destination. Save received copies in Files and open them with KSH’s Load action. AUv3 host-session state remains independent of exported files.
File access bookmarks and the last saved content digest live only in standalone
app preferences; they never enter project files or AUv3 host state. Replacing the
project cancels outstanding file dialogs. Edits made during an asynchronous save
remain marked as unsaved.

For iCloud, register `iCloud.com.ofsound.ksh` and enable iCloud Documents
for the app and both extensions. CMake combines the fixed iCloud entitlements
with the local group and preserves the standalone Link capability.

### Signed device release checks

- On iPhone and iPad, start with different same-name files in the private
  libraries. Upgrade, launch all three products, verify both copies and reopen
  to check for duplicates. Repeat offline with iCloud disabled.
- Save locally from each AUv3 and open from the app and the other AUv3.
  Edit one project in two instances and verify the second save offers Save As.
  Check iCloud on another device, including offline edits and reconnection.
- Play with wired headphones and Bluetooth. Disconnect each and check local
  playback stops, external notes release and Link peers keep running. Reconnect
  and check manual Play. Test a phone call, a media services reset and resuming
  from lock. Check idle background audio closes and active playback continues.
- Force-terminate after an unsaved edit has been checkpointed, then reopen.
  Verify the recovered copy is dirty and the original is unchanged.

## Build

The iOS app and AUv3 use the opaque, full-bleed `packaging/icon-ios.png`; the padded desktop icon remains separate. Its vector source is `packaging/icon-ios.svg`; regenerate the PNG with `rsvg-convert packaging/icon-ios.svg -o packaging/icon-ios.png`.

The normal `ios-xcode` preset builds a universal iPhone/iPad app; standalone iPhone supports portrait and both landscape orientations, and iPad orientations remain unchanged. The separate release preset limits the product to the iPhone device family:

```sh
cmake --preset ios-iphone-release
cmake --build --preset ios-iphone-release -- CODE_SIGNING_ALLOWED=NO
```

This produces an **unsigned** optimized arm64 app with its AUv3 extension embedded:

`Builds-iPhone/KSH_artefacts/Release/Standalone/KSH.app`

Open `Builds-iPhone/KSH.xcodeproj` in Xcode, select KSH_Standalone and choose a signing team for both the app and AUv3 extension to install on a physical phone or archive for TestFlight. Simulator artifacts are separate from device artifacts and cannot be installed on a phone. No App Store/TestFlight submission is performed by the build.

For a simulator build, use the same scheme with configuration Debug, SDK iphonesimulator and an installed iPhone simulator destination. Run simulator and device Xcode builds sequentially because CMake's project uses one build database.

## Verification

`NativeIphoneTests.cpp` covers eight-channel geometry, inspector/control containment, auxiliary pages, pattern selection independent of cell-selection mode, explicit pattern duplication/cancel/undo, document replacement during copying, page-two cell addressing, toolbar non-overlap at the minimum standalone size, remembered settings, clear confirmation, resize cancellation and inspector gesture recovery. Set `KSH_NATIVE_CAPTURE_DIR` while running `./Builds/Tests '[iphone]'` to capture the native layout and auxiliary pages at 2× resolution.

Verified on 2026-10-17:

- Desktop Debug build completed and installed the local plugin formats without compiler warnings.
- Full suite: 177 test cases passed; the final focused iPhone run passed all four test cases (including copy, paging, inspector recovery and screenshots).
- iPhone Release device app and embedded AUv3 built successfully as arm64 with signing disabled. The app plist contains device family 1 and only landscape-left/landscape-right orientations.
- iPhone 14 Pro Max simulator on iOS 17.5: launched in landscape, visually checked safe-area placement and eight-track/inspector visibility, tapped four steps, selected a cell, opened/closed Controls and extended its cycle via the inspector's beat buttons.
- Physical-device MIDI delivery, AUv3 hosting in an iPhone DAW, device signing and TestFlight distribution remain unverified.

Reference captures: [editor](iphone-reference/editor.png), [channel settings](iphone-reference/channel.png), [generation controls](iphone-reference/generate.png). These are native component renders at the reference safe-area size, with a populated test pattern. Test outputs are retained in `iphone-reference/`.

### iCloud integration verification (2026-10-21)

- Desktop Debug build and installed AU/VST3/CLAP passed without compiler warnings;
  full suite passed 245 test cases (325,870 assertions), including rejected
  downloaded projects retaining the current document and save association.
- Universal iPhone/iPad simulator Debug and arm64 device Release builds include
  the AUv3 extension. Generated app/extension plists expose the same named KSH
  container; both Xcode targets use the fixed iCloud entitlements file.
- iPhone 14 Pro Max / iOS 17.5 simulator: first Save opened the local KSH fallback
  folder, wrote a valid strict v:1 project (2,174 bytes), and Share opened the
  native sheet with that project. An external edit to the disposable saved file
  caused Save to display the conflict message and preserved the external content.
- Real iCloud account synchronization, offline reconnection and cross-device
  conflict propagation still require signed iPhone/iPad devices.
