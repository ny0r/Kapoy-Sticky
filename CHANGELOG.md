# Changelog

## V2.8.0 — Advanced Workspace & Personalization Edition (candidate)

- Add Work/Personal workspace assignment, workspace hotkeys, saved layouts, per-monitor arrangement and persistent sorting.
- Add rich-text find/replace, opt-in list prefixes, live statistics, local template expansion shortcuts and on-demand Windows dictionary spelling review.
- Add searchable template management, favorites, recent usage, editable placeholder defaults, automatic local date/time and non-destructive JSON template collections.
- Add per-note toolbar ordering, icon visibility, header/footer dimensions, optional themed Rich Edit scrollbar overlay, short hover fades and customizable note corners and companion appearance.
- Add custom workspace and accent colors, preview before applying, portable appearance presets and optional gradient headers.
- Add daily backup inspection, authenticated password-protected backup export/import, searchable revision history and side-by-side plain-text comparison with restore-as-copy.
- Bound dashboard search caching, defer font and Rich Edit initialization, reduce diagnostic sampling and update-marker polling after startup, retry locked update markers, and retain existing revision budgets, desktop stacking, recovery and update safeguards.
- Extend idle resource QA with a second steady-state sample, private-byte measurements, and regression coverage for retryable and late update markers.
- Synchronize candidate metadata to 2.8.0. Extend persistence fixtures to 10,000 notes and configure 180-minute responsiveness testing, actual shipped V2.7.0 helper verification, and post-publication public updater verification.

**Verification status:** Versioned build #248 and extended [build #249](https://github.com/ny0r/Kapoy-Sticky/actions/runs/49447859100) passed. The latter completed 180 minutes, 42,570 responsiveness probes, 2,158 stress cycles, the 10,000-note persistence fixture, and actual V2.7.0 updater replacement, reopening and fixture preservation. The tested executable was 1,350,144 bytes, startup 47 ms, stress working set 13,402,112 bytes, idle working set 30,060,544 bytes and idle CPU 0.02604% of one logical core. GDI handles remained 57. The deferred Rich Edit candidate then passed [build #250](https://github.com/ny0r/Kapoy-Sticky/actions/runs/49480627459) with 3,554 responsiveness probes, 179 stress cycles, verified deferred and on-demand editor initialization, and actual shipped updater verification. EXE size was 1,350,656 bytes, startup 47 ms, stress working set 15,876,096 bytes, idle working set 29,724,672 bytes, and idle CPU 0.07812%. [Build #251](https://github.com/ny0r/Kapoy-Sticky/actions/runs/49664236451) passed all 57 UI checks (including lazy font and editor initialization), 3,551 responsiveness probes, 179 stress cycles, marker retry and late-arrival self-tests, and the shipped updater fixture. EXE size was 1,355,264 bytes, startup 63 ms, stress working set 16,674,816 bytes, and GDI handles remained 43. Startup-window idle was 27,115,520 bytes / 0.07812% CPU; steady-state idle was 17,113,088 bytes / 0.000% CPU at measurement resolution. The steady-state sample met both targets; the startup-window sample did not. The final [extended build #252](https://github.com/ny0r/Kapoy-Sticky/actions/runs/49668960849) at `2a89cf0231df2120fcd71d74eeaf8f099c071f8d` passed all 57 UI checks, 180 minutes of stability testing, 42,651 successful responsiveness probes, 2,158 stress cycles, 10,000-note persistence, and the actual V2.7.0 shipped updater. EXE size was 1,355,264 bytes, startup 46 ms, stress working set 14,422,016 bytes, GDI handles 43 to 43, and zero save failures. Startup-window idle was 27,152,384 bytes / 0.07812% CPU; steady-state idle was 17,059,840 bytes / 0.000% measured CPU. The final automated run is complete, and steady-state targets passed twice. Startup-window targets, full per-monitor DPI rendering, full Rich Edit background gradients and physical multi-monitor acceptance remain outstanding. The official stable release remains V2.7.0 until separately approved and published.

**Rendering follow-up (experimental branch, pending QA):** Add optional checklist-body gradients (including empty viewport areas) with text contrast checks and native listbox behavior; defer display fitting for minimized or actively moving notes, and guard against invalid monitor work areas. Native Rich Edit gradients and full per-monitor DPI rendering remain incomplete. The extended #252 workspace candidate remains unchanged.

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

## V2.5.0 — Cleanup & Refinement Edition

