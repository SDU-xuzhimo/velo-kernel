# Velo

**English** | [简体中文](README.zh-CN.md)

Velo is a multi-platform messaging **kernel** built on the Chromium content
layer. All business logic — auth, signaling, chat, and file transfer — lives
in a platform-independent C++ core; Android is simply its first platform
shell, and a Windows client is planned.

> **Status:** personal, non-commercial project, under active development.
> See [Threat model](#threat-model) before judging it as production software.

## Overview

Velo embeds the Chromium **content layer** the way a browser does, then
builds a messaging stack on top of it:

- **Full content embedder** — browser-process bootstrap, multi-process
  sandboxed renderers, GPU process, DevTools remote debugging, and a
  minimal `WebContents` surface for in-app web views.
- **Invite-only accounts** — server-issued credentials, forced first-login
  password change, multi-device session management, and server-side
  revocation (WebSocket close code `4001` triggers a unified logout).
- **Real-time text messaging** — a single persistent WebSocket signaling
  channel with first-frame authentication, heartbeat with reconnect
  backoff, optimistic UI with server ACKs, per-channel sequence numbers,
  incremental history sync, and an offline outbox with idempotent resend.
- **Resumable file transfer** — chunked uploads with server-side offset
  resume; downloads with `Range`/`If-Range` continuation, SHA-256
  verification, and a size/TTL-bounded local cache that understands file
  *variants* (original / thumb / preview).
- **A platform-independent core** — business logic is not tied to any
  platform; the platform side handles only the basic UI and the
  platform-specific features it must.

## Architecture

```
velo/
├── app/            Application-level context
├── core/           Platform-independent kernel
│   ├── services/   Auth, signaling, event bus, transport interfaces
│   └── chromium/   Chromium-backed implementations: content embedder,
│                   HTTP / WebSocket / file transports
├── features/       Product features: room, messaging, upload, download
├── platform/       Android shell: UI, JNI bridge, SQLite stores, secure storage
└── observability/  Logging
```

The project avoids modifying the Chromium side wherever possible; any
required Chromium-side changes are kept as git patches under the velo
directory. Capabilities are injected as interfaces at startup. The same
C++ core is intended to serve a future Windows client.

## Requirements

Velo is **not a standalone repository** — it is a source tree that lives
inside a Chromium checkout:

| Item | Value |
|---|---|
| Chromium baseline | `145.0.7632.218` (`baseline/m145.0.7632.218`) |
| Baseline commit | `d864cf709544129e9a4f101247d08628a864dcc5` |
| Build tooling | Chromium `depot_tools` on PATH |
| Android SDK / NDK / JDK | provisioned by Chromium's `install-build-deps` |

## Getting the code

```bash
# Inside an existing Chromium checkout (src/ already synced to the baseline):
# Set up the Chromium checkout first — velo lives inside it.
git clone https://github.com/SDU-xuzhimo/velo-kernel.git <chromium>/src/velo
```

One small Chromium-side hook is required: a `group("velo")` entry appended
to the root `BUILD.gn` so that `//velo:velo_apk` is reachable from the GN
graph. Keep it on a local branch of your Chromium checkout; it never needs
to be pushed anywhere.

## Build

```bash
export PATH="<chromium>/depot_tools:$PATH"
cd <chromium>/src

gn gen out/velo-release \
  --args='target_os="android" target_cpu="arm64" is_debug=false dcheck_always_on=true'

autoninja -C out/velo-release velo_apk
```

A full first build takes hours; incremental builds of `velo/` code take
minutes. Build artifacts under `out/` are never committed.

## Install & run

```bash
# Install to a connected device/emulator:
<chromium>/src/velo/scripts/install-apk.sh

# Point the client at a local dev server:
adb reverse tcp:8787 tcp:8787
```

The app expects a Velo server speaking HTTP + WebSocket on port `8787`
(`/auth/*`, `/ws`, `/files/*`). The server is maintained in a separate
repository and is not part of this tree; the client's server address is
runtime-configurable (defaults to `127.0.0.1:8787` for local development).

## Documentation

Design notes and write-ups live in [`docs/`](docs/):

- [`docs/velo_discuss.html`](docs/velo_discuss.html) — original design discussion
- [`docs/learning/`](docs/learning/) — Android embedder, JNI, and network stack notes

## Threat model

Velo is a personal, non-commercial project; its current security boundaries
are:

- Messages are relayed through the server in plaintext over TLS — there is
  **no end-to-end encryption**.
- The local message database is not yet encrypted.
- Accounts are invite-only; password reset flows through the operator.

Do not use it for communications that need confidentiality from the server
operator.

## License

BSD-style, see [LICENSE](LICENSE). Copyright 2026 The Velo Authors.

Velo is an independent personal project and is not affiliated with or
endorsed by The Chromium Project.
