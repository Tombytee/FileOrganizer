# File Organizer

A small, fast Windows app (and an Android app, see below) that sorts the files in a folder into category folders (Images, Videos, Music, Documents,
Software, Archives, Web Files, Code, Fonts, Design Files, Others). It never deletes or overwrites anything, asks before
moving, and can undo any past run. You review every file before it moves, and can add your own rules such as `invoice => Invoices`. Windows 10/11, 64-bit. Works offline; the only network use is checking GitHub for updates.

**Install:** download `FileOrganizer-Setup.exe` from the [Releases](../../releases/latest) page and run it. No administrator rights needed.
Windows may show "Windows protected your PC" because the installer is not code-signed: choose *More info > Run anyway*.

Use it: Select folder (or drag a folder in, or right-click a folder in Explorer) > Organize now > untick anything you want to keep in place > Move files.
Custom rules, History (undo any run) and Settings (light, dark or follow Windows) are in the left drawer. The look follows Material Design 2.
On Windows 11 the Explorer entry is under "Show more options".

## Android
Download `FileOrganizer.apk` from the [Releases](../../releases/latest) page on your phone (Android 8.0 or newer) and open it.
1. Android asks once to allow installing from your browser or file manager: switch it on for that app.
2. On first start tap **Grant access** and switch on "Allow access to manage all files". Android requires this to move files between folders.
3. Choose a folder (Downloads, DCIM, WhatsApp, SD card...), tap **Organize now**, untick anything you want to keep, then **Move**.
History (undo any run), Custom rules, month folders and light/dark theme work like on Windows. The app updates itself from the latest release.
The phone's storage root and `Android/data` / `Android/obb` are protected and can't be organized.
Google Play Protect may say the app is from an unknown developer, because it is not published on Google Play: choose *Install anyway*.

**Signing key.** Updates only install over the same app if every APK is signed with the same key. The repository contains a key
(`android/release.keystore`) so that the build works out of the box. Anyone can read it, so for a safer setup create your own key,
base64-encode it and store it as the repository secret `ANDROID_KEYSTORE_B64` (plus `ANDROID_KEYSTORE_PASSWORD`, `ANDROID_KEY_ALIAS`,
`ANDROID_KEY_PASSWORD`). Changing the key later means people must uninstall the old app once, so decide this early.

## Updates
The app checks this repository's latest release when it starts (and when you click **Check for updates**), downloads the
installer, checks its SHA-256 against `FileOrganizer-Setup.exe.sha256`, and installs it when you close the app.
To turn off the automatic check, set the registry value `HKCU\Software\FileOrganizer\AutoUpdate` (DWORD) to `0`.
The repository must be **public** for updates to work.

## Feedback and bug reports
Click **Feedback** in the app (or press F1), pick Bug / Suggestion / Question / Other, write a few words and press **Send on GitHub**.
The report opens on GitHub already filled in; you check it and press "Submit new issue" (a free GitHub account is needed).
The same text is copied to the clipboard, and an unsent draft is kept if you close the app. After a failed run the summary has a **Report a problem** button.
"Technical details" (app version, Windows version, the two checkbox settings, counts from the last run, reasons for failures) can be switched off in the dialog.
File names and folder paths are never included. You can also open an issue on this page directly.

Maintainers: new issues are labelled automatically (`bug`, `enhancement`, `question`, `from-app`). Turn on notifications under
**Watch > Custom > Issues** so reports reach you, and install the GitHub mobile app for push alerts.
Optional: add a repository variable `FEEDBACK_EMAIL` (Settings > Secrets and variables > Actions > Variables) to show a
"Send by email instead" link for people without a GitHub account. The address is public inside the app.

## Publishing a new version (maintainer)
1. Change the number in `VERSION` (for example `1.3.0`) and add a `## 1.3.0` section at the top of `CHANGELOG.md`.
2. Commit and push (or upload the files on github.com). The **Build and release** workflow in the Actions tab builds the installer
   and creates the release `v1.3.0` with `FileOrganizer-Setup.exe` and its checksum.
3. Every installed copy with an older version updates itself.
The same workflow also builds `FileOrganizer.apk` (job "android") and attaches it with its checksum. If that job fails, the Windows release is still published.
If `VERSION` is not changed, the workflow only builds (the installer is available as a workflow artifact) and no release is made.

## Build locally (Linux or WSL)
`sudo apt install g++-mingw-w64-x86-64 nsis`, then `UPDATE_REPO=owner/name sh build.sh`. The installer is written to `dist/`.
Tests: `tests/run.sh`, `tests/run_updater.sh` and `tests/run_feedback.sh` (need `wine`).

## Layout
`android/` the Android app (Java, no extra libraries; `Engine.java` is the port of the file logic, tests in `android/tests`) -
`src/engine.cpp` file handling and extension lists - `src/updater.cpp` update check - `src/feedback.cpp` feedback reports - `src/main.cpp` interface -
`installer/installer.nsi` installer - `.github/workflows/release.yml` release automation.

## Safety notes
Only files directly inside the chosen folder are touched. Windows, Program Files, ProgramData and AppData are protected.
Updates are downloaded over HTTPS from this repository only and verified by checksum; the checksum comes from the same
release, so protect your GitHub account with two-factor authentication.

License: MIT
