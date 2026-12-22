# Linux Quake Live server checks

On 22 December 2026 we ran the dedicated servers under Ubuntu 24.04 in WSL2.
The tests used the [SteamCMD app 349090 depot](QLDS_EVIDENCE.md), build
1168250. The [test record](LINUX_SERVER.json) identifies the local server
builds. The Linux provider is private. Release targets have not changed.

| FnQL server | Retail game and anonymous Steam login | FnQL-game bot on Campgrounds |
| --- | --- | --- |
| Linux i686 | Passed with `qagamei386.so` | Passed |
| Linux AMD64 | Passed with `qagamex64.so` | Passed |
| Linux ARM64 | No matching retail module or Steam runtime in this depot | Passed under QEMU user mode |

## Check an installation

Use an authorized provider build for the same architecture as the server.
Set `QLDS`, `SERVER` and `PROVIDER` to absolute paths. Use an isolated home.
The live check starts a secure, unlisted, pure server on loopback and asks
Steam for anonymous GameServer login. It prints a summary without player
IDs, tickets or account settings.

```sh
python3 scripts/ql_linux_steam_probe.py --arch x86_64 \
  --qlds "$QLDS" --engine "$SERVER" --provider "$PROVIDER"
```

Repeat with `--explicit-api` to check the operator override. For i686 use
`--arch i686` with that build's executable and provider. The probe checks
the ELF headers and the actual library mappings in the live process.
`READY` requires a connected callback, logged-on status, the retail game,
Campgrounds, pure mode and `sv_master 0`. The final result requires clean
shutdown. A `ticket` value of false is expected without a player. Add
`--bind <private-LAN-address> --require-ticket` to wait for a real client.
The client must enter the game on the slot Steam validated and stay
connected for at least eight seconds.

For manual launches point `fs_steampath` at the QLDS root and
`com_steamProvider` at the full path to `libfnql_steam.so`. Like the
depot launchers, put the directory below on `LD_LIBRARY_PATH` for that
process only. It must contain both `libsteam_api.so` and `steamclient.so`.

| Target | Library directory |
| --- | --- |
| i686 | `$QLDS` |
| AMD64 | `$QLDS/linux64` |

An AMD64 installation with a matching API at the root still works.
A nonempty `com_steamApi` selects an absolute path. Missing, relative and
wrong-architecture overrides all produced an inactive provider without
trying a different API. Provider 0.3.4 honors `sv_master 0` at login and
on metadata changes. At startup an older provider that cannot suppress
publication skips GameServer login if publication is disabled.

## Check the companion game

Build the matching qagame from the revision in
[`version/fnql_game.json`](../../version/fnql_game.json). Supply the path
to that module as `MODULE`. The probe stages it in a temporary home,
verifies its actual filename in the loader output, adds Sarge, checks
the map and bot in server status, then quits.

```sh
python3 scripts/ql_linux_game_probe.py --arch aarch64 --qemu-arm64 \
  --qlds "$QLDS" --engine "$SERVER" --module "$MODULE"
```

Omit `--qemu-arm64` on native hardware. With both i686 and AMD64
FnQL-game client packages mounted under distinct names, all three server
builds published two pure checksums. Disabling `sv_fnqlClientModules`
cleared the list. An unchanged retail server has its own [proof
rules](GAME_MODULES.md).

## What the tests established

* The private provider's ABI, callback, login and shutdown tests passed on
  Win32, Linux i686 and Linux AMD64. The test runtime covered both login
  methods, immediate and asynchronous denial, stats and Workshop callbacks.
  Real anonymous login succeeded on both Linux x86 hosts. No operator token
  was supplied. The retail Linux match-document reader remains open.
* Both stock QLDS executables and both x86 FnQL servers changed from
  Campgrounds to Blood Run and shut down cleanly. FnQL returned protocol 91
  to a loopback `getinfo` query. QLDS did not answer that timed probe.
  No A2S_INFO response arrived from either implementation in this unlisted
  setup. Neither result establishes public listing behavior.
* The Windows host received a protocol-91 reply from the AMD64 server
  over the private WSL network. The hidden retail client reached UI loading
  but its log showed no connect attempt, even with a longer startup window.
  The server saw no validated ticket or player entry. The harness restored
  the saved settings. The cause remains unknown.
* The i686 and AMD64 format tests identified 1,024 resources in the
  installed version 4 WebUI data pack. Browser interface, request timing
  and resource queue tests passed.
* Under Xvfb, the native AMD64 FnQL client rendered through llvmpipe and
  loaded FnQL-game's UI, cgame and qagame. On Campgrounds the local pure
  server accepted the actual AMD64 cgame package. A clean home reported
  `cl_webuiEnable 1`. The default build used the native UI. An existing
  saved zero still takes precedence. We used OpenAL's null driver. The
  log also reported a missing blood-screen texture and music file.
* The [AMD64 CEF build](WEBUI_BACKEND.md#linux-amd64-offscreen-cef)
  rendered the retail main menu. The staged client reloaded the page,
  restarted GLx, played a local pure Campgrounds FFA match and returned
  to the browser. No signed-in Steam avatar was available.
* No signed-in Linux desktop Steam session was available. When the
  default AMD64 client tried to join an unmodified QLDS server, QLDS
  returned `No Steam auth token.` The attempt ended before package
  verification, leaving native package acceptance untested.
* See the [extension host](SERVER_EXTENSIONS.md) for the initial native
  event tests. The [roadmap](QL_COMPATIBILITY_ROADMAP.md#9-native-linux-support)
  keeps hardware, unattended Workshop, live player authentication, Linux
  desktop Steam, WebUI and retail interoperability as separate gates.
