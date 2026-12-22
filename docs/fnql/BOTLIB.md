# Bot movement, goals and weapons

## Why a bot asks about weapon 0

A bot can start aiming before it has chosen a combat weapon. In the retail
Windows module, the aim routine puts `-1` in `weaponinfo_t.number`, asks the
engine about the current weapon and selects the machinegun (2) if the field
still holds `-1`. The relevant code runs at `qagamex86.dll` offsets
`0x1a01d` through `0x1a05e`.

For a live weapon state, `BotGetWeaponInfo` for weapon 0 must leave the entire output
alone. Even zeroing it would prevent the fallback. FnQL logs this lookup only
with `bot_developer` enabled. Invalid handles and out-of-range weapon numbers
still have their usual diagnostics. The chooser can separately return zero
when no configured weapon scores above zero. A tie goes to the first weapon.

## Evidence from the installed game

On 22 December 2026, a headless Win32 dedicated server loaded the Steam
installation's API 10 qagame. The test added 14 bots on Campgrounds in FFA
and issued nine immediate map restarts. A temporary build traced the import
calls by weapon state, resetting the history each time the module loaded.

| Observation | FnQL at `55fb849` | With these changes |
| --- | ---: | ---: |
| Calls to choose a combat weapon | 4,726 | 4,525 |
| Choices returning zero | 0 | 0 |
| Weapon 0 lookups before the first choice for that state | 32 | 32 |
| Lookups immediately followed by selection of weapon 2 | 32 | 32 |

The second trace also read the caller's sentinel on entry. All 32 values
were `-1`. It recorded 234 successful long-term goal requests, including 48
priority goals. Of 2,799 move requests, two successive calls for the same
state returned failure. Its next call returned a walk. The trace did not
record the reason for those two failures. The runs used independent game
timing and random draws, so their totals do not measure playing strength.

## Engine rules

The addresses below refer to the installed Windows `quakelive_steam.exe`.
QLSRP's engine listings and its qagame aiming notes helped identify these
paths. The executable resolves differences with the older C listings.

- **Weights.** The divisions at `0x4a7221` and `0x4a7353` use integers.
  Between consecutive case values, including the lower boundary, the upper
  branch supplies the weight. Evaluating the lower branch still consumes
  random draws for item decisions. An upper nested switch uses its fixed
  weight.
- **Item goals.** The long-term and nearby selectors at `0x49e870` and
  `0x49eda0` consult the entity data supplied by qagame. They check health,
  ammo capacity, flags, training state and respawn time. Route times count
  hundredths of a second. A long-term pickup can be up to one second late
  when the bot arrives. A nearby pickup must be ready on arrival. Team
  items have their own flag rule.
- **Goal layout.** The retail stack at `0x49e650` copies 64 bytes. The last
  eight bytes hold priority and the next think time. Priority suppresses
  the missing-item visibility check at `0x49f587`. FnQL-game, QVMs and
  legacy modules exchange only the original 56 bytes. Support for extended
  bot entities does not imply support for extended goals.
- **Movement.** The jump-pad call at `0x4a5468` has separate flags for the
  launch and the onward route. The original fallback still finds a pad
  when the launch filter rejects the landing area's contents. FnQL also
  checks cached moves against current travel restrictions, disabled areas
  and newly placed avoid spots. A route cycle cannot keep the view search
  running indefinitely.

Run `meson test -C <build> fnql_botlib` for the in-memory regression cases.
The module trace used no retail client and ships no game assets.
