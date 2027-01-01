<p align="center">
  <img src="docs/images/banner.png" alt="Changeling" width="100%">
</p>

<p align="center">
  <img src="https://img.shields.io/badge/MPC-standalone-2747F5?style=for-the-badge&labelColor=16161C" alt="MPC standalone">
  <img src="https://img.shields.io/badge/MPC_OS-3.10.1+-2747F5?style=for-the-badge&labelColor=16161C" alt="MPC OS 3.10.1+">
  <img src="https://img.shields.io/badge/format-VST2_effect-FF5A36?style=for-the-badge&labelColor=16161C" alt="VST2 effect">
  <img src="https://img.shields.io/badge/license-MIT-F3EEE4?style=for-the-badge&labelColor=16161C" alt="MIT license">
</p>

<p align="center">
  <b>A two-channel filter that moves with your playing.<br>
  An insert effect for Akai MPC standalone hardware.</b><br>
  <sub>By anthonytheinventor</sub>
</p>

<p align="center">
  <img src="docs/images/ch1.png" alt="Changeling's channel 1 page on the MPC" width="860">
</p>

---

## The sound

Changeling recreates the feel of a 1990s stereo rack filter with SSM2045 chips. Play harder and the
filter opens. It can also close, chop, or wobble in time with your sequence.

<table>
<tr>
<td width="50%" valign="top">

**The filter**

- **four-pole low-pass**, 24 dB per octave
- **resonance** that thins the lows, then whistles near the top of the knob
- **saturation** that thickens loud sounds
- **Drive** that changes the tone and holds the level steady
- **4x oversampling**

</td>
<td width="50%" valign="top">

**The movement**

- an **envelope** that follows your playing
- a **gate** that snaps the filter open and closed
- an **LFO** from 0.03 to 30 Hz, free or in sync
- a **VCA** that shapes the volume
- **two channels**, linked or independent

</td>
</tr>
</table>

## On the screen

Blue shows channel 1 and orange shows channel 2. Each shape slides with the cutoff and sharpens with the
resonance.

<p align="center">
  <img src="docs/images/ch2.png" alt="CH 2 page" width="425">
  &nbsp;
  <img src="docs/images/master.png" alt="MASTER page" width="425">
</p>

### CH 1 and CH 2

| Control | What it does |
|---|---|
| **Cutoff** | Sets where the filter rests, from 27 Hz to 20 kHz |
| **Resonance** | Boosts the sound at the cutoff |
| **Sweep** | Sets how far the envelope moves the filter: right for up, left for down |
| **Sens** | Sets how strongly the envelope reacts |
| **Attack**, **Release** | Set how fast the envelope rises and falls |
| **LFO Rate**, **LFO Depth** | Set how fast and how far the LFO moves |
| **Envelope** | Env follows the level. Gate opens or closes fully |
| **VCA** | Lets the envelope and the LFO control the volume |
| **LFO Wave** | Triangle, square, ramp up, or ramp down |
| **LFO To** | Sends the LFO to the filter, the volume, or both |

### MASTER

| Control | What it does |
|---|---|
| **Stereo Link** | Runs both sides from channel 1's controls |
| **LFO Link** | Makes LFO 2 follow LFO 1. Invert flips it for auto-panning and opposite sweeps |
| **Tempo Sync**, **Beat** | Lock the LFOs to the sequence, from 4 bars to 1/32 |
| **Drive** | Pushes the sound harder into the filter |
| **Mix** | Blends the dry and filtered sound |
| **Output** | Sets the final level |

## Try this

1. Load a clavinet, electric piano, or guitar and pick **Vintage Twang**.
2. Turn **Sens** until the filter reacts to your playing.
3. Set the resting point with **Cutoff** and the travel with **Sweep**.
4. Turn **Sweep** left of center to close the filter as you play.

## Presets

| | |
|---|---|
| **Playing** | Changeling, Vintage Twang, Quack Box, Slow Bloom, Duck & Cover, Trapdoor, Siren Song |
| **Chops** | Gate Crasher, Stutter 1/16, Pump 1/4, Talking Chop |
| **Wobbles** | Wobble 1/8, Triplet Growl, Half-Time Womp, Robot Steps, Shape Shifter |
| **Stereo** | Twin Moons, Ghost Pan, Split Personality |
| **Still** | Underwater, Old Warmth, Dark Room, Open (Init) |

## Install

Changeling needs MPC OS 3.10.1 or later.

1. Download `changeling-1.0.0-mpc.zip` from the [latest release](https://github.com/anthonytheinventor/changeling-mpc/releases/latest)
   and unzip it.
2. Copy the folder `anthonytheinventor - VST - Changeling` into a folder named `VST2 Plugins` at the root
   of a USB drive or SD card.
3. On the MPC, open **Preferences > Enhancements (Beta)**. Turn on **Enable Enhancements** and **External
   Plugin Support**.
4. Restart the MPC.
5. Load Changeling from **External Plugins** in an insert effect slot.

### MPC Sample

Changeling runs as a Knob FX on firmware 1.4.0 or later.

| | Knob 1 | Knob 2 | Knob 3 |
|---|---|---|---|
| **Knobs** | Cutoff | Reso | Sweep |
| **Shift** | Sens | LFO Depth | Mix |

## Tip jar

Changeling is free. If it ends up on your tracks, you can leave a tip at
[ko-fi.com/anthonytheinventor](https://ko-fi.com/anthonytheinventor).

## Build

Put this repository in the MPC Plugin SDK 1.2 as `plugins/Changeling`, then run these commands from the SDK
folder:

```
python tools/build.py plugins/Changeling
python tools/package.py plugins/Changeling
```

## License

[MIT](LICENSE)

- **Filter model:** [Tuth/ssm2045-chip](https://github.com/Tuth/ssm2045-chip), [MIT](LICENSE-ssm2045.txt)
- **Lettering:** Barlow, [SIL Open Font License 1.1](tools/fonts/Barlow-OFL.txt)

<sub>Akai and MPC are trademarks of inMusic Brands.</sub>
