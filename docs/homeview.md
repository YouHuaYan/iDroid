<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# HomeView on Android (experimental)

This targets the tabletop HomeView, **HomeAccessory17,1 (J490AP), 27.3
build 24V669**. The system identifies itself as Apple TVOS but runs BreadBoard
on a square touch display. The wall model and HomePod are outside this port.

## One-time import

Use a Mac with Xcode, Go, Python 3 and adb, and a debuggable iDroid APK built
from this revision with the Watch Metal client and GPU host. Follow the
[GPU and Android requirements](tvos.md#requirements) for Apple TV. Allow 45 GiB
free on the Mac and 26 GiB on Android. Keep the phone awake and connected.
The Mac needs network access during extraction.

Set `IPSW` to the absolute path of your original
`HomeAccessory17,1,HomeAccessory17,2_27.3_24V669_Restore.ipsw`.
From the repository root, with a fresh output directory, run:

```sh
scripts/build-fwprep.sh host
mkdir -p work/homeview
python3 - "$IPSW" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1]) as archive:
    for member in ("141-74088-081.dmg.aea", "Firmware/all_flash/DeviceTree.j490ap.im4p"):
        archive.extract(member, "work/homeview")
PY
build/host/fwprep extract work/homeview/141-74088-081.dmg.aea work/homeview/system
adb devices
export ANDROID_SERIAL=...  # select your phone
scripts/tvos.sh work/homeview/system work/homeview/Firmware/all_flash/DeviceTree.j490ap.im4p
```

The shared importer checks the build and board before packing the volume.
It prepares the graphics client from the installed APK and stores HomeView in
`files/homeview/`, separate from Apple TV and other guests. It refuses to
overwrite an existing installation. After an interrupted import, wait for
the script to stop before clearing its staging directory with
`adb shell run-as dev.idroid.panel rm -rf files/homeview/import`.

## Opening HomeView

Reopen iDroid and select **HomeView Software 27.3** on the welcome screen. If another
guest is active, long-press the launcher icon, then choose **Settings → Device
→ Apple HomeView**. Use hardware rendering. Touch the picture directly.
Use Settings to switch guests or delete the system. Reinstalling requires
another import.

Swipe up from the bottom edge of the **square display**, above the lower
black margin, to open the launcher or return from an app. Swipe up from
inside the grid to scroll to Settings and Timers. Tap an icon to open it.
In Calendar, swipe vertically to change months. In Timers, tap a duration
to start, then use pause or cancel.

## Using a small screen

Android's auto-rotate and rotation lock control the window. The 1088 × 1088
picture stays upright in portrait and landscape. The side margins in
landscape preserve the square aspect ratio.

- Spread two fingers to zoom up to 4×. Drag with both fingers to pan.
  Pinch inward to fit the whole picture again.
- Tap the magnifier at bottom left to hold the framing and send two-finger
  gestures to the app. Tap again to adjust the view. HomeView starts with
  panel zoom enabled independently of the iPad setting.
- If the bottom of the guest is offscreen, zoom back out before swiping home.

## Limits

This is a single local guest profile. The User volume maps to a directory
in the guest, with no independent storage or security boundary. Account
sign-in, Home pairing, Siri, sound and network services are unverified.
Widgets may be blank or show offline data.
