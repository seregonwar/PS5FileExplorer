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

## Implemented integration

### 1. RNPS decrypt hook (in-memory bundle patch)

`src/rnps_hook.cpp` redirects the RNPS verify/decrypt call in the `SceShellUI`
process without touching execute-only code pages:

- `libNativeExtensions` imports `t8toeP54Mx8` from `libSceRnpsBundle` through a
  PLT GOT slot. The ShellUI module resolves both module bases with
  `kernel_dynlib_handle` / `kernel_dynlib_mapbase_addr`, parses the running
  firmware's `/system_ex/common_ex/lib/libNativeExtensions.sprx` and
  `libSceRnpsBundle.sprx` ELF dynamic tables (`src/elf_symbols.cpp`) to find the
  exact GOT slot and export virtual addresses for that firmware build, makes
  the GOT data page writable if necessary, and writes the hook address into the
  slot.
- The hook forwards the full 6-argument `t8toeP54Mx8` call to the original
  `libSceRnpsBundle` export address (the GOT slot may still hold the
  lazy-binding PLT stub, so the export is called directly), then patches the
  decrypted bundle before returning to `libNativeExtensions`.
- PS5 module text is execute-only (`xotext`); reading or detouring it causes a
  `SYSTEM_XO_VIOLATION`. The GOT slot lives in the module's writable data
  segment instead.
- If a module is not loaded yet, the payload main loop retries installation
  every 500 ms.

After the original ioctl returns success, `src/rnps_patch.cpp` inspects the
decrypted bundle. For NPXS40008 (FW 13.60 Hermes bytecode v89, source hash
`4f1ae4b6786cc96646e14eec923d09c3c031e980`) it patches the bundle in place:

- Top-level categories array lives in Hermes function `#6486` (module `495`,
  array length 13). The patch changes the array length to 14, appends three
  strings (`id_fileexplorer`, `File Explorer`, `fileexplorer`), grows function
  `#6486` bytecode from 657 to 734 bytes, and inserts the 14th item targeting
  `screenNames.DebugSettingsScreen` with `icon: 'storage'`.
- The new item is built with the same `PutOwnByVal` at array index 13 before
  the module's final `PutById ... 'default'`.
- HBC section offsets are shifted: +56 bytes for string kinds/table/storage,
  +77 bytes for bytecode growth, +3 bytes alignment padding before the
  function-info tail = **+136 bytes** total HBC size (4,956,864 -> 4,957,000).
  All function headers (including the two overflowed large headers) and
  `debugInfoOffset` are updated, and the Hermes SHA-1 footer is recomputed.
- The RNPS header fields `0x20`/`0x24` (HBC length) and `0x28` (trailing
  signature offset) are updated, the 0x180-byte trailing signature is shifted
  by +136 bytes, and the new total is 4,960,248 bytes. The runtime decrypt
  buffer has capacity for the original encrypted file (5,163,328 bytes), so the
  growth fits; a capacity check rejects anything smaller.
- Patch validation checks all expected counts/layout offsets and builds the new
  HBC in a temporary buffer first, so unrelated RNPS bundles (for example
  HomeUI `NPXS40002`) are never modified.

### 2. Native UI routing

- When the top-level **File Explorer** item opens `DebugSettingsScreen`, the
  native DebugSettings plugin requests its root manifest resource
  `Sce.Vsh.ShellUI.Legacy.src.Sce.Vsh.ShellUI.Settings.Plugins.DebugSettings.data.debug_settings.xml`.
  `GetManifestResourceStream_Hook` serves the generated explorer root XML for
  that resource instead of the stock menu.
- The explorer root includes a **Debug Settings** link pointing to
  `DebugSettings/data/fileexplorer_debug_settings.xml`; that custom resource
  returns the stock (plus File Explorer link) Debug Settings XML from
  `debug_settings_modified_xml()`.
- Custom folder/file pages continue to be served under
  `DebugSettings.data.fileexplorer_node_<token>.xml` and
  `DebugSettings.data.fileexplorer_file_<token>.xml`, with
  `DebugSettings.Plugin.GetHandler` returning the generic `SettingsHandler`
  for IDs beginning with `id_fileexplorer`.

## On-console verification checklist

1. Launch `build/PS5FileExplorer.elf`; check `/user/data/PS5FileExplorer.log`:
   - `rnps: hooked libNativeExtensions t8toeP54Mx8 GOT slot ... slot_va=... export_va=... file_slot=1 file_export=1`
   - `file_slot=0` / `file_export=0` means the ELF symbol lookup failed
     and static FW 13.60 offsets were used as fallback.
   - if a module was not loaded yet: `rnps: waiting for ...` followed by the
     hook line when it appears.
2. Open Settings once (fresh after payload launch). Log should show:
   - `rnps: patched Settings bundle (capacity=..., new_total=4960248)`
   - or `rnps: decrypt hook hit (...)` if the header fields did not match the
     FW 13.60 layout.
3. The categories list should show **File Explorer** as the 14th entry. Opening
   it should display the File Explorer root page with `/data`, `/mnt`, `/` and
   `/system_ex` shortcuts plus the **Debug Settings** link.
4. If the entry does not appear, check the decrypt hook log lines and whether
   `DebugSettingsScreen` opened the explorer root; also ensure Settings was
   fully closed/reopened after the hook was installed (the bundle is decrypted
   when the RN app starts).

## Useful facts

- Top-level Settings is **not** in the 60 manifest resources of
  `Sce.Vsh.ShellUI.Legacy.dll.sprx`; those only cover plugins (DebugSettings,
  PkgInstaller, Addcontent, Peripherals, Network).
- `Sce.Vsh.ShellUI.Legacy.dll.sprx` contains `SettingsApplicationUI3` with
  `StartSettingsPage`, `StartDebugSettings`, `GetPlugin`, etc.
- The dynamic Redux action `enableDebugSettings` also targets
  `screenNames.DebugSettingsScreen` with a literal label (`★Debug Settings`),
  confirming literal labels and that screen target are supported.
- Do not overwrite `NPXS40008` on disk: the bundle is encrypted/signed by
  RNPS. Work in memory after decryption.
