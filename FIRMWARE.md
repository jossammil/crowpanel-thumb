# CrowPanel Thumb 0.3.3

This firmware targets the **Elecrow 1.46-inch CrowPanel V1.1 (DHR55146D)** from this project. The Mac companion supports macOS 13 or later. The included app bundle is built for Apple silicon. The companion source can also be built natively on an Intel Mac.

## Back up and flash

1. Use the stock four-wire **USB data** cable and connect directly to the Mac. Hold the board’s physical **BOOT** button, pulse **RESET**, then release **BOOT** to enter the ESP32-S3 ROM loader. Find the `/dev/cu.usbmodem…` device that appears for this board. Keep the original 16 MB flash backup somewhere safe.
2. Quit the Mac companion so it releases the serial port. Unzip `CrowPanelThumb-0.3.3.zip` from the GitHub release (or build it with `firmware/build.sh`), then run the commands below with Espressif `esptool` 5.x. If the port changes after backup, re-enter the ROM loader and use the new port name. Check that the backup is exactly 16,777,216 bytes before writing anything.

```sh
crowpanel_port=/dev/cu.usbmodemYOUR_PORT
esptool --chip esp32s3 --port "$crowpanel_port" --no-stub --after no-reset read-flash 0x0 0x1000000 crowpanel-v11-factory.bin
stat -f %z crowpanel-v11-factory.bin
esptool --chip esp32s3 --port "$crowpanel_port" --no-stub --after no-reset verify-flash 0x0 crowpanel-v11-factory.bin
shasum -a 256 -c SHA256SUMS.txt
esptool --chip esp32s3 --port "$crowpanel_port" --no-stub --after watchdog-reset write-flash --no-compress @flash_args
```

The ROM loader (`--no-stub`) completed the full 16 MB backup on the V1.1 test board. The faster esptool stub stopped partway through the read. If the panel remains in the loader after flashing, release BOOT and tap RESET or unplug and reconnect the USB cable. If you paired an earlier firmware over Bluetooth, forget **CrowPanel Thumb** on that host (Mac, Quest, phone or car) and pair again: 0.3.0 widens the keyboard report so it can carry media keys. You only need USB for the first install of 0.3.0 or later. Later versions install over Wi-Fi (see below). For factory recovery, use the physical BOOT and RESET buttons and restore your own full backup at offset zero.

```sh
esptool --chip esp32s3 --port "$crowpanel_port" --no-stub --after no-reset write-flash --no-compress 0x0 crowpanel-v11-factory.bin
esptool --chip esp32s3 --port "$crowpanel_port" --no-stub --after watchdog-reset verify-flash 0x0 crowpanel-v11-factory.bin
```

## Trackpad and modes

| Input | Mac trackpad action |
| --- | --- |
| Slide one thumb | Move the pointer |
| Single tap | Left click after a short double-tap detection window |
| Two stationary taps | Double-click |
| Tap, then touch again and start sliding | Drag while the second touch stays down |
| Tap, then touch again and hold still for 0.4 s | **Drag lock**: the button stays down after you lift, so you can reposition and keep dragging. Tap once to release. It also releases after 10 s without a touch |
| Hold one finger still for 0.6 s | **Right click** (set the delay or turn it off with *Hold for right click*). Not while the knob is held |
| Slide around the outer ring of the screen | **Fast scroll**. Clockwise scrolls down; follows *Scroll speed* and *Reverse scroll*. Slides that head inward still move the pointer |
| Hold the knob down while sliding | **Fine pointer** at *Fine pointer speed* (30% by default). The knob press is ignored when you release it |
| Turn the knob | Scroll. Faster rotation increases the step size |
| Short knob press | Switch between scroll and AeroSpace if the companion can reach it. The Mac knob press can also be set to play/pause or off |
| Hold the knob for 0.7 s without turning it or sliding | Open the mode picker, including from a dark screen. Your thumb can rest on the glass |

Use the knob to navigate menus and press to accept. **Set North** takes a tap near the physical rim in your desired up direction. Pointer orientation follows that angle, and menu orientation snaps to the nearest quarter turn. **Settings** includes brightness, pointer gain, scroll direction and speed, rim scrolling, right-click delay, fine pointer speed, Quest command style, Honda key style and individual Honda actions. The same settings can be changed from the Mac menu-bar helper or from Safari on an iPhone or iPad (see **Web settings**). The panel preserves them across power cycles.

