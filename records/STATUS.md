# NX Gallery Status

## Snapshot

- Last updated: 2026-12-26
- Overall posture: `active`
- Current focus: release 0.2.1 and physical Switch validation of localization (all 13 Horizon languages), the upload queue, video duration badges, lossless video merging, audio playback, large-selection batching, progressive startup, bot onboarding, cached chat UX, and transfer progress
- Highest-priority blocker: none for SD enumeration, networking, or Telegram photo/video delivery
- Next operator decision needed: whether user-account TDLib login is acceptable for exhaustive Telegram chat enumeration
- Related decisions: DEC-20260717-001

## Current state

The repo-template v1.1.5 operating model is installed. The GitHub repository is public. The portable album, navigation, configuration, and release-version core passes host tests. Production and emulator-automation Plutonium/libnx builds link successfully on `grimoire` through `scripts/switch-docker.sh`. Production builds check the latest stable GitHub release silently at startup and show a bottom-left Minus Update action only for a newer semantic version; installation remains an explicit Minus/touch action, reports byte progress in a dimmed panel, and verifies the GitHub SHA-256 digest plus NRO structure before swapping the launched executable. Telegram uploads run from a background queue: confirming a destination returns to the grid or viewer, a status line there reports progress, and the R-button Uploads list cancels, removes, or retries individual shares. The queue lasts for the session and is not restored after exit. Runtime configuration stays outside Git. Grid video badges show durations read from each movie's MP4 header after the album scan. The queue and the duration scan pass host tests but await physical-device validation. UI copy, date group headers, user-facing status/error notices, and the LAN QR setup page are localized across all 13 Horizon system languages (`en`, `ja`, `ko`, `zh-Hans`, `zh-Hant`, `fr`, `de`, `it`, `es`, `nl`, `pt-PT`, `pt-BR`, `ru`), automatically following `setGetSystemLanguage()`, loading Horizon's Simplified or Traditional Chinese shared fonts on demand, and clipping UTF-8 labels by visual column width. NX Gallery accepts its own bot configuration or reuses the token in NX Torrent's configuration. Missing credentials open full-screen QR onboarding, while Bot Setup remains available from the Telegram share sheet. Interactive album enumeration begins after the first UI shell is loaded and thumbnails fill one at a time with a short fade; this startup presentation awaits physical-device validation. The grid supports direct X-button sharing and uncapped Plus-button multi-select. Ordered selections are sent sequentially in Bot API batches of up to ten, and stop on the first failure or cancellation; the selection clears once queued, and a retry resumes with the captures not yet delivered. Eligible video-only selections can also be losslessly remuxed in order into one streamable MP4 under a 48 MiB ceiling before upload; separate delivery remains the picker default. The temporary merge output is removed after upload, cancellation, or failure. Grid diagnostic chrome and routine chat-refresh/type labels are absent from the operator-facing UI. Chat destinations load from memory immediately while a single launch-time Bot API refresh updates the cache in the background.

Ryujinx 1.3.3 now passes the photo-delivery pre-hardware gate: the production NRO
loads its embedded ASET/NACP, renders two virtual-SD fixtures at about 60 FPS,
discovers the operator's private bot chat, and completes a real `sendPhoto`
through the NX Gallery picker. The result screen confirms delivery. The picker
also loads the Switch Korean shared font, preserves UTF-8 boundaries while
clipping, and renders its rows, buttons, and controller hints without overlap.
Chat-cache writes now use an explicit `sdmc:/` path and report failures instead
of silently claiming success. The packaged example no longer supplies a fake
destination. Albums exceeding 5,000 supported files are fully ordered before
the newest 5,000 are retained. Ryujinx confirms that refresh rewrites the cache
and that both the discovered private chat and its Korean title survive a cold
app relaunch.

The self-updater passes an end-to-end Ryujinx 1.3.3 release-chain check. A
current-code build identified as v0.1.0 discovered the published v0.1.1 release,
downloaded it with visible byte progress, verified its GitHub digest and NRO
shape, atomically replaced the launched NRO, and preserved the exact v0.1.0
bytes as `.previous`. A cold relaunch loaded NX Gallery v0.1.1. Vision review
also confirms that the bottom-left Minus Update affordance matches the A, X,
and Plus controller hints and that update installation uses a dimmed,
rising progress panel with a cyan bar.

Hardware validation is now self-driving: nxlink `--probe` diagnostics cover SD
enumeration, destination refresh, photo delivery, and MP4 delivery, ending in a
machine-readable summary without requiring the operator to inspect or relay UI
state. The probe also queries Horizon's NAND and SD Album Accessor stores and
persists native exception context for post-crash diagnosis.

The first hardware inventory proved that Horizon exposes 107 SD captures and
one NAND capture through `caps:a`, while raw `sdmc:/Nintendo/Album` traversal
returns no media in the homebrew launch context. The Switch runtime now uses
Album Accessor enumeration and lazily materializes selected photos or MP4
streams for rendering and Bot API upload.

The physical Switch probe now passes end to end. It enumerated 68 photos and 40
videos from 107 SD plus one NAND Album Accessor entry, authenticated its ephemeral
credential channel, resolved two saved destinations, and delivered one real
photo plus one real MP4 through Telegram. The harness treats any missing phase
as a nonzero failure and the operator independently observed both deliveries.
Telegram confirmed the uploaded MP4 as 1280x720 and the operator confirmed its
16:9 aspect ratio. Album Accessor video thumbnails and FFmpeg-backed playback
are built. The player uses the file protocol explicitly, the Album Accessor
materializer honors short reads, and a fresh cache generation prevents reuse of
older malformed files.

Ryujinx 1.3.3 now passes real H.264/AAC playback.
The emulator AudioRenderer ran against an AAC-enabled Switch FFmpeg build, and
an OpenAL wave capture contained the fixture's expected non-silent 1 kHz signal.
The build rejects playback prefixes that omit the AAC decoder. Video playback
accepts five-second left-stick seeks while D-pad left/right remains capture
navigation. Audio output and pause/resume still await physical-device validation.

Physical applet-mode testing on firmware 22.5.0 reproduced an allocation crash
after repeated video navigation and seeking. Constrained applet playback now
keeps one decoded video frame queued, reuses decoded RGBA and audio buffers plus
the SDL texture allocation across clips, and contains allocation or worker
exceptions inside the player. Retained texture contents remain hidden until the
next clip uploads its first frame. The operator confirmed that the crash and the
stale-frame navigation regression no longer reproduce on hardware.

## Active tracks

### Device validation

- Status: `physical Switch photo and video delivery passed`
- Goal: verify album visibility, thumbnail decoding, controller flow, chat refresh, and real photo/video delivery on Horizon.
- Exit criteria: met; one photo and one capture arrived from physical Switch hardware in a saved destination.
- Risk: interactive hardware UI behavior and chat-cache persistence remain less automated than backend delivery.

### Product completeness

- Status: `applet playback navigation and seeking validated; remaining interactive hardware validation pending`
- Goal: validate progressive thumbnail loading, bot onboarding, playback audio/pause/resume, lossless merged-video delivery, large-selection transfer progress, cached chat opening, and the update action on hardware.
- Dependency: successful physical-device share validation.
