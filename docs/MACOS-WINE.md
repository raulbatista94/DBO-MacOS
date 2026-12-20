# Running OpenDBO on macOS (client under Wine, servers in Docker)

This follows the Windows guide in [README.md](../README.md#getting-started), adapted to a Mac (tested on
Apple Silicon, macOS 26, Wine 11 from Homebrew):

| Part | How it runs on the Mac |
|---|---|
| Game client (`Client.exe`, x64) | Under Wine, in its own prefix (`~/.wine-opendbo`). x64 Windows code runs through Rosetta 2. |
| Building `Client.exe` | Once, in a Windows VM (Parallels), with `scripts/windows/build-client.ps1`. MSVC/MSBuild do not run under Wine on macOS (msvc-wine is Linux-only and has no MSBuild). |
| Servers + MariaDB | The Linux build in Docker ([LINUX-SERVER.md](LINUX-SERVER.md)), in a Colima VM. The images are x86-64 and run through Rosetta. |

All scripts are in `scripts/macos/` and can be re-run safely.

## 1. Install the tools

```sh
brew install --cask wine-stable        # or any Wine 9+ build with 64-bit support
brew install unar colima docker docker-compose docker-buildx
```

Tell the Docker CLI where Homebrew put the compose/buildx plugins, in `~/.docker/config.json`:

```json
{ "cliPluginsExtraDirs": ["/opt/homebrew/lib/docker/cli-plugins"] }
```

## 2. Download the game and 3rd-party files

```sh
scripts/macos/fetch-downloads.sh
```

The files go into `../downloads` (next to `OpenDBO-Core`; set `DOWNLOADS_DIR` to change it): the Base
Client (3 RAR parts), a shallow clone of OpenDBO-Assets, and from OpenDBO-3rdParty the GFx SDK 3.3
(extracted to `downloads/gfx`), the DirectX SDK June 2010, `vcredist_x64.exe` and the VS 2019 bootstrapper.

## 3. Set up Wine and the client files

```sh
scripts/macos/wine-setup.sh
scripts/macos/install-client-files.sh
```

`wine-setup.sh` creates the prefix, sets Windows 10, installs the VC++ runtime, and makes `Client.exe` use
Wine's own `d3d9` instead of the `d3d9.dll` in `DboClient/DragonBall`. That file is DXVK, which needs Vulkan
features MoltenVK lacks on macOS. The override is per-application (`AppDefaults\Client.exe`), so the file
stays as it is for Windows. To try DXVK anyway: `scripts/macos/wine-setup.sh --dxvk`.

`install-client-files.sh` extracts the Base Client into `DboClient/DragonBall` and lays the newer
OpenDBO-Assets files over it. Files tracked in git there are not overwritten.

- The Base Client's own `Client.exe` is a 32-bit build from 2020, older than this repository. It is kept as
  `Client_base_x86.exe`, not as `Client.exe`. Build the current client in step 4.
- A 32-bit DLL from the archives never replaces an x64 DLL that the build put there, such as `fmod.dll`.

## 4. Build Client.exe in the Windows VM

1. Share the folder that holds `OpenDBO-Core` and `downloads` with the VM. With Parallels:

   ```sh
   prlctl set "Windows 11" --shf-host on --shf-host-add OpenDBO --path ~/Projects/DBO
   ```

   In Windows it appears as `\\Mac\OpenDBO`.

2. In the VM, open PowerShell **as administrator** and run:

   ```powershell
   powershell -ExecutionPolicy Bypass -File \\Mac\OpenDBO\OpenDBO-Core\scripts\windows\build-client.ps1
   ```

The script does steps 1–14 of the README client guide without the IDE:

- installs VS 2019 (C++ desktop and game development, MFC, v142) and the DirectX SDK, if missing;
- copies the GFx SDK to `C:\OpenDBO\GFx SDK 3.3` and sets `GFXSDK_DIR`;
- builds libjpeg Release|x64 with v142;
- mirrors the sources to `C:\OpenDBO\OpenDBO-Core` and builds the solution target `Dbo\Client` (Release|x64);
- copies `Client.exe` and its DLLs back to `DboClient/DragonBall` on the Mac.

