# Top-level Settings entry (NPXS40008)

## What the screenshot shows

The main **Impostazioni** screen (categories: Guida e suggerimenti,
Accessibilità, Rete, Utenti e account, Famiglia e filtro contenuti, Sistema,
Memoria di archiviazione, Audio, Schermo e video) is rendered by the
`rnps-settings` React Native app:

- `system_ex_b/rnps/apps/NPXS40008/manifest.json`
  - `applicationName: rnps-settings`
  - `titleId: NPXS40008`
  - `jsBackend: HERMES`
- `system_ex_b/rnps/apps/NPXS40008/application.ps.bundle` (5,163,328 bytes on
  FW 13.60) starts with magic `RNPSHEDR` and is encrypted (high entropy from
  the header onward). It is decrypted at runtime through `/dev/rnps` ioctl
  `0xC0105203` (the same mechanism documented by `decrypt_rnps` and used by
  Ghostcontrol for NPXS40002 HomeUI).

The native Mono Settings stack in `Sce.Vsh.ShellUI.Legacy.dll.sprx`
(`DebugSettings`, `PkgInstallerUI3`, etc.) is still used for **sub-pages**
such as Debug Settings and Package Installer, but the top-level list itself is
in the RN app.

## Current milestone

`PS5FileExplorer` already implements the explorer in native Settings pages and
injects an entry into **Debug Settings > File Explorer** (stock
`DebugSettings.data.debug_settings.xml` + our `DebugSettings.data.fileexplorer*.xml`
resources and a generic `SettingsHandler`).

## Next step: top-level RN Settings entry

1. Run `build/RnpsDump.elf` on the console to decrypt
   `/system_ex/rnps/apps/NPX40008/application.ps.bundle` to
   `/data/rnps_dump/NPXS40008.dec` (and write `rnps_dump.log`).
2. Copy `NPXS40008.dec` to the PC (FTP, zftpd, etc.) for offline analysis:
   - identify the Hermes bytecode version and the top-level Settings list
     component/source;
   - determine how a category item is represented (title/icon/route) and how
     the RN app opens native Settings pages;
3. Implement the RN-side integration in the ShellUI module:
   - hook the RNPS bundle decryption path (ioctl `0xC0105203`) or the RN
     loader, patch the decrypted bundle in memory (fixed-size Hermes bytecode
     edits only, recomputing any checksum required by the bundle format;
   - or hook the React Native bridge/native module that lists or opens
     Settings pages.
4. Reload the Settings app (or trigger its scene reload) after the hook is
   installed; never kill/restart `SceShellUI`.

## Useful facts

- Top-level Settings is **not** in the 60 manifest resources of
  `Sce.Vsh.ShellUI.Legacy.dll.sprx`; those only cover plugins (DebugSettings,
  PkgInstaller, Addcontent, Peripherals, Network).
- `Sce.Vsh.ShellUI.Legacy.dll.sprx` contains `SettingsApplicationUI3` with
  `StartSettingsPage`, `StartDebugSettings`, `GetPlugin`, etc.; useful if we
  need to navigate from our page or open a native Settings page.
- Do not overwrite `NPXS40008` on disk: the bundle is encrypted/signed by
  RNPS. Work in memory after decryption.