- Remove obsolete internal pin preference state while retaining legacy settings compatibility.
- Tokenize multi-word dashboard searches once per refresh and skip unchanged scrollbar repaint requests.
- Center footer glyphs, favorite stars and highlights within button bounds; limit buffered paint transfers to invalidated regions.
- Prioritize failed update checks and require a fresh check before retrying stale release metadata.
- Preserve existing local notes, mandatory desktop stacking and verified in-place updater safeguards.

Release candidate; final Windows and interactive desktop verification pending.

## V2.4.4 — Rendering and interaction (candidate)

- Use the Rich Edit native scrollbar alone for text notes; eliminate repeated native/custom scrollbar switching during editing.
- Coalesce custom checklist scrollbar refreshes and skip unchanged paint requests.
- Suppress redundant note background erasure and route external deactivation through centralized stacking enforcement.
- Replace the misleading header pin with a favorite star and synchronize favorite indicators.
- Add selection preservation and single-scrollbar regression assertions. Pending Windows and physical desktop verification.

## V2.4.3 — Mandatory desktop stacking (candidate)

- Remove the always-on-top bypass for all notes, including previously pinned notes.
- Reset legacy pin flags on load and disable the legacy default pin preference.
- Header pin control now toggles favorite status, not window stacking.
- Existing text, rich text, colors and coordinates remain untouched by migration.
- Pending Windows and interactive desktop verification.

## V2.4.2 — Foreground stacking correction (candidate)

- Monitor system foreground transitions and lower visible unpinned notes without activating or hiding them.
- Retain pinned notes and preserve note data; clean up event hook at shutdown.
- Fall back to the existing heartbeat if event registration fails.
- Pending cross-process regression and Windows CI verification.

## V2.4.1 — Desktop Focus & Window Stacking (development)

- Restore open notes without stealing foreground focus; Show All no longer activates each note.
- Lower unpinned notes when they lose activation to another application; retain pinned topmost behavior.
- Prevent resize frame updates from activating a note; add passive restore regression assertion.
- Pending Windows CI and interactive cross-application verification.

## 2.4.0 — Unreleased
- Optional Windows startup and advanced text editor shortcuts.
- Dashboard categories, filters, bulk actions, duplicate detection and checklist progress.
- Local reminders, recurrence, snooze and native notifications.
- Custom note appearance and system theme matching.
- Verified daily snapshots, configurable retention and note import/export.
- Non-intrusive update checks, release notes and deferred update reminders.
- Explicit previous-version recovery for retained executables with a recorded SHA-256 digest; reject unrecorded and mismatched backups.
- Dashboard selection and filter reset fixes, reminder duplication/snooze safeguards and Unicode-safe truncation.
- Windows development-branch CI: build #146 passed 60-minute stress testing, 14,231 responsiveness probes, 26 UI assertions, storage and updater tests, and idle CPU measurement. Publication remains gated on interactive desktop and release approval.

## 2.3.9 — Unreleased
- Normal desktop window stacking with optional individual pinning; remove focus-based auto-hide.
- Restore visible notes on normal startup, save window geometry, restore compact dimensions, snap to monitor work-area edges and minimize placement overlap.
- State-aware toolbar labels, Ctrl+S, redo shortcuts, double-click collapse and multi-word search.
- Tabbed Appearance, Behavior and Updates settings; reset appearance and backup recovery.
- New automated desktop workflow assertions. Interactive desktop, mixed DPI and live update validation pending.

## 2.3.8 — Published
- Buffered creation preview painting and localized invalidation to address flicker.

## 2.3.7 — Published
- Distinct dark sticker palette and circular swatches with selection checkmark.
- Persistent filled favorite state.
- Correct settings persistence and focus-based temporary note hiding.
- Update consent dialog, persistent notification dot and verified install flow.
- Add palette and focus visibility regression checks.

## 2.3.6 — Published
- Buffer note painting and batch resize layout.
- Keep footer height fixed and distribute all eleven actions evenly.
- Forward hover events to toolbar tooltips and add hover highlights.
- Minimize dashboard after Show all.
- Remove redundant header ellipsis and full action menu; retain direct color, mood and animal selectors.
- Add automated resize geometry, tooltip registration and multi-note minimization checks.
- Retain note storage, existing checklists/tags, themes, update verification and rollback.
- Windows CI and desktop visual verification required before publication.

## 2.3.5 — Published
- Ctrl+A support, creation window refinements, yellow defaults, themed confirmation dialogs.

## 2.3.4 — Published
- Midnight Pastel, wrapped update dialogs, verified rollback-file cleanup.

## 2.3.3 — Published
- Light/Dark appearance setting and cozy updater dialogs.

## 2.3.2 — Published
- Eleven icon-only footer actions, rounded corners and centered creation/settings windows.

## 2.3.1 — Published
- Official standalone executable release and live updater verification.
