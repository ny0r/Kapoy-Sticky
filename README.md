<div align="center">
  <img src="assets/kapoy.svg" alt="Kapoy Sticky logo" width="96" height="96">

  <h1>Kapoy Sticky</h1>
  <p><strong>Small notes. Smoother workflows.</strong></p>
  <p>A lightweight, cozy sticky-note workspace for Windows.<br>Capture ideas, organize tasks, and reuse everyday text — all from your desktop.</p>

  <a href="https://github.com/ny0r/Kapoy-Sticky/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/ny0r/Kapoy-Sticky?style=flat-square&label=release&color=527c67"></a>
  <a href="https://github.com/ny0r/Kapoy-Sticky/actions/workflows/native.yml"><img alt="Native Windows build" src="https://github.com/ny0r/Kapoy-Sticky/actions/workflows/native.yml/badge.svg?branch=main"></a>
  <img alt="Windows x64" src="https://img.shields.io/badge/Windows-x64-3979b6?style=flat-square">
  <img alt="Local storage" src="https://img.shields.io/badge/storage-local-9277b7?style=flat-square">
  <img alt="Native C++" src="https://img.shields.io/badge/native-C%2B%2B17-66788a?style=flat-square">

  <p><a href="https://github.com/ny0r/Kapoy-Sticky/releases/latest/download/KapoySticky.exe"><strong>Download KapoySticky.exe</strong></a> · <a href="https://github.com/ny0r/Kapoy-Sticky/releases">Releases</a> · <a href="CHANGELOG.md">Changelog</a> · <a href="https://github.com/ny0r/Kapoy-Sticky/issues">Report an issue</a></p>
</div>

---

## Get started

