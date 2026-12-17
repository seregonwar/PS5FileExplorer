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

`src/rnps_hook.cpp` installs detours in the `SceShellUI` process on the RNPS
decrypt wrappers that call `/dev/rnps` ioctl `0xC0105203`:

- `libSceRnpsBundle` (`sub_6f80`, offset `0x6f80` in FW 13.60) — used by
  `libNativeExtensions` `FileJSBundleLoader` through its `t8toeP54Mx8` import.
- `libNativeExtensions` (`sub_5e9c0`, offset `0x5e9c0` in FW 13.60) — the
  duplicate wrapper exported via `hP81Fkk27pg` for other bundle paths.

Module handles are found with `kernel_dynlib_handle(getpid(), ...)` and based
with `kernel_dynlib_mapbase_addr`; the function prologue is validated before
installing the detour. If a module is not loaded yet, the payload main loop
retries installation every 500 ms.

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
   - `rnps: hooked libSceRnpsBundle decrypt wrapper ...`
   - and/or `rnps: hooked libNativeExtensions decrypt wrapper ...`
   - if a module was not loaded yet: `rnps: waiting for ...` followed by a hook
     line when it appears.
2. Open Settings once (fresh after payload launch). Log should show:
   - `rnps: patched Settings bundle via ... (capacity=..., new_total=4960248)`
   - or `rnps: libSceRnpsBundle decrypt hook hit (...)` if the header fields did
     not match FW 13.60 layout.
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
