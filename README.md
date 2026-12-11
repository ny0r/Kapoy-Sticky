# Kapoy Sticky

## V2.7.0 — Smart Productivity & Visual Refinement Edition (candidate)

- Replace duplicate footer favorite with persistent Lock Note; preserve header favorite and checklist protection.
- Add note-local search, first-line title, statistics, undo/redo access and estimated fit-to-content height.
- Save reusable templates locally, prompt for editable placeholders, insert/copy text, access session-local recent notes and optionally double-click titles to copy.
- Add six application palettes with legacy settings migration, typing font choices, paragraph spacing and compact/full toolbar switching; retain existing sticker colors.
- Keep bounded per-note revision snapshots with restore-as-copy, reduce redundant backup parsing and recover canonical notes from the newest valid daily snapshot if immediate recovery copies fail.
- Extend native Windows testing to 5,000-note persistence and 120-minute responsiveness, with candidate installation via the actual shipped V2.6.0 updater and post-publication network verification.

The development build #209 passed before version synchronization. Final versioned candidate verification, physical Windows 10/11 desktop acceptance, full per-monitor DPI scaling and exact themed native scrollbar rendering remain outstanding. Idle memory and CPU goals are measurement targets rather than release guarantees.

## V2.6.0 — Premium Desktop Experience & Stability Edition (released December 10, 2026)

- Prevent autosave timer starvation, retry failed background saves and preserve recoverable interrupted writes until replacement is durable.
- Improve note placement, desktop stacking, work-area fitting and DPI-sensitive snapping.
- Reduce redundant redraws and window geometry updates; refine keyboard focus and pressed button states.
- Display download progress and attempt verified previous-version reopening after pre-installation failure.
- Extend recovery, layout, toolbar and updater regression coverage; configure live upgrade verification from V2.5.1.

Published as a standalone executable. Public V2.5.1 upgrade verification passed after retesting. Physical desktop acceptance and full per-monitor DPI scaling remain unverified.

## V2.5.1 — Update Experience (released December 9, 2026)

- Display formatted release details in a scrollable read-only control without the 220-character preview truncation.
- Keep installation controls available while reading the changelog; support keyboard focus navigation.
- Reopen the Notes Dashboard after successful installation, including when start-in-tray is enabled.
- Retain verified executable replacement, note backup, and rollback protections. Automated Windows CI passed; physical desktop acceptance remains unconfirmed.

## V2.5.0 — Cleanup & Refinement Edition (release candidate)

- Remove obsolete internal pin preference state while retaining legacy settings compatibility.
- Tokenize multi-word dashboard searches once per refresh and skip unchanged scrollbar repaint requests.
- Center footer glyphs, favorite stars and highlights within button bounds; limit buffered paint transfers to invalidated regions.
- Prioritize failed update checks and require a fresh check before retrying stale release metadata.
- Preserve existing local notes, mandatory desktop stacking and verified in-place updater safeguards.

Previous baseline builds #164–167 passed Windows CI. Final versioned build, physical desktop acceptance and public live-update verification remain pending.

> V2.4.4 candidate: rendering and scrolling fixes with mandatory desktop stacking retained. Text notes use the native scrollbar for stability. Pending verification.

> V2.4.3 candidate: all notes use desktop stacking, including legacy pinned notes. Always-on-top is disabled. Pending verification.

> V2.4.2 candidate corrects the persistent desktop stacking problem with foreground event monitoring. Pending verification.

> V2.4.1 desktop-focus candidate: passive restoration, non-activating Show All and unpinned note stacking fixes. Pending CI and interactive verification.

Native Windows x64 sticky notes, built with C++/Win32. The current native edition is a portable standalone executable with local note storage, pastel animal companions, Light and Midnight Pastel themes, and verified in-place updates.

## V2.4.0 — Intelligent Workspace Edition (development)