Building only `Dbo\Client` replaces README step 11 (unloading the tool projects). Use `-Rebuild` for a
clean rebuild, and `-SkipInstall` to fail instead of installing anything.

On Windows 11 on Arm (Parallels on Apple Silicon), Visual Studio 2019 runs under x64 emulation. That is
slower but builds the same x64 binaries.

## 5. Start the servers

```sh
scripts/macos/servers.sh up       # first run: builds the image (several minutes under Rosetta)
scripts/macos/servers.sh seed     # optional: GM accounts admin1..admin12, password "password"
```

The first `up` creates `docker/.env` (gitignored) with random database passwords and starts a Colima VM
named `opendbo`: Apple Virtualization with Rosetta, 6 CPUs, 10 GB RAM. Change these with `COLIMA_CPU`,
`COLIMA_MEMORY` and `COLIMA_DISK`. It then starts MariaDB, the six servers and game channels 0 and 9.

Ports 20200 (auth), 20300 (char), 20400 (chat), 30000 and 30009 (game) are published on the Mac's
localhost, which is where the client connects (`ConfigOptions.xml` uses `localhost`).

Other commands: `status`, `logs [service]`, `down`, `stop-vm`.

## 6. Play

```sh
scripts/macos/run-client.sh
```

With Wine logs, for debugging: `WINEDEBUG=+loaddll,+seh scripts/macos/run-client.sh`.

## Troubleshooting

- **The client cannot find a DLL, or reports a "bad image".** An x64 `Client.exe` needs x64 DLLs. Run
  `file DboClient/DragonBall/*.dll`. The DLLs it imports must say `PE32+`. They come from the VM build
  (step 4), not from the 32-bit Base Client.
- **Black screen or D3D errors.** Check that the override is set:
  `WINEPREFIX=~/.wine-opendbo wine reg query 'HKCU\Software\Wine\AppDefaults\Client.exe\DllOverrides'`
  should show `d3d9 REG_SZ builtin`.
- **Server image fails to compile with `no known conversion from 'const wchar_t[...]' to 'const WCHAR *'`.**
  New code used `L"..."` or `wchar_t`. Run `python3 scripts/linux/fix-wide-literals.py`, which rewrites it
  to `NTL_W("...")` / `WCHAR` (identical tokens on Windows). Revert anything it changes inside `#if defined(_WIN32)`
  blocks or in third-party headers (such as `msxml2.h`).
- **Black 3D screens, with `E5030 Unknown modifier "asm"` or `E5033 Unknown target profile '__fx_2_0__'`
  in `DboClient/DragonBall/dbolog.txt`.** Wine's built-in D3DX and shader compiler cannot build the client's
  effects. `scripts/macos/wine-setup.sh` installs Microsoft's `d3dx9_43` and `d3dcompiler_43` with
  winetricks; rerun it if either is missing.
- **Black screen after "Start game", with `DST_LOBBY_NO_RELPY_SERVER` repeating in `dbolog.txt`.** The game
  servers never reconnect to a restarted query server, so they cannot load the character. Restart them:
  `docker compose -f docker/compose.yaml --env-file docker/.env --profile ch9 restart game-ch0 game-ch9`
  (`scripts/macos/servers.sh seed` already does this). The same restart clears a stale session
  (`ALREADY EXIST` in the game server log) left when the client is closed while entering the game.
- **GM commands.** Commands are typed in chat starting with `@` (see `DboServer/Server/GameServer/gm.cpp`).
  An account needs `admin` and `is_gm` in `dbo_acc.accounts` (10 for everything) and its characters
  `game_master = 1` in `dbo_char.characters`; restart query (and then the game servers) and log in again.