**Latest verified release: [V2.7.0 — Smart Productivity & Visual Refinement](https://github.com/ny0r/Kapoy-Sticky/releases/tag/v2.7.0)** · December 14, 2026 (UTC+8) · 1.10 MiB.

1. Download the [official standalone EXE](https://github.com/ny0r/Kapoy-Sticky/releases/latest/download/KapoySticky.exe).
2. Save it in a writable folder of your choice and launch it.
3. Press **Ctrl + Alt + N** to create a note, or **Ctrl + Alt + D** to open the Notes Dashboard.

Already using Kapoy Sticky? Use **Settings → Updates → Check for updates** instead of downloading another copy.

No ZIP extraction, installer, separate .NET runtime, or Visual C++ Redistributable is required for the native x64 release. Intended for modern Windows x64 desktops; see [verification and known limitations](#verification-and-known-limitations) for the tested scope.

## V2.8.0 development candidate

The Advanced Workspace & Personalization Edition is being tested on the [development branch](https://github.com/ny0r/Kapoy-Sticky/tree/upgrade/v2.8.0-workspace). The download above still points to the **official V2.7.0 release**.

The candidate adds Work and Personal workspaces (`Ctrl+Alt+0/1/2`), saved desktop layouts, customizable note toolbars, rich-text find/replace, template shortcuts and a dedicated template manager (`Ctrl+Shift+T`). Custom appearance presets, revision comparisons and password-protected backup exports are also included.

Protected backups are portable `.kpsb` files using AES-256-GCM with password-derived keys. Ordinary local autosaves are not encrypted. Keep your backup password safe; the application cannot recover it.

The versioned candidate at commit `90b49bfd6c9815508e5747ee1b26e9ec21117556` passed [extended build #249](https://github.com/ny0r/Kapoy-Sticky/actions/runs/49447859100): 10,000-note persistence, 180 minutes of stability testing, 42,570 successful probes, 2,158 stress cycles and installation by the actual V2.7.0 helper with fixture preservation and dashboard reopening. Startup was 47 ms, EXE size 1.29 MiB, idle CPU 0.026%, and idle RAM 28.67 MiB. The subsequent deferred Rich Edit candidate passed [build #250](https://github.com/ny0r/Kapoy-Sticky/actions/runs/49480627459): 15 minutes of UI stability, 3,554 responsiveness probes, both editor-loading checks and the shipped updater test. Its startup was 47 ms, idle RAM 28.35 MiB and idle CPU 0.078%. [Build #251](https://github.com/ny0r/Kapoy-Sticky/actions/runs/49664236451) then passed all 57 named UI checks, 3,551 responsiveness probes, 179 stress cycles, 10,000-note persistence, locked/late-marker regressions and installation by the shipped updater. Its 1,355,264-byte EXE started in 63 ms, used 15.90 MiB during UI stress, and held 43 GDI handles. The startup-window idle sample measured 25.86 MiB and 0.07812% of one logical core; the separate steady-state sample measured 16.32 MiB and 0.000% CPU at measurement resolution. Steady-state targets (20 MiB and 0.03%) were met in this runner sample; startup-window targets were not. The final native candidate at `2a89cf0231df2120fcd71d74eeaf8f099c071f8d` passed [extended build #252](https://github.com/ny0r/Kapoy-Sticky/actions/runs/49668960849): 180 minutes, 42,651 responsiveness probes, 2,158 stress cycles, all 57 named checks, 10,000-note persistence, and actual shipped updater replacement, reopening and note preservation. The 1,355,264-byte executable started in 46 ms, with 13.75 MiB stress working set, 43 GDI handles before and after, and zero save failures. Startup-window idle was 25.89 MiB / 0.07812% CPU; steady-state idle was 16.27 MiB / 0.000% CPU at the sample's measurement resolution. This is a second consecutive steady-state pass. The idle fixture suppresses automatic online update checking, but retains normal housekeeping; these values are not a guarantee on a physical desktop. Full per-monitor DPI rendering, full note-body gradients and physical display acceptance remain outstanding. See the [candidate changelog](CHANGELOG.md) for the implementation scope.

### Rendering development branch

The `upgrade/v2.8.0-rendering` branch keeps these experiments separate from the verified workspace candidate.

- **Gradient body while reading** is an optional setting for rich-text notes. Enable it in the note’s personalization menu, clear the selection and click outside the editor. The preview shades pixels that match the paper color. The native solid background returns when you edit or select text, when Windows High Contrast is active, or when the editor exceeds 4,194,304 pixels. A highlight identical to the paper color can blend into the preview. The saved formatting stays intact.
- **Gradient body (checklists)** paints the checklist and surrounding body while retaining native task selection, editing and scrolling.
- **Individual notes** use per-monitor scaling for the header, toolbar, text view and checklist on Windows with per-monitor V2 support. Width and height are stored in 96-DPI units while X and Y remain desktop coordinates. Older saved sizes are interpreted as 96-DPI units, so notes may appear larger on a high-density display. Resize once if needed.
- **Dashboard** controls, search text, cards and scroll targets scale together on Windows with per-monitor V2 support. Small windows limit the effective scale to keep the action bar and cards accessible. Enlarge the dashboard to use more of the monitor’s requested scale.
- **Settings** scales its tabs, buttons and text when moved between monitors on Windows with per-monitor V2 support. On narrow displays, the layout limits the scale to fit the available width. On short displays, use the mouse wheel or vertical scrollbar to reach **Done**. Switching tabs returns to the top.
- **Toolbar hover labels** use the destination monitor’s scale on Windows systems that support per-monitor V2 awareness. Text, padding and corners scale together. A scale change dismisses an open label. Hover again to display it at the new size.
- Display changes defer repositioning hidden, minimized or moving notes until shown, restored or released. Physical mixed-monitor verification remains outstanding.
- Repeat launches reuse successfully registered taskbar actions for the same executable until the Windows user registry hive unloads. A failed registration is retried on the next launch.

### Windows stability and startup measurements

[Build #263](https://github.com/ny0r/Kapoy-Sticky/actions/runs/49979351709) tested `d4ad7d3` for three hours. All 79 UI checks passed. The run recorded 42,606 responsiveness probes, 2,158 stress cycles, no save failures and 70 GDI handles at both endpoints. The shipped updater and rollback checks passed. This experimental build remains unpublished.

| Metric | [Baseline #262](https://github.com/ny0r/Kapoy-Sticky/actions/runs/49979247958) | [Build #263](https://github.com/ny0r/Kapoy-Sticky/actions/runs/49979351709) |
| --- | ---: | ---: |
| First launch CPU time through 75 s | 78.125 ms | 125 ms |
| Peak working set through 75 s | 28.57 MiB | 28.59 MiB |
| CPU during seconds 15–75, one core | 0.052% | 0.052% |
| Working set at 75 s | 28.45 MiB | 28.44 MiB |
| Steady working set | 18.73 MiB | 16.39 MiB |
| Repeat launch CPU time through 75 s | 62.5 ms | 78.125 ms |

Each run used a separate Windows runner and one sample per launch type. Both first launches started without cached taskbar actions. Both repeat launches had the cache. The idle fixture omits automatic network update checks. First-launch measurements still exceed the 20 MiB and 0.03% targets. Recheck with repeated samples on the same machine before drawing conclusions about the timing change.

#### Same-runner startup comparison

[Build #264](https://github.com/ny0r/Kapoy-Sticky/actions/runs/50174067801) compared the #263 dashboard with a version that removes a duplicate list refresh and signals the dashboard when stored notes are ready. Each row shows medians from four launches on the same Windows runner, in balanced order. Each launch started without matching cached taskbar actions. All 16 registered the actions by 75 seconds and exited cleanly. The comparison binaries exited at 80 seconds and skipped automatic network update checks.

| Dashboard | Taskbar delay | CPU time through 75 s | One-core CPU during 15–75 s | Working set at 75 s |
| --- | ---: | ---: | ---: | ---: |
| Previous | 2 s | 85.94 ms | 0.000% | 28.56 MiB |
| Updated | 2 s | 93.75 ms | 0.013% | 28.57 MiB |
| Previous | 60 s | 101.56 ms | 0.078% | 28.62 MiB |
| Updated | 60 s | 85.94 ms | 0.078% | 28.64 MiB |

Keep the 2-second delay for earlier access to taskbar actions. All eight early registrations stayed below 0.03% during the idle window. Delaying registration puts that work inside the sample. Total CPU time varied widely and showed no consistent savings from either change.

The separate Windows regression job passed 79 UI checks, 3,555 responsiveness probes and 179 stress cycles. There were no save failures and GDI handles stayed at 70 across the run endpoints. First launch measured 0.000% CPU in both idle windows, with 28.58 MiB at 75 seconds and 16.27 MiB at 180 seconds. The cached repeat launch measured 0.052% CPU and 19.80 MiB at 75 seconds. First-launch memory still exceeded 20 MiB at 75 seconds and repeat-launch CPU exceeded 0.03%.

For desktop acceptance, try a formatted note with links, highlighting and multiple screens of text. Scroll while the editor is inactive, select text, type, undo, switch themes and reopen the note. Check for blank areas, stale pixels and changes to formatting or scroll position. Repeat on monitors with different scaling settings. Move a note between displays at 100% and 150% or higher, including a display to the left of the primary monitor. Hover over all 11 toolbar buttons near each screen edge. Move a formatted note and a checklist back and forth. Check the caret, selected text, zoom, task count, compact mode and collapsed height. Save the workspace, restart, and restore it. Confirm sizes do not drift. Move the dashboard between displays, cycle through all three card sizes and try opening cards after scrolling. Check the keyboard focus outline and search text at each scale. Move Settings between the same displays, switch tabs, scroll to Done and return to the first display. Verify the controls keep their spacing and the window stays inside the work area. Confirm toolbar labels are legible, remain inside the work area and leave the note in place.

## Features at a glance

| Workspace | Productivity | Personalization | Protection |
| --- | --- | --- | --- |
| Rich-text notes and checklists | Reusable templates | Six application themes | Persistent note lock |
| Searchable dashboard | Editable placeholders | Custom sticker colors | Atomic local autosave |
| Favorites and categories | Find within a note | Adjustable opacity | Version history |
| Archive and recoverable Trash | Plain and formatted copy | Font and line spacing | Daily backups |
| Local reminders | Auto-title and statistics | Compact/full toolbar | Verified in-place updates |

### Desktop workspace

- Resizable notes with saved positions and sizes, overlap-aware placement, and monitor-edge snapping.
- Normal desktop stacking: notes remain open behind other apps rather than forcing themselves always on top.
- Dashboard search, category and color filters, favorites, duplicate detection, archive, Trash, and multi-selection.
- Editable checklists, rich-text formatting, one-time/daily/weekly reminders, and optional launch with Windows or start in tray. Reminders require the app to be running.

### New in V2.7.0

- **Lock Note:** use the footer lock to protect text, title and checklist changes; the header star remains the favorite control.
- **Note tools:** find text with `Ctrl+F`, use the first line as a title, view word and character counts, undo/redo, and estimate a height that fits the content.
- **Reusable templates:** save notes as templates, fill editable fields, insert or copy reusable text, and access up to 12 recently copied notes during the current session.
- **Quick copy:** optionally double-click a note title to copy its full plain text.
- **Note history:** retain bounded, timestamped content snapshots (up to 12 per note, subject to size limits) and restore a revision as a separate note.

### Reuse your everyday text

1. Create a note containing a frequently used response, message, or checklist.
2. Right-click the note frame and choose **Save as template**.
3. Add placeholders such as `{{Customer Name}}` or `{{Date}}` directly to the template text.
4. From another note, open **Template library — insert or copy** and select the template. Fill each prompted field to generate the text.

**Example template**

```text
Hello {{Customer Name}},

Thank you for your order. I've updated the RSVP date to {{Date}}.
Please review your updated proof.
```

The original template remains unchanged. Up to 16 distinct fields can be prompted; repeated field names reuse the same answer.

## Make it yours

Choose an application palette in **Settings → Appearance**. Existing note colors are independent of the workspace theme.

| Theme | Look |
| --- | --- |
| Minimal Light | Warm neutral surfaces |
| Midnight Pastel | Soft, dark pastel accents |
| AMOLED Black | Near-black surfaces |
| Forest Dark | Deep green accents |
| Ocean Blue | Cool navy and blue |
| Lavender | Soft violet surfaces |

System theme following is also available. Customize individual notes with colors, original animal companions and moods, 70–100% opacity, typing font size and family, line spacing, and a compact toolbar.

## Keyboard shortcuts

| Shortcut | Action | Scope |
| --- | --- | --- |
| `Ctrl + Alt + N` | New note | Global |
| `Ctrl + Alt + D` | Open Notes Dashboard | Global |
| `Ctrl + Alt + F` | Open dashboard and focus search | Global |
| `Ctrl + F` | Find in note / focus dashboard search | Active window |
| `Ctrl + S` | Save notes | Note / dashboard |
| `Ctrl + Shift + C` | Copy entire note as plain text | Note |
| `Ctrl + Shift + D` | Duplicate note | Note |
| `Ctrl + Shift + V` | Paste plain text | Text editor |
| `Ctrl + Z` / `Ctrl + Y` | Undo / redo | Text editor |
| `Ctrl + Shift + H` | Toggle highlight | Text editor |
| `Ctrl + L` / `Ctrl + E` / `Ctrl + R` | Align left / center / right | Text editor |
| `Ctrl + Tab` | Move keyboard focus among note controls | Note |

Global shortcuts require Kapoy Sticky to be running and may conflict with other apps that register the same keys.

## Your data and backups

Notes are saved locally; ordinary editing does not require an internet connection. Update checks and downloads contact the official release service.

```text
%LOCALAPPDATA%\KapoySticky\
├── notes.json              # Primary note library
├── notes.json.bak          # Previous saved copy, when available
├── backups\               # Daily JSON snapshots
├── updates\               # Update staging and recovery
└── diagnostics.log         # Local diagnostic events
```

Settings are stored in `HKCU\Software\KapoySticky`. Keep the data folder when moving the EXE or upgrading. Before reinstalling, moving devices, or troubleshooting corruption, exit the app and make a separate copy of your data.

- Autosave uses flushed temporary files and atomic replacement where supported.
- Backup retention is configurable from 7 to 90 daily snapshots in Settings.
- Recovery attempts valid interrupted writes, the previous backup, and then valid daily snapshots when the primary library cannot be loaded. Corrupted primary files are preserved during recovery.
- Restore backups and note revisions as independent copies rather than overwriting current notes. JSON/TXT import and TXT/RTF/JSON note export are available; RTF export requires rich-text content.

Local data is not encrypted by the app. Protect sensitive notes with appropriate Windows account and disk security; the note lock prevents accidental editing, not unauthorized access.

## Automatic updates

1. Open **Settings → Updates** and check for updates, or wait for the automatic notification.
2. Review the release notes and choose **Install now**.
3. The updater verifies the downloaded EXE using SHA-256, saves your notes, and replaces the existing executable.
4. Kapoy Sticky automatically restarts and displays the update notification. Backup and rollback safeguards are retained.

The actual V2.6.0 updater successfully detected and downloaded V2.7.0 from the public release, verified the digest, replaced the EXE, restarted the application, and preserved the test notes in [release workflow #216](https://github.com/ny0r/Kapoy-Sticky/actions/runs/49180338301).

<details>
<summary>Verify the V2.7.0 download manually</summary>

Run PowerShell in the folder containing the downloaded executable:

```powershell
Get-FileHash .\KapoySticky.exe -Algorithm SHA256
```

Expected V2.7.0 SHA-256:

```text
4e2c2d372e127c8db7bc2b39e685983bc8916bd121b542b197ece888512f403c
```

For newer versions, use the SHA-256 value in the corresponding official release notes.

</details>

## Verification and known limitations

V2.7.0 was built and tested on GitHub-hosted Windows x64 runners. The following are **measured candidate results**, not guarantees for every device.

| Metric | V2.7.0 |
| --- | ---: |
| Official executable | 1,150,464 bytes (1.10 MiB) |
| Startup (UI test) | 78 ms |
| UI stress-test working set | 10.98 MiB |
| Idle working set | 28.62 MiB |
| Idle CPU (one logical core) | 0.052% |
| Note persistence fixture | 5,000 notes |
| Extended UI stability test | 120 minutes |
| Responsiveness probes | 28,390 |
| UI stress cycles | 1,439 |
| Save failures / GDI object growth | 0 / 0 |

**Test evidence:** [candidate #214](https://github.com/ny0r/Kapoy-Sticky/actions/runs/48737445058) · [main #215](https://github.com/ny0r/Kapoy-Sticky/actions/runs/49178628833) · [publication and live updater #216](https://github.com/ny0r/Kapoy-Sticky/actions/runs/49180338301).

Remaining limitations: full per-monitor DPI scaling, exact native scrollbar color matching, and physical Windows 10/11 desktop compatibility testing are not yet complete. Idle RAM and CPU remain above the aspirational 20 MiB and 0.05% targets. The persistence test does not imply 5,000 simultaneous visible note windows. Fit-to-content height is estimated, and revision history excludes oversized snapshots.

## Development

The current release uses native C++17, Win32, Rich Edit and GDI+. The older managed implementation is retained as historical source, not the current official EXE.

| Path | Purpose |
| --- | --- |
| [`native/`](native/) | Native desktop application, storage, themes and updater |
| [`assets/`](assets/) | Original application artwork |
| [`tools/`](tools/) | Icon generation and upgrade verification scripts |
| [`.github/workflows/native.yml`](.github/workflows/native.yml) | Build, test and gated single-EXE publication |

The native workflow uses MSVC with a statically linked CRT and a pinned nlohmann/json header. See the workflow for the exact compiler flags and dependencies. On Windows, a locally built native executable supports:

```powershell
.\KapoySticky.exe --self-test
.\KapoySticky.exe --update-process-test
.\KapoySticky.exe --ui-smoke
```

Use disposable test environments for UI and update integration tests. Official publication is gated by the manual main-branch workflow, desktop approval and automated checks.

### Physical desktop acceptance — V2.8.0 candidate

Use the `KapoySticky-native-x64` artifact from [passing build #252](https://github.com/ny0r/Kapoy-Sticky/actions/runs/49668960849#artifacts) (GitHub sign-in may be required) in a disposable Windows test account or VM. The run also contains the QA reports; its summary records the candidate executable SHA-256. Do not overwrite the stable EXE or test against irreplaceable production notes: candidates share the normal per-user data directory and registry settings. Back up existing notes and settings first. Record the exact build SHA, Windows version, displays and scale factors, and the outcome of each item:

- [ ] Windows 10 and 11: launch from tray and taskbar, create and edit notes, close/reopen the application, and verify saved text, checklist state, note positions and settings.
- [ ] Switch between external applications and the desktop; verify notes stay open behind apps without stealing focus or becoming always-on-top.
- [ ] Move and resize notes across mixed-scale monitors (e.g. 100% and 150%), disconnect/reconnect a display, and check clipping, readability, placement and snapping.
- [ ] Check dark/light/custom themes, toolbar overflow, rich-text selection, scrollbar behavior, and gradient-header appearance; record any remaining body-gradient or DPI limitations.
- [ ] Verify the standalone update replacement, automatic reopening and success notification on disposable data; confirm the original fixture survives.
- [ ] Observe startup and settled resource usage on the physical desktop; compare both windows with the runner results rather than treating one sample as a guarantee.

Approval is still outstanding until the user has reviewed these results and any known limitations. A passing runner build alone does not constitute physical acceptance.

## Feedback & history

Please report reproducible bugs with the installed version, Windows version, relevant steps and screenshots through [GitHub Issues](https://github.com/ny0r/Kapoy-Sticky/issues). Remove personal notes and other sensitive information before sharing logs or screenshots.

See the [changelog](CHANGELOG.md), [official release history](https://github.com/ny0r/Kapoy-Sticky/releases), and [previous README revisions](https://github.com/ny0r/Kapoy-Sticky/commits/main/README.md) for earlier editions.

---

<div align="center">
  <strong>Kapoy Sticky</strong> · Made for everyday desktop productivity.
</div>
