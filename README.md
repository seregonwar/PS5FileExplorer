# PS5FileExplorer

[![License](https://img.shields.io/github/license/seregonwar/PS5FileExplorer?style=for-the-badge&logo=gnu&label=license)](LICENSE)
![Platform](https://img.shields.io/badge/platform-PS5-003791?style=for-the-badge&logo=playstation&logoColor=white)

A PS5 payload that adds a **File Explorer** to the Settings UI and gives full
access to the console filesystem: System partitions, internal storage (`/data`)
and external storage (`/mnt` / USB drives).

> Status: development (`v0.1.0`). The explorer is implemented in native
> Settings pages and a top-level **File Explorer** entry is injected into the
> React Native Settings app (`NPXS40008`). On-console verification of the
> top-level entry is pending; see [`docs/settings_rnps.md`](docs/settings_rnps.md).

## Features

- Top-level Settings entry: redirects the in-memory RNPS bundle decryption for
  the `rnps-settings` React Native app (`NPXS40008`) through the
  `libNativeExtensions` GOT slot and patches its Hermes bytecode to add
  **File Explorer** to the main categories list.
- Native Settings pages: generated XML served through the Mono
  `GetManifestResourceStream` / `DebugSettings.Plugin.GetHandler` hooks used by
  the native settings framework. Selecting the top-level entry opens the
  explorer root directly, with a link to the stock **Debug Settings** pages.
- Full filesystem browser: starts at `/` and provides shortcuts for `/data`,
  `/mnt`, `/system_ex`.
- External storage: browse `/mnt` and USB drives mounted by the system.
- File actions: Copy, Cut, Paste, Delete (with confirmation) and recursive
  directory copy/move.
- Privileged filesystem service runs in the payload process (`file system`
  access, outside the ShellUI sandbox) and talks to the ShellUI module over a
  token-authenticated loopback TCP channel.
- Startup toast and log at `/user/data/PS5FileExplorer.log`.

## Repository layout

```
src/          ShellUI module: hooks, RNPS patch, XML pages, IPC client
launcher/     Self-injecting launcher + filesystem service
tools/        RnpsDump.elf helper (decrypts NPXS40008 Settings bundle)
third_party/  onion_detour and onion_inject (derived from OnionHEN)
docs/         Analysis notes and roadmap
build.ps1     Builds all ELFs
```

## Build

Requirements: PS5 Payload SDK (`PS5_PAYLOAD_SDK` or default path) and
LLVM/Clang.

```powershell
pwsh -NoProfile -File .\build.ps1
```

Outputs:

```
build\PS5FileExplorer.elf          launcher + filesystem service (send to elfldr)
build\PS5FileExplorerShellUI.elf   ShellUI module (embedded, or inject separately)
build\RnpsDump.elf                 helper payload to decrypt NPXS40008 bundle
```

## Usage

1. Send `PS5FileExplorer.elf` to `elfldr` as a normal payload. Keep the payload
   process alive: it injects the module into `SceShellUI` and then serves the
   filesystem IPC service.
2. Check the toast `PS5FileExplorer v0.1.0 - by Seregon` and
   `/user/data/PS5FileExplorer.log`. The log should show the RNPS GOT hook
   installation and, when Settings opens, `rnps: patched Settings bundle`.
3. Open **Settings** and select the new **File Explorer** category (top of the
   categories list). The explorer root opens directly; the **Debug Settings**
   link at the bottom opens the stock Debug Settings menu.
4. Browse `/` (entire system), `/data` (internal) and `/mnt` (external/USB).
5. Select a folder or file to open its action page (Copy, Cut, Delete, etc.).

### RnpsDump helper

The top-level **Impostazioni** screen is the `rnps-settings` React Native app
(`NPXS40008`). Its `application.ps.bundle` is an encrypted RNPS Hermes bundle.
`RnpsDump.elf` decrypts it on-console using the `/dev/rnps` ioctl
`0xC0105203` and writes `/data/rnps_dump/NPXS40008.dec` for offline analysis of
the top-level menu (see `docs/settings_rnps.md`).

Send `build\RnpsDump.elf` with `elfldr`, wait for the toast, then copy
`/data/rnps_dump/NPXS40008.dec` (and `rnps_dump.log`) to the PC.

## Notes and limits

- Writing to system partitions can brick the console. Top-level mount roots
  (`/`, `/data`, `/mnt`, `/system`, `/system_ex`, `/system_b`, `/user`, `/app0`,
  `/dev`) are protected from deletion, rename and move.
- The filesystem service only listens on loopback and requires the random token
  in `/user/data/ps5fileexplorer/ipc.token`.
- Rename, new folder (on-screen keyboard input), ZIP/UNZIP and progress are
  next milestones.

## Credits

- OnionHEN (`libonion_detour`, `libNineS`, `libonion_elfldr`): detour and
  injection techniques (GPL-3.0-or-later). See `LICENSE` and file headers.
- `zftpd` by SeregonWar (MIT): reference for PS5 payload filesystem access; its
  archive modules will be reused for ZIP support.
- `kdiff` for static analysis of PS5 firmware binaries.
