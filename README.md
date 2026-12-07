# Nioh 3 Cancel Mod

Lets a dodge, a Samurai deflect or a Ninja mist cancel the recovery of any
action. Toggle it in game with **F7**.

| Feature | `cancel.ini` key | Default |
|---|---|---|
| Dodge cancels any action's recovery (Samurai and Ninja) | `dodge` | on |
| Samurai L1 deflect / Ninja R1 mist cancels any action's recovery | `mist` | on |

The deflect and mist arts keep their own timing window: the mod changes what
they can cancel, not when they can be used.

## Install

1. Copy `dinput8.dll` and `cancel.ini` into the game folder, next to
   `Nioh3.exe` (Steam: right-click Nioh 3 > Manage > Browse local files).
2. Start the game and press **F7** to turn the cancels on. Press it again to
   turn them off.

To uninstall, delete both files.

While the cancels are off, the game runs its own unchanged logic. If a game
update moves the code the mod looks for, it patches nothing, the game runs
normally, and `cancel_mod.log` says the patch sites were not found.

**Already using another `dinput8.dll` mod?** Only one file can have that
name. This mod does not chain-load other proxies.

## Settings (`cancel.ini`)

| Key | Default | Meaning |
|---|---|---|
| `dodge` | 1 | Dodge cancel |
| `mist` | 1 | Deflect / mist cancel |
| `block` | 0 | Also allow the ki pulse state. Not recommended: it fires a ki pulse after every attack |
| `hotkey_vk` | 118 | Toggle key as a [virtual-key code](https://learn.microsoft.com/windows/win32/inputdev/virtual-key-codes) (118 = F7). 0 = always on |
| `enabled_at_start` | 0 | 1 = cancels on from launch |
| `debug` | 0 | 1 = log how often each cancel fired, every 10 s |

The log is written next to the dll, or to `%TEMP%` if the game folder is
read-only.

## Compatibility

Built for the Steam PC version of Nioh 3. The patch sites are found by
signature at startup, not by fixed address, so the mod usually survives game
patches. To check a new game version offline, run `scanner_test.exe` on a
SteamStub-unpacked copy of `Nioh3.exe` (for example made with Steamless); the
exe as shipped is encrypted and always fails the scan.

## How it works

The game imports `DirectInput8Create` from `dinput8.dll`, so Windows loads
this file first; every export is forwarded to the real
`System32\dinput8.dll`. A background thread waits until the game's code has
been decrypted in memory, then locates two checks in the action system:

- **Gate 1** asks whether a candidate action may cancel the current one. When
  the candidate is a dodge (`0x41A`) or the deflect/mist art (`0x6A2`), the
  stub answers yes; otherwise it calls the original check.
- **Gate 2** is a second test the deflect/mist art must pass. The stub forces
  it for `0x6A2` and replicates the original comparison for everything else.

Each site is overwritten with a 5-byte jump to a small thunk, which jumps to
the stubs in `src/stubs.asm`. The scanner refuses to patch if it finds the
signature zero times or more than once, and the installer checks the bytes it
is about to overwrite.

## Build

Needs the Visual Studio C++ build tools (for `ml64`) and either `clang-cl`
(default) or MSVC `cl` (`set CC=cl`).

```
build.bat
```

Output: `dist\dinput8.dll` and `dist\cancel.ini`. Tests:

- `obj\scanner_test.exe <unpacked Nioh3.exe>`: finds the patch sites in a
  SteamStub-unpacked executable on disk.
- `obj\load_test.exe`: loads the dll into a plain process and checks that it
  starts and stays passive.
## License

MIT, see [LICENSE](LICENSE).
