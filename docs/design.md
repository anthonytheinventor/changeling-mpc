# Changeling skin

A flat touch skin: two solid filter curves on warm white. `tools/make_skin.py` draws every picture and writes `skins/`.

## Palette

| Role | Color |
|---|---|
| Paper | `#f3eee4` |
| Ink | `#16161c` |
| Channel 1 | `#2747f5` |
| Channel 2 | `#ff5a36` |
| Knob track | `#d5cdbd` |
| Pill | `#e4dccc` |
| Idle text | `#6e6a62` |
| Idle knob | `#8f897d` |

Baked labels use Barlow Semi Condensed. Live values use the MPC's Titillium Web.

## Pages

Every page has the header (title, two envelope bars) and the curves. Q-Links run in rows of four.

| Page | Group 1 | Group 2 | Group 3 | Group 4 |
|---|---|---|---|---|
| CH 1 | Cutoff, Reso, Env Sweep, Sens | Attack, Release, LFO Rate, LFO Depth | Env Mode, VCA, LFO Wave, LFO To | Tempo Sync |
| CH 2 | same, channel 2 | same, channel 2 | same, channel 2 | Tempo Sync |
| MASTER | Drive, Mix, Output | Beat 1, Beat 2 | Stereo Link, Tempo Sync, LFO Link | |

- The large number in a channel page's header shows that channel's Cutoff. With Stereo Link on, CH 2 shows CONTROLS FOLLOW CHANNEL 1 there.
- LINK at the top right of a channel page switches Stereo Link.
- Knobs: double tap or press Enter for the large knob overlay.
- Pill switches: each segment is a button.

## Curves

Resonance sets a curve's shape. Cutoff slides it sideways.

- **Position:** Filter Pos 1 and 2. The range 0 to 1 spans 26.7 Hz to 20 kHz across the 1280 px screen.
- **Shape:** 16 resonance steps. `IndexedEnabling` on the Reso parameter shows the pictures of one step.
- **Pieces:** a head (peak and slope), a band, and a base block. Each is the puck of an XYPad one puck high.
- **Scale:** 3.4 px per dB, 0 dB at y = 168. The scale compresses above +12 dB.
- **Layers:** the page's own channel sits in front at 82 % opacity, so the back curve shows through. MASTER puts channel 1 in front.
- **Stereo Link on:** channel 2's curve uses channel 1's Reso. The back curve appears only with LFO Link on Invert.
- **Touch:** a transparent picture covers the curve area and takes its touches.

The envelope bars in the header follow Env Level 1 and 2.

## States

An idle control turns gray and still works.

| Condition | Idle controls | Label |
|---|---|---|
| Stereo Link on | All of channel 2's knobs and switches | CONTROLS FOLLOW CHANNEL 1 |
| Stereo Link off, LFO Link Normal or Invert | Channel 2's LFO Rate, LFO Wave, Beat 2 | FOLLOWS 1 |
| Tempo Sync on | LFO Rate; its value shows the Beat | SYNC BEAT |
| Tempo Sync off | Beat 1, Beat 2 | SYNC OFF |

LFO Link stays live in every state.

## Sizes

- Tab area: 1280 x 628 px.
- Knob cells: 146 x 174 px. Pill segments: 75 px or wider, 54 px tall.
- Live values: 34 px; the large number: 72 px. Baked labels: 22 px or larger.
- Q-Link rectangles: the top left 38 x 38 px stay empty, where the MPC draws its Q tag.
- Pictures: 36 MB decoded in total. The largest is a page background at 3.1 MB.

## Rebuild

```
python tools/build.py plugins/Changeling
python plugins/Changeling/tools/make_skin.py
python tools/build.py plugins/Changeling
```

`make_skin.py` needs Windows, Pillow, and Microsoft Edge. It reads `build/params.json`, so build once first.
