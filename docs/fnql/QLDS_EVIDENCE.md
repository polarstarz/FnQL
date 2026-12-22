# Linux dedicated server inventory

On 22 December 2026, two anonymous SteamCMD installations of Quake Live
Dedicated Server (QLDS, app 349090, build 1168250) produced the same
[binary inventory](QLDS_EVIDENCE.json). Each server's `baseq3/bin.pk3`
matched the desktop game's archive byte for byte. This first
[D0 check](DEDICATED_SERVER_REPLACEMENT.md#d0-qlds-evidence) covers the
files on disk. See the later [live session checks](STEAM_INTEROP.md) for
startup, authentication and pure play.

## Reproduce the comparison

Point the tool at an installed server, a desktop game, or both. It reads
fixed filenames, checks the ELF headers and hashes the two Linux modules
inside the archive without extracting them. It never starts a server,
loads a library, reads account settings or connects to Steam.

```sh
python3 scripts/ql_linux_inventory.py --qlds "$QLDS_ROOT" --retail "$QL_ROOT"
python3 -m unittest discover -s tests -p ql_linux_inventory_tests.py
```

Omit either option to inventory one installation. Exit 0 means the selected
files passed the layout checks. Exit 1 leaves a partial JSON report with
errors for missing or malformed inputs. With both roots, compare
`same_module_bytes` separately. A different build can have a valid layout
and different bytes. A missing comparison means at least one module could
not be checked. The report contains no absolute paths or raw file contents.

Schema 1 covers the two executables, their Steam API libraries and the
archive with its two Linux game modules. It caps each input at 8 MiB,
including each expanded module. It checks the ELF class, byte order,
machine, version, header size and type expected for this build.
The report identifies files for comparison. It cannot certify that a library
will load or that the server will accept a client.

## What the depot contains

| Target | Server | Steam API | Game module inside `bin.pk3` |
| --- | --- | --- | --- |
| i686 | `qzeroded.x86` | `libsteam_api.so` | `qagamei386.so` |
| AMD64 | `qzeroded.x64` | `linux64/libsteam_api.so` | `qagamex64.so` |

Both servers are little-endian ELF executables. Their respective launch
scripts select the install root and `linux64/` for library lookup. Each
directory also contains the matching `steamclient.so` and a
`libsteamwebrtc.so`. The install's `steam_appid.txt` names **282440**, the
game. Keep that identity separate from the SteamCMD download ID **349090**.
Neither architecture supplies Linux client game or UI modules. The only
client entries in the archive are `cgamex86.dll` and `uix86.dll`. There is
no ARM64 server module in this build.

These additional observations come from static inspection in Ubuntu 24.04.3
on AMD64 under WSL 2. Run the following from the QLDS directory.

```sh
for server in qzeroded.x86 qzeroded.x64; do
    readelf -dW "$server" | grep NEEDED
    nm -D --undefined-only "$server" | grep Steam
done
for api in libsteam_api.so linux64/libsteam_api.so; do
    nm -D --defined-only "$api" | grep Steam
done
```

* Each server lists `libsteam_api.so` as a direct dependency. All 11
  Steam imports from each server occur in its matching library. They cover
  callback registration, the GameServer lifecycle, networking, stats,
  utilities and UGC. Imports alone cannot establish call order or success.
  QLSRP's Steam loader record (round 485) describes the Windows imports
  separately. Neither Linux executable lists a direct `libzmq` dependency.
* Both binaries contain the names `sv_master`, `sv_setSteamAccount`,
  `sv_serverType`, `sv_tags`, `sv_mapPoolFile`, `zmq_stats_enable`,
  `zmq_rcon_enable` and `workshop.txt`. The server guide describes fetching
  listed items before startup finishes. Confirm registrations, file reads
  and download behavior on a running server before implementing that policy.

## Differences at the first inventory

These observations predate provider 0.3.4. See the [Linux server checks](LINUX_SERVER.md)
for the subsequent loader changes and live GameServer results.

| Boundary | Observation | Next check |
| --- | --- | --- |
| Installation | FnQL's `Sys_SteamPath` searches for the desktop game. `BuildSteamApiPath` appends the same filename to the root on both Linux architectures. | Decide how a dedicated host selects a QLDS root. Preserve explicit absolute overrides and reject wrong-architecture candidates without broadening library search. |
| Provider | FnQL expects `libfnql_steam.so`. The private provider's Linux build produces `fnql_steam.so`. | Align staging and the loader. Verify the exported entry point, ABI and missing-library fallback on each target. |
| Game module | FnQL supports the retail `qagamex64.so` alias for the game slot. The platform-specific client package lookup still follows the host architecture. | Prove Linux hosting with each provider. Exercise mixed-architecture clients independently of retail pure-server admission. |

The provider build check used GCC 13.3, FnQL headers at `8786ff6`
and the private 0.3.3 provider. The AMD64 Release library exported
`FnQLSteam_GetProvider`. The test build needed declarations for `setenv`
and `unsetenv`. Adding `-include cstdlib` for this probe alone let all three
offline tests pass in Debug and Release. The i686 library build stopped at
eight ABI assertions. Verify the Linux callback layouts before changing
those checks. These tests used a simulated Steam API.

## Remaining D0 work

Compare command registration, opened files, Steam calls and ZMQ setup
against the Windows baseline and FnQL. Capture the A2S, ZMQ and Steam
transcripts in the [server plan](DEDICATED_SERVER_REPLACEMENT.md#d0-qlds-evidence).
Verify Workshop ownership, Linux match-stat layouts and the operator plugin
census. Keep each architecture's evidence separate and redact credentials,
session tickets and player data before recording results.