**Stilts**, the dial's harvestman, idles on the Mac trackpad screen, dances while YouTube Music plays, waves when a quota alert arrives, looks worried while any quota is at 20% or below, and dozes after three minutes without a touch.

**Dark Trackpad** keeps touch and USB/Bluetooth mouse active while the display and light ring are off. A fresh quota alert can appear after returning to the lit profile. Hold the knob to get back to the menu. The panel has separate Bluetooth bonds for Mac, Quest, Phone, and Honda. Select the desired profile, then open the menu again and choose **Pair active profile** to open its 60-second pairing window. For the Mac, USB takes precedence whenever it enumerates as a data connection.

## Wi-Fi, updates and Web settings

Wi-Fi stays off except while one of these menu pages is open, and Bluetooth keeps working during them.

1. **Wi-Fi setup.** The dial shows a network name such as `CrowPanel-1A2B` and an eight-digit password. Join it from an iPhone or iPad, open `http://192.168.4.1` in Safari, and enter up to two networks, for example home Wi-Fi and your phone's Personal Hotspot. Save. The same page lists every setting. Press the knob to close. The Mac helper's **Set Wi-Fi for updates…** adds or updates a network with a plain-ASCII name; when both slots are full, it replaces network 2.

   When it needs the internet, the dial scans and joins whichever saved network it can see, strongest first. An iPhone hotspot may stop advertising while nothing is connected, so keep the iPhone on **Settings › Personal Hotspot** while the dial connects.
