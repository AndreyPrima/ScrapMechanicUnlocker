# SM Unlocker

A small, native C11 tool to unlock all **252** Scrap Mechanic outfits on Linux (GTK 3) and Windows (Win32).

![SM Unlocker on Linux](assets/screenshot.png)

## Features

- **Unlocks all 252 outfits** with a valid header, sorted UUID table, and IEEE 802.3 CRC32 for your SteamID64.
- **Auto-detection** of `User_<id>/unlock` across Windows and Linux (Proton, Snap, Flatpak, `STEAM_COMPAT_DATA_PATH`, and native paths). When multiple accounts are found, it opens the most recently modified file.
- **Safe writes & one-time backup**: creates `unlock.bak` once (without overwriting an existing backup) and replaces `unlock` atomically via temp file + sync + rename, preserving file permissions on Linux.
- **One-click restore** from `unlock.bak`.
- **Remembers last directory** in `~/.config/smunlocker/` (or `$XDG_CONFIG_HOME/smunlocker/`) on Linux and `%APPDATA%\smunlocker\` on Windows.
- **Native UIs**: progress bar on Linux; system-aware Dark/Light theme toggle on Windows.

## Download

Grab prebuilt binaries and checksums from the **Releases** page:

- `sm-unlocker-linux`
- `sm-unlocker-windows.exe`
- `sha256sums.txt`

On Linux:

```bash
sha256sum -c sha256sums.txt --ignore-missing
chmod +x sm-unlocker-linux
./sm-unlocker-linux
```

## Usage

1. **Close Scrap Mechanic** before making changes.
2. Launch SM Unlocker. It attempts to find your `User_<id>/unlock` file automatically.
3. If needed, click **Browse…** (or paste a path and press `Enter`). The target file is literally named `unlock` with no extension.
4. Click **Unlock all (252)** to apply. A backup is saved as `unlock.bak` next to the file.
5. Click **Restore .bak** anytime to revert.

### Default save locations

- **Windows:** `%APPDATA%\Axolot Games\Scrap Mechanic\User\User_<SteamID64>\unlock`
- **Linux (Proton):** `<SteamRoot>/steamapps/compatdata/387990/pfx/drive_c/users/steamuser/AppData/Roaming/Axolot Games/Scrap Mechanic/User/User_<SteamID64>\unlock`  
  Checked roots: `~/.steam/steam`, `~/.steam/debian-installation`, `~/.local/share/Steam`, `~/.steam/root`, `~/snap/steam/common/.local/share/Steam`, `~/.var/app/com.valvesoftware.Steam/data/Steam`, and `$STEAM_COMPAT_DATA_PATH`.

## Build from source

Install dependencies (Debian/Ubuntu):

```bash
sudo apt-get update
sudo apt-get install -y build-essential pkg-config libgtk-3-dev gcc-mingw-w64
```

Build and run tests:

```bash
make test       # unit tests (includes golden-file parity)
make asan       # unit tests with ASan + UBSan
make linux      # builds ./sm-unlocker-linux
make windows    # cross-compiles ./sm-unlocker-windows.exe
make clean      # removes compiled binaries
```

## License

MIT — see [LICENSE](LICENSE).
