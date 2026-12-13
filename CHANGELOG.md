# Changelog

Add a new "## <version>" section at the top for each release. The GitHub workflow uses it as the release notes.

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