2. **Check for update.** The dial joins your Wi-Fi and reads the latest release of [jossammil/crowpanel-thumb](https://github.com/jossammil/crowpanel-thumb/releases). If a newer version is signed with the project key, it asks before installing: press to install, turn to skip. The image is downloaded into the spare app slot, checked against the signed SHA-256, and only then activated. A new version stays on probation for its first 30 seconds. If it resets before then, the bootloader returns to the previous version.
3. **Web settings.** The dial joins your Wi-Fi and shows an address and an eight-digit code. Open the address in Safari and enter the code to change controls. Five wrong codes close the page until you reopen it on the dial.

### Releasing from an iPad or iPhone

Change the source (for example with Claude Code on the web or iOS), bump `firmwareVersion` in `firmware/CrowPanelThumb/PanelState.h`, and push a matching tag such as `v0.3.1`. The **Firmware release** workflow runs the host tests, builds with Arduino ESP32 3.3.12, signs `manifest.txt` with the `OTA_SIGNING_KEY` repository secret, and publishes the release. Then choose **Check for update** on the dial.

The private signing key also lives outside the repository at `~/.crowpanel/ota-signing-key.pem` on the Mac that created it. Back it up. Without it, new releases can't be signed for dials running this firmware, and the fix is a USB flash with a new public key in `OtaKey.h`.

## Mac companion

1. Unzip `companion/CrowPanel Thumb Mac.zip`. Put **CrowPanel Thumb.app** in your user Applications folder before enabling the browser or CLI integrations so its path stays stable. Open the app and look for **Thumb** in the menu bar. The ad-hoc-signed build may need to be opened from Finder on first launch.
2. Connect the panel by USB. The helper tries to identify the matching serial device automatically. If the display says Mac and the menu reports it offline, use **Select USB port** and select only the matching CrowPanel port exposed by the composite firmware.
3. To use Bluetooth, select the Mac profile, open **Pair active profile** on the panel, and pair **CrowPanel Thumb** in macOS Bluetooth settings. Enable **Use Bluetooth when unplugged** in the helper and allow Bluetooth access when macOS asks. The mouse works independently of the helper. The helper needs its connection for settings, quota updates, and AeroSpace.
4. Open AeroSpace using your normal setup. With the panel in Mac mode and the helper connected, press the knob once and turn it to go to the next or previous populated workspace on the focused display. Press again to resume scrolling. The helper uses the installed AeroSpace CLI. [AeroSpace commands](https://nikitabobko.github.io/AeroSpace/commands)

### Quota sources

**Codex** uses the installed local `codex app-server` and your existing ChatGPT sign-in. The helper refreshes quota windows about every three minutes while running. Use **Refresh Codex now** for an immediate read or turn off **Read Codex quotas** to stop polling. [Codex app-server](https://developers.openai.com/codex/app-server/)

**Claude Code** uses the documented five-hour, weekly, and spend-limit fields supplied by its status line, when available. Add a `statusLine` entry to `~/.claude/settings.json` alongside your existing settings. When Claude has responded at least once in a session, open **Usage quotas** on the panel. [Claude Code status-line setup](https://code.claude.com/docs/en/statusline)

```json
{
  "statusLine": {
    "type": "command",
    "command": "\"$HOME/Applications/CrowPanel Thumb.app/Contents/MacOS/CrowPanelCompanion\" claude-hook"
  }
}
```

**Antigravity** uses `agy`’s documented quota map. Add the following to `~/.gemini/antigravity-cli/settings.json` and run `/usage` in the CLI to refresh your model quotas. The panel reflects readings supplied by that CLI session. [Antigravity status-line setup](https://antigravity.google/docs/cli/statusline/) · [Antigravity `/usage`](https://antigravity.google/docs/cli/commands/usage/)

```json
{
  "statusLine": {
    "type": "command",
    "stack_with_default": true,
    "command": "\"$HOME/Applications/CrowPanel Thumb.app/Contents/MacOS/CrowPanelCompanion\" antigravity-hook"
  }
}
```

If either CLI already has a custom status-line command, keep it and chain the matching CrowPanel hook from that command using the same stdin. The hooks save only the provider’s normalized quota fields. Readings past their reset time become unavailable. Readings 15 minutes or older show their age. A fresh reading at 20% remaining or below triggers one mascot alert per quota window and reset. The helper keeps quota summaries and a playback flag in its per-user Application Support folder.

### YouTube Music

1. In the Mac companion choose **Register YouTube Music with Chrome**. It registers this app as a native messaging host for the included extension.
2. Open `chrome://extensions`, turn on Developer mode, choose **Load unpacked**, and select `companion/chrome` or the unpacked **CrowPanel Thumb Chrome** folder. Reload `music.youtube.com`.
3. Select the lit Mac trackpad profile and play or pause a track. Stilts uses a dance loop when music is playing and goes back to idle after a pause, tab closure, or stale signal. The extension sends a playback flag only. It has access to the YouTube Music site. [Chrome native messaging](https://developer.chrome.com/docs/extensions/develop/concepts/native-messaging)

If you move the app, register it again. To uninstall the Chrome connection, remove the extension and `~/Library/Application Support/Google/Chrome/NativeMessagingHosts/com.crowpanel.thumb.json`. To disconnect a quota hook, remove its `statusLine` entry or restore the previous command.

## Quest, phone and Honda qualification

**Quest Browser / YouTube.** Select **Quest media**, open **Pair active profile**, and pair the panel in the Quest Bluetooth settings. Focus a YouTube video and test knob press and turn. First use the default media commands. If seek or play/pause is ignored, enable **Quest YouTube keys** under **Settings** and retest with the video player focused. In that mode the knob sends `K` for play/pause, `J` for back, and `L` for forward. Test reconnect before counting on the profile. [Meta Bluetooth support](https://www.meta.com/help/quest/172903867975450/) · [YouTube shortcuts](https://support.google.com/youtube/answer/7631406)

**Phone media (iPhone, CarPlay).** Select **Phone media**, open **Pair active profile**, and pair **CrowPanel Thumb** in the iPhone's Bluetooth settings. Press for play/pause, turn for volume, and hold the knob while turning to skip tracks. These are standard media keys, so they control whatever the phone is playing, including audio routed to the car through CarPlay. While the dial is connected, iOS treats it as a hardware keyboard and may hide the on-screen keyboard; tap the keyboard icon at the bottom right of the screen to bring it back, or switch the dial to another profile.

**2026 Honda Passport / Google built-in.** With the vehicle parked, select **Test Honda parked** on the panel. The screen reads **HONDA TEST** and a 60-second pairing window opens. Pair through Honda’s standard Bluetooth menu. Once connected, the test screen shows which key styles the car accepts (consumer, keyboard or both) and which style the dial is sending. In a music app running on the car itself (not CarPlay), test knob press for play/pause, rotation for volume, and press-and-turn for tracks. If nothing responds, or the car accepts only keyboard keys, set **Honda key style** to *Keyboard* in **Settings** and repeat; the car stays paired. That style sends the keyboard-page media keys that Android-based head units map from Bluetooth keyboards. Keys in a style the car does not accept are dropped rather than queued. Mark each working action individually in **Settings** when the test is over. Normal **Honda media** opens only when an action has been marked and runs with the screen dark. If the Honda cannot pair or accepts no action in either style, leave the settings off and use **Phone media** with CarPlay instead. A phone hotspot can provide internet access. [Honda connectivity specs](https://www.hondainfocenter.com/2026/Passport/Feature-Guide/Interior-Features/Passport-Audio-and-Connectivity-Specs/)

## Build and verify

- Firmware builds with Arduino ESP32 **3.3.12**, USB-OTG (TinyUSB), OPI PSRAM, 16 MB flash, and the 3 MB application partition. USB CDC on boot is disabled in the board menu because the sketch creates its own CDC port. `firmware/build.sh` builds the flash ZIP and fetches the pinned Elecrow LovyanGFX dependency. Set `CROWPANEL_DISPLAY_LIBRARY` to the path of that same library to build offline. [Elecrow source at the pinned revision](https://github.com/Elecrow-RD/CrowPanel-1.46inch-HMI-ESP32-Rotary-Display/tree/15e82932c6cdde86bcf4f4de24794c906158b353)
- Build the Mac app with `companion/build.sh`. The project includes local gesture, update-manifest, quota parsing and framing, and Chrome messaging tests. Run the firmware host tests with `g++ -std=c++17 -I firmware/CrowPanelThumb firmware/tests/pointer.cpp` (and `manifest.cpp`). The physical acceptance checks are a factory backup and flash, touch and drag over both transports, North and brightness after reboot, Bluetooth target handoff, and the media tests above. Compare live quota values against the corresponding provider UI when you first enable each source.

The local gesture, quota parser, and Chrome messaging tests passed. The local Codex app-server returned two live quota windows. A full factory backup matched the V1.1 board’s flash digest. Version 0.2.1 fixes a reboot loop during Bluetooth initialization and a timing issue that could drop the companion connection. On the V1.1 board, USB pointer, tap, and knob scroll worked after the startup fix. The full 0.2.1 build enumerated as a USB mouse and passed 35 companion heartbeat and settings round trips. The Mac helper’s USB transport automatically found the board and read all 13 settings. A temporary North angle and brightness setting both survived a physical reset. USB reconnected and both original settings were restored and read back. Quest and native Honda media remain unqualified.

Version 0.2.2 leaves the LCD awake at startup, waits for the requested screen mode before drawing, and allows 120 ms for LCD sleep and wake transitions. The board verified the installed image. The Trackpad screen returned after flashing and after a normal reset, and macOS reconnected to both the USB mouse and the companion serial interface.

Version 0.3.3 follows each GitHub redirect with a new connection and retries a failed hop once. 0.3.2 could report "Could not reach GitHub" when it reconnected to the second host. When a check still fails, the dial names the host and the DNS, TLS or HTTP error, and shows the largest free block of internal RAM, which TLS needs.

Version 0.3.2 fixes **Check for update**, which reported "No release found" on 0.3.0 and 0.3.1: GitHub serves release files from a second host, and the HTTP client reused its github.com connection for it. Dials on those versions need one USB install of 0.3.3. Update failures now show the HTTP status or network error.

Version 0.3.1 opens the mode picker on a plain knob hold even with a thumb on the glass (the knob-held fine pointer suppresses hold gestures), remembers two Wi-Fi networks, shows which key styles a car accepts during the Honda test, and stops an unaccepted key style from blocking later media keys.

Version 0.3.0 adds drag lock, long-press right click, rim scrolling, the knob-held fine pointer, a Phone media profile, a keyboard-key style for the Honda, Wi-Fi setup with Web settings, signed Wi-Fi updates with automatic rollback, and the Stilts mascot. Host gesture, manifest, quota and Chrome tests pass. Hardware checks for 0.3.0 are listed in the release notes as they are completed.
