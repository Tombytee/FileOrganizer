# Changelog

Add a new "## <version>" section at the top for each release. The GitHub workflow uses it as the release notes.

## 2.2.0
- **File Organizer for Android.** Every release now also contains `FileOrganizer.apk` next to the Windows installer. Same idea as on Windows: pick a folder (Downloads, DCIM, WhatsApp media, an SD card or any other), review every file, untick what you want to keep, and move. Nothing is deleted or overwritten, duplicate names get a number, and any run can be undone from History.
- The Android app has the same Material Design 2 look, light and dark themes that follow the phone, month folders, custom rules (`invoice => Invoices`), feedback that opens a prefilled GitHub issue, and self-updates from the latest release (it asks Android for your OK before installing).
- The Android app needs the "All files access" permission to move files between folders. Android protects the main storage root, `Android/data` and `Android/obb`, so those can't be organized.
- The Windows app is unchanged apart from the version number, so installed copies will simply update to 2.2.0.

## 2.1.1
- The Explorer right-click entry is now just **Organize folder**, so the menu is no longer stretched by a long label. It updates automatically when the new version installs.
- The logo in the app's left drawer is now the real application icon, so it matches the desktop and taskbar icon.

## 2.1.0
- **New look: Material Design 2 (classic).** A blue top app bar, a navigation drawer, elevated cards, outlined and contained buttons in capitals, switches, check boxes, radio buttons, filter chips and a floating "Organize now" button.
- Dialogs are flat Material dialogs with text buttons, and progress is a thin linear bar.
- **Light and dark themes follow Windows by default.** You can still force Light or Dark in Settings.
- The classic Material blue accent replaces the colour picker, so the app looks the same everywhere.
- Everything from 2.0 stays: review before moving, custom rules, history with undo for any run, quick folders and feedback.

## 2.0.0
- **Completely redesigned look:** a sidebar with Organize, Custom rules, History and Settings, cleaner cards, and a bigger, calmer layout.
- **Review before you move:** "Organize now" opens a list of every file with where it will go. Untick any file you want to leave alone, filter by category, then press Move.
- **Custom rules:** send files to your own folders with simple lines like `invoice => Invoices` or `*.psd => Photoshop`. Rules apply live and are saved.
- **History:** see every past run and undo any of them, not just the last one.
- **Quick pick** buttons for Downloads, Desktop, Documents, Pictures, Videos and Music.
- **Themes:** follow Windows, or force Light or Dark, plus six accent colours.
- Shortcuts, month folders and update checks can all be switched in Settings. Keyboard: Ctrl+1 to Ctrl+4 switch pages, Ctrl+O selects a folder, F5 rescans, F1 sends feedback.

## 1.3.0
- New **Feedback** button (or press F1): report a bug, suggest an idea or ask a question without leaving the app.
- Your report opens on GitHub already filled in. You review it and press "Submit new issue". It is also copied to the clipboard, and your draft is kept if you close the app.
- A failed run now offers **Report a problem** in the summary.
- Optional technical details (app and Windows version, settings, counts from the last run) help us fix things faster. File names and folders are never included.
- Issue templates and automatic labels (bug, enhancement, question, from-app) for the GitHub project.

## 1.2.0
- Automatic updates: the app checks GitHub Releases on start, downloads a newer version in the background, verifies its SHA-256 checksum, and installs it when you close the app.
- New "Check for updates" button. Click "Install update" to install right away and reopen.
- Open source (MIT license), with a GitHub Actions workflow that builds and publishes each release.

## 1.1.0
- Right-click any folder in Explorer to organize it.
- Optional month folders (for example Images\2026-12).
- Your checkbox choices are remembered.

## 1.0.0
- First release: category sorting, confirmation, progress and summary, undo, light and dark mode.
