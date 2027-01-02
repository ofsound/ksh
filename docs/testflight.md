# KSH TestFlight and App Store

| Target | CMake preset | Delivered product |
| --- | --- | --- |
| `ios` | `ios-xcode` | iPhone and iPad app with both AUv3 extensions, as an `.ipa` |
| `macos` | `macos-testflight` | Sandboxed macOS 12+ app with both AUv3 extensions for Apple silicon and Intel, as a `.pkg` |

Both apps use the KSH record for `com.ofsound.ksh` in App Store Connect.
Both apps embed the following Audio Units. Xcode needs signing profiles for the app and both extensions.

| Name | Host slot | Type and subtype | Extension ID |
| --- | --- | --- | --- |
| KSH MIDI | MIDI FX | `aumi Ksh1` | `com.ofsound.ksh.kshAUv3` |
| KSH | Instrument with audio output | `aumu Ksh2` | `com.ofsound.ksh.instrumentAUv3` |

The regular Mac build also produces both AUv2 components. Ninja builds AUv2 only among the Apple plug-in formats. Use Xcode to embed AUv3 in KSH.app. Install the app on iPad for both AUv3 versions.

## One-time setup

1. Use a Mac with Xcode signed in to your paid Apple Developer team. Set `KSH_APPLE_TEAM_ID` to that team's 10-character ID. Xcode handles signing and provisioning for the app and both extensions.
2. Use Ruby 3.2 or newer and Bundler. Run `bundle install` in the release checkout to install the pinned Fastlane version.
3. For archiving and uploading, use an [App Store Connect team API key](https://developer.apple.com/documentation/appstoreconnectapi/creating-api-keys-for-app-store-connect-api) with Developer access or higher. Keep the `.p8` file outside the checkout and set these shell variables.

```sh
export KSH_APPLE_TEAM_ID='YOUR_TEAM_ID'
export APP_STORE_CONNECT_API_KEY_KEY_ID='YOUR_KEY_ID'
export APP_STORE_CONNECT_API_KEY_ISSUER_ID='YOUR_ISSUER_ID'
export APP_STORE_CONNECT_API_KEY_KEY_FILEPATH="$HOME/path/to/AuthKey_KEY_ID.p8"
```

## Build once and upload

Use a clean checkout of the CI-validated source with its submodules initialized.
The root `VERSION` file sets the shared release version for the iOS app and AUv3, the macOS app, and the desktop plug-ins. Update and commit it when starting a new release. Keep the same `VERSION` when uploading another beta for that release.

Apple's ITMS-90725 notice for KSH 0.2.0 (8) says iOS uploads require Xcode 27 and the iOS 27 SDK or later starting in April 2027. The iOS and iPhone archive validation jobs use GitHub's `xcode-27` runner and check the SDK recorded in both the app and AUv3. For a signed iOS 27 SDK build, run Fastlane on a release Mac with Xcode 27 or later selected, or point `DEVELOPER_DIR` to that installation's `Contents/Developer`. Set `KSH_MIN_IOS_SDK_MAJOR=27` to apply the same SDK check to the signed archive. The iOS deployment target is 15.0. [Xcode 27 requires macOS Tahoe 26.6 or later](https://developer.apple.com/documentation/xcode-release-notes/xcode-27-release-notes).

```sh
bundle exec fastlane archive
```

Fastlane reads the build history across iOS and macOS in App Store Connect, reserves the next integer above that history and any local reservations, and archives both platforms from the same checkout with that number. For example, a release can go from `0.1.0 (3)` to `0.1.0 (4)` without editing `VERSION`. A failed archive can leave a gap in the counter. Use one release checkout for allocation and upload older builds first if you have more than one pair waiting. To archive a single platform with a fresh number, pass `target:ios` or `target:macos`.

Fastlane prints the signed package paths under `Builds/apple-release/` with the version, build number, and source commit. Use the printed paths to upload the packages.

```sh
bundle exec fastlane upload target:ios package:/path/to/KSH.ipa
bundle exec fastlane upload target:macos package:/path/to/KSH.pkg
```

Keep the original `KSH.xcarchive` in `Builds/apple-release/ios/` for each submitted build. Fastlane checks that the app and AUv3 each have a matching dSYM before export. For a review crash, request the complete Apple `.ips` report in the review thread and match its binary UUID to the archived symbols with `xcrun dwarfdump --uuid`.

The iOS archive includes Ableton Link if it finds the SDK at `_deps/linkkit`. Set `KSH_LINKKIT_SDK_DIR` to use a different SDK path or set it to an empty string to build without Link. After Apple assigns Multicast Networking to the team, enable it under **Additional Capabilities** for the standalone App ID `com.ofsound.ksh` in [Certificates, Identifiers & Profiles](https://developer.apple.com/account/resources/identifiers/list). Refresh the development and App Store provisioning profiles for that App ID. Fastlane uses automatic signing and checks the signed standalone for the multicast entitlement when Link is enabled. The AUv3 uses host transport and MIDI routing.

Fastlane iOS archives require App Group `group.com.ofsound.ksh` on the app and both extensions, even in local-only archives. The signed bundle check verifies all three. Fastlane enables iCloud by default. Provision the app and both AUv3 targets for iCloud Documents with `iCloud.com.ofsound.ksh`. Set `KSH_IOS_ICLOUD_ENABLED=OFF` only for a deliberately local-only archive. Set `KSH_ABLETON_LINK_SOURCE_DIR` for macOS Link before archiving. Use the required provisioning capabilities and review the signed archive's privacy report when including an optional SDK.

The iOS app (including LinkKit) and the standard Mac App Store app declare `ITSAppUsesNonExemptEncryption=false`. Fastlane verifies the declaration in the iOS archive. Reassess it when changing SDKs or encryption use. Mac builds with optional Ableton Link still require a separate review.

## Test and submit

1. After Apple processes each upload, add the build to your internal TestFlight group. On iOS, test the standalone on iPhone and iPad and load the AUv3 in a host. On the Mac, test MIDI routing and project open and save in the sandboxed standalone.
2. In the App Store Connect version for each platform, select the tested build and complete the required metadata. Use **Add for Review**, then **Submit for Review**. Choose manual release if you want to choose when the approved version goes live.

Xcode Organizer is the window for Xcode's manual archive and distribution flow. **TestFlight Internal Only** in Organizer, or via `packaging/TestFlightInternalExportOptions.plist`, is useful for internal-only builds. Those builds are ineligible for App Review. The Fastlane export above allows the same tested build to be submitted.