- Optional launch with Windows, normal desktop stacking and existing global shortcuts.
- Ctrl-click HTTP/HTTPS links, rich-text highlighting, font size, paragraph alignment and plain paste.
- Dashboard right-click menus: categories, color filtering, exact duplicate detection, bulk favorites and Ctrl-click multi-selection.
- Local reminders: one-time, daily or weekly recurrence, snooze, dismiss and tray notifications while running.
- Custom colors, 70–100% opacity, default typing font size, minimal toolbar and optional system theme matching.
- Local JSON/TXT import; TXT/RTF/JSON note export (RTF requires rich-text content); verified daily backups, 7–90 snapshot retention and non-destructive restore.
- Non-intrusive update notification, release notes, progress and one-hour reminder; retained SHA-256 verification, backup and automatic rollback.
- Manual previous-version recovery uses a recorded SHA-256 digest, explicit consent, note backup and existing executable preflight/rollback safeguards; older backups without a recorded digest are rejected.
- Automated Windows build #146 passed: 60-minute stability, 14,231 responsiveness probes, 719 stress cycles, 26 UI assertions, 94 ms startup, 17,281,024-byte working set, 1,046,016-byte EXE, 0.078% of one logical core during a 60-second idle sample, unchanged GDI counts and no save failures.
- Development branch only. Interactive Windows 10/11 and mixed-DPI/virtual-desktop checks, end-to-end manual recovery UI testing and live update to the published V2.4.0 remain outstanding. [Build #146](https://github.com/ny0r/Kapoy-Sticky/actions/runs/47717412624).

## V2.3.9 — Professional Desktop Edition (development)

- Normal Windows stacking: unpinned notes remain open behind other applications. Individual pinning is optional. Win+D follows Windows shell behavior.
- Geometry persistence, edge snapping, overlap-aware placement, compact size restoration.
- Ctrl+S save, redo shortcuts, double-click header collapse, multi-word search and dynamic tooltips.
- Appearance, Behavior and Updates settings tabs with reset appearance and backup import.
- Existing note contents, explicit pin preferences and updater protections retained.
- Native Windows CI gates publication; interactive Windows 10/11, mixed-DPI and live-update checks remain outstanding.

## V2.3.6 — Resize, Window Behavior & UI Reliability Edition (published)

- Buffered sticky-note rendering and batched child-control layout during resizing.
- Eleven evenly spaced footer actions, hover highlights and explicit tooltip event forwarding.
- Show all opens active notes and minimizes the dashboard.
- Removed the redundant header ellipsis; pin, collapse and close remain.
- Existing notes, checklists, tags, colors, positions and settings are retained.
- SHA-256 checked updater, pre-update backup, restart/rollback protection and scoped cleanup.

**Release status:** development; see [Windows CI](https://github.com/ny0r/Kapoy-Sticky/actions/workflows/native.yml) for test results and [official releases](https://github.com/ny0r/Kapoy-Sticky/releases/latest) for the published executable. Visual verification on a real Windows desktop remains necessary.

## Usage

Download the official standalone executable, or use Settings → Check for updates in an existing installation. Notes are stored locally under `%LOCALAPPDATA%\KapoySticky`. Global shortcuts: Ctrl+Alt+N (new note), Ctrl+Alt+D (dashboard), Ctrl+Alt+F (search). No manual ZIP extraction is necessary for official releases.

## Historical editions

The following historical notes describe earlier WPF and native development editions; not every legacy feature is present in the current native executable.

## V2.2 development preview
Single-executable user artifact, themed note/checklist/dashboard scrollbars, formatted and plain-text copy, duplication, favorites, compact note size, task entry, keyboard shortcuts and daily local backups (up to 14 snapshots). Five-minute Windows regression gate. Official publication is withheld pending desktop stability and UI verification.

# Kapoy Sticky
Native offline sticky notes for Windows, built with C# and WPF (.NET 10).
## V1.1 Cozy Desktop
Borderless notes, rounded chrome, fade-in animation, gradient option, rich text (bold/italic/underline), hidden notes, monitor-aware placement (system DPI), focus island, optional Windows startup, and GitHub update notifications. Global shortcuts: Ctrl+Alt+N (new), Ctrl+Alt+D (dashboard), Ctrl+Alt+F (focus). Update checks use GitHub only; notes remain local.
## V1.2 Smart Productivity
33 gradient presets and custom HEX previews, dark controls, expandable focus island, folders/tags/favorites, archive/trash/restore, planner with local reminders and day-based recurrence, rich text undo/redo, JSON import/export, and SHA-256 checked update downloads. Updates launch from a versioned local folder; old executables are retained. Reminders require the app to be running. All notes remain local; update checks contact GitHub.
## V1.2.1 Reliability & Polish
Vector action icons with accessible names, collapsible formatting toolbar, debounced rich text and search, idle focus timer suspension, and automated 1,000-note model benchmark. Interactive startup and mixed-DPI testing remain manual.
## V1.3 Desktop Experience
Desktop widget manager (show, hide, arrange), personalized note size, opacity and gradient angle, configurable focus/break duration, local seven-day focus history, checklist editing, rich-text lists, workspace dashboard, optional Start menu shortcut and per-user installer. Preferences are stored separately in desktop.json. No analytics are transmitted. Existing note storage is unchanged.
## V1.4 Performance and Intelligence
Generated JSON serialization, durable streaming saves, faster import deduplication, seven-run median model benchmarks, AMOLED workspace, five quick-capture templates (Ctrl+Alt+Q), pending-task widget, priority levels, reminder snooze and dismiss, and Windows media keys in the expanded focus island. The media keys target the active Windows media session; track metadata is not displayed. Notes remain local.
## V1.5 Cozy Desktop
Pastel-first rounded notes, original vector mood companions, floating advanced actions, separate text and checklist views, and optional dark workspace mode. Existing note colors and content are preserved. Dark mode applies to newly opened workspace windows. Inspired by cozy minimalist sticky-note apps; not an exact reproduction of Stiki.
## V1.5.1 Branding & Icon
Original pastel yellow companion artwork is embedded in the executable and WPF windows, notification area, Start menu/desktop shortcuts and setup package. Nine ICO resolutions (16–256 px) are generated from assets/kapoy.svg using tools/New-Icon.ps1 during Windows builds. Existing notes and preferences are unchanged. Windows may cache previous shortcut icons.
## V1.6 Simple Cozy Notes
Focused sticky-note editor with pastel header, new/menu/close icons, bottom rich-text formatting and image insertion controls, checklist mode, compact color popup, notes list and recoverable trash. Focus, planner, analytics, widgets and quick capture are no longer exposed or started. Legacy data fields remain intact for compatibility. Ctrl+Alt+N creates a note; Ctrl+Alt+D opens the notes list.
## V1.6.1 Companion Icons
Small original vector companions appear beside the three-dot menu and on notes list cards. Yellow notes use peach bunnies, mint notes mint bunnies, pink notes lilac bunnies, lavender notes pink hearts; other colors use cloud, bear, cat or moon artwork. Companions change automatically with note color, including legacy colors. No additional productivity controls or data migration.
## V1.6.2 Lightweight & Startup
Sticky notes are visible in the Windows taskbar with a stable app identity. Reopening the app activates the notes list. The first visible note opens before remaining notes are restored; automatic update checks are delayed by eight seconds. The optional KapoySticky-Lite.exe uses the installed .NET 10 Desktop Runtime (x64), reducing download size. The standard standalone EXE and installer still bundle the runtime. Existing notes are unchanged.
## V2.0 Native Lightweight (build verification pending)
Native x64 Win32 C++ implementation in native/. Static CRT, no .NET runtime at launch, original app icon, pastel editor, vector companions, RichEdit formatting and image insertion, native menus, editable checklist text and local JSON storage. Existing WPF source remains available. The native interface is not pixel-identical to WPF; image persistence and desktop visual parity require additional validation. Build and release checks are in .github/workflows/native.yml.
## V2.0.2 Startup Behavior
Open previously visible notes directly, or reopen the most recently opened non-archived, non-trashed note when all are hidden. Older notes without opening timestamps use last array entry as fallback. Empty storage creates one blank note; archive/trash-only storage stays in the tray without a popup. Notes list remains available manually. Native stability and size checks are retained.
## V2.0.3 UI Polish & Stability (verification pending)
Borderless rounded native notes, cascading placement, searchable pastel note cards, Windows Jump List tasks, tray actions, and persistent default color/pinning settings. Safe legacy restoration defaults to plain text; original legacy rich-text payload is retained on migration. Embedded pictures and exact formatting parity require manual validation. Extended 30-second multi-note responsiveness smoke test.
## V2.0.4 List-first startup and diagnostics
Normal launch opens the Notes List without creating or restoring any sticky note automatically. Explicit taskbar actions retain their behavior. Rounded window regions are updated only when dimensions change. Local diagnostics.log records UI stages and heartbeat stalls without note contents. Freeze root cause remains under investigation.
## V2.1 Cozy Companion (development)
Native cream dashboard with title/text/tag search, filters, pastel cards, eight independent expressive moods, companion creation with live preview, persistent default settings and existing local note storage. No Pro features or subscription limits. Legacy formatting recovery and desktop freeze diagnosis remain under investigation.
## Download
[Official releases](https://github.com/ny0r/Kapoy-Sticky/releases)

Open the repository Actions tab, select a successful Windows build, and download the KapoySticky-win-x64 artifact. Extract and run KapoySticky.exe. No .NET installation is required for the self-contained build.
## Features
Resizable floating notes, pinning, eight colors and moods, editable checklists, search dashboard, tray menu, focus/break timer, automatic local saving and backup recovery.
## Data
Stored in %LOCALAPPDATA%/KapoySticky/notes.json. Previous PowerShell notes are imported once by ID; original data is left untouched.
## Development
On Windows with .NET 10 SDK: dotnet run. Publish: dotnet publish -c Release -r win-x64 --self-contained true -p:PublishSingleFile=true -p:IncludeNativeLibrariesForSelfExtract=true.
## Testing
Run KapoySticky.exe --self-test for persistence and backup checks. Manual Windows desktop testing is still required.
