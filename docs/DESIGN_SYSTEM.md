# Design system

Frutiger Aero: glossy glass, water, sky and leaves, applied to a compact workstation. The palette comes from
Aerium. The scenery is behind the work, never on top of it.

## Four glass themes, a black one, one set of tokens

`Theme::create(dark, aero, hue)` and `Theme::createBlack(hue)` in `src/ui/themes/Theme.cpp` returns every colour, gradient and radius.

| | Windows 7 Aero (default) | Sonarium standard |
|---|---|---|
| Light | sky blue glass, square-cornered buttons with a hard gloss edge, coloured icons, caption buttons hanging from the top | paler sky, rounder shapes, one-colour icons |
| Dark | deep ocean, dark glass | deep ocean, softer |

The Aero switch changes title bars, borders, buttons, menus, dialogs, tabs, scroll bars, tooltips, sliders,
knobs, icons and lists together. The accent hue (View > Accent colour) shifts the blues of all four.

**Black** (`theme.black`, off at first) is the modern alternative for people who do not want glass: neutral greys on
black, flat fills, thin lines, one-colour icons, no scenery, gloss or glow. Colour is left to the accent and to what the
user has coloured. It counts as `dark` and not `aero`, so code only asks for `black` where something would shine.
Its neutrals have no hue; keep it that way. While it is on, the Dark switch is off limits and the Aero switch leads
back to Aero.

## Rules

- Use tokens: `Theme::of(component).text`, never a literal colour. Channel, pattern and track colours come
  from the project.
- Standard controls (`juce::TextButton`, `ComboBox`, menus, alerts) are drawn by `AeroLookAndFeel`. Custom
  drawing uses the helpers in `Paint.h`: `button`, `field`, `lcd`, `toolbar`, `selection`, `knob`, `faderCap`, `block`, `led`.
- Text is Segoe UI through `Theme::font(size)`: 12 px for controls, 11 px for small labels, 13 px for titles.
  Numbers in read-outs sit on the dark "LCD" glass.
- Compact: rows are 22 to 31 px high, tool buttons 23 to 28 px. Panels fill their window; no large margins.
- Read-outs, playhead and selection use the accent; green lights mean "on"; red is only for recording,
  clipping and errors.
- Glass is a blurred copy of the backdrop, made once when it is first painted after a resize (`Backdrop`). Never blur while painting.
- A panel that fills its whole area is `setOpaque(true)`, so that glass and scenery behind it are not drawn again with
  every step of the playhead. In `paint`, skip what lies outside `g.getClipBounds()`.
- Repaint only what moved. Playheads and meters invalidate narrow strips from `Panel::frame()`.
- Nothing moves unless the user or the music moves it.

## Controls

| Component | Use |
|---|---|
| `ValueControl` | every number: knob, fader, slider or number box. Drag, Ctrl for fine steps, wheel, double click to reset, right click to type or automate |
| `ToolButton` | icon, text or both, with tooltip |
| `MuteLight` | green light: click to mute, right click to solo |
| `LevelMeter`, `NameLabel` | levels, editable names |
| `SnapBox`, `Ruler`, `Playhead`, `TimeAxis` | anything with a time line |
| `PanelWindow` | internal window with Aero frame, snapping and maximising |

Every control has a tooltip, which also appears in the hint area at the top left.
Icons are SVG in `Icons.cpp`, with ink placeholders so that one drawing serves both styles.

Check changes with screenshots of all five themes (`docs/TESTING.md`), at 1536×820 and at the smallest
window size, 1120×600.
