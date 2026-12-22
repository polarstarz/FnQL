# Visuals Guide

FnQL keeps retail Quake Live visuals as the baseline, then adds a few optional engine-side presentation controls on top. This guide covers the current player highlight controls and points to the more focused guides for renderer display effects, menu/cinematic aspect handling, and console presentation.

## Cel Shading

Cel-shaded model lighting, model outlines, first-person weapon outline tuning, model shadow banding, and BSP world depth-edge outlines are renderer display effects. Their full cvar reference lives in the [Display Guide](DISPLAY.md#cel-shading).

## Player Highlighting

Player highlighting is off by default. Rim light brightens the visible edges of a player’s model. The outline draws a solid border around the silhouette and needs a stencil buffer.

| Setting | Effect |
| --- | --- |
| `cl_playerHighlight 0` | Off |
| `cl_playerHighlight 1` | Rim light |
| `cl_playerHighlight 2` | Outline |
| `cl_playerHighlight 3` | Both effects |

In team games, FnQL uses the player’s team even if you force a bright or neutral skin. In free-for-all, everyone uses the same base color. Your own model, corpses and HUD portraits stay unmarked. If FnQL can’t match a model to a player in the current scene, it skips the highlight.

## Highlight Colors

FnQL uses separate base colors for red team, blue team, and non-team modes.

- `cl_playerHighlightRedColor`: Base color for red-team players.
- `cl_playerHighlightBlueColor`: Base color for blue-team players.
- `cl_playerHighlightFreeColor`: Base color for non-team modes.

Each color cvar accepts `R G B` or `R G B A` values in `0-255` space.

Default values:

- `cl_playerHighlightRedColor "255 32 0"`
- `cl_playerHighlightBlueColor "0 32 255"`
- `cl_playerHighlightFreeColor "255 32 0"`

Both effects use the same RGB color. If you omit alpha, the rim starts at 112 and the outline at 208. A fourth value sets the starting alpha for both. Use `0` to hide both effects for that color.

`cl_playerHighlightRimIntensity` and `cl_playerHighlightOutlineIntensity` each range from `0` to `2` and default to `2`. A value of `1` uses the starting alpha. Higher values increase it up to 255. Set either intensity to `0` to hide just that effect without changing `cl_playerHighlight`.

## Enemy And Teammate Overrides

If you want relationship-based coloring instead of fixed red/blue team colors, use the override cvars:

- `cl_playerHighlightEnemyColor`
- `cl_playerHighlightTeammateColor`

These are blank by default. When blank, FnQL uses the base red, blue, or free color cvars.

Override behavior:

- In team modes, `cl_playerHighlightEnemyColor` replaces the color on players who are not on your team.
- In team modes, `cl_playerHighlightTeammateColor` replaces the color on players who are on your team.
- In non-team modes, `cl_playerHighlightEnemyColor` replaces `cl_playerHighlightFreeColor`.
- In non-team modes, `cl_playerHighlightTeammateColor` is unused.

## Outline Thickness

`cl_playerHighlightOutlineScale` ranges from `1.001` to `1.25` and defaults to `1.01`. The border gets thinner with distance. Try `1.02` for a slightly thicker edge.

## Examples

Use both effects with default team colors:

```cfg
seta cl_playerHighlight "3"
```

Use a single enemy override color in team games:

```cfg
seta cl_playerHighlight "3"
seta cl_playerHighlightEnemyColor "255 128 96"
seta cl_playerHighlightTeammateColor ""
```

Use flat relationship colors in team games:

```cfg
seta cl_playerHighlight "2"
seta cl_playerHighlightEnemyColor "224 96 96"
seta cl_playerHighlightTeammateColor "96 208 160"
```

Use a custom free-for-all color:

```cfg
seta cl_playerHighlight "1"
seta cl_playerHighlightFreeColor "224 112 112"
seta cl_playerHighlightEnemyColor ""
```

## Legacy Names

The old `cl_enemyHighlight*` names have been replaced by `cl_playerHighlight*`.

- Existing archived `cl_enemyHighlight*` values are migrated forward when the new cvars are still at default values.
- Use the `cl_playerHighlight*` names for new configs and documentation.

## In The Menu

The Quake Live settings menu carries these controls in its **Team** section.
The teammate and opponent overrides sit at the bottom of the retail teammate and
enemy columns, next to the force-model and screen-damage rows they belong with,
and a **Player Highlighting** block below holds the mode, both pass intensities,
the outline thickness, and the red, blue, and free-for-all colors.

## Related Guides

- [Display Guide](DISPLAY.md) for renderer display effects such as cel shading, HDR, bloom, and render scaling.
- [Aspect Handling Guide](ASPECT_CORRECTION.md) for menu and cinematic layout.
- [Console Guide](CONSOLE.md) for console scaling, interaction, and appearance.
