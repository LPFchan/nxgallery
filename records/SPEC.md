# NX Gallery Spec

- Project: NX Gallery
- Project id: `nxgallery`
- Operator: LPFchan
- Last updated: 2026-12-26
- Related decisions: DEC-20260717-001

## Thesis

Provide a stock-Album-inspired Nintendo Switch homebrew gallery that lets the operator browse captures and explicitly share one capture or an ordered selection to one Telegram destination through a bot. Multi-select delivery can send captures in sequential Bot API batches of up to ten or losslessly merge an eligible video-only selection into one MP4.

## Core capabilities

- Read captures from `sdmc:/Nintendo/Album` without modifying them.
- Render a controller-first, touch-capable Plutonium grid, viewer, chat picker, and upload list localized automatically to the console's Horizon system language across all 13 supported Switch languages (including localized date headers, user-facing notices, and the LAN setup page).
- Discover Bot API chats from pending updates, merge configured chats, and persist credential-free chat metadata.
- Play MP4 captures in-app with AAC audio, pause/resume, progress, and left-stick seeking while D-pad navigation continues to change captures.
- Upload only after the operator selects both media and destination; multi-select uploads preserve order and use sequential Bot API requests containing no more than ten captures each.
- Queue confirmed shares and send them one at a time in the background while browsing, playback, and further sharing stay available. A failed share stays in the queue for an explicit retry that skips batches already delivered, and later shares continue.
- Losslessly merge two or more compatible selected videos into one MP4 when their combined size fits a conservative 48 MiB Telegram upload budget; retain separate delivery as the default.
- Check stable GitHub releases silently and expose an operator-triggered in-app update only when a newer version is available.

## Invariants

- Bot tokens may be read from `/switch/nxgallery/telegram-bot.conf` or the sibling NX Torrent configuration at `/switch/nxtorrent/telegram-bot.conf`; they are never compiled, logged, cached, or packaged.
- TLS peer and host verification remain enabled with the reviewed CA bundle.
- Release updates require the expected public-repository URL, exact NRO asset name, GitHub-provided SHA-256 digest, and a structurally valid NRO before installation.
- Album access is read-only.
- TDLib enters the production boundary only if account-wide chat/history features become required.

## Non-goals for the current slice

- Editing or deleting captures.
- Capture trimming or transcoding.
- Telegram user-account login or complete historical chat enumeration.
