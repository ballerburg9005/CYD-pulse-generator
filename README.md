# CYD bench waveform generator

Standalone bench logic generator and onboard speaker audio tester for
ESP32-2432S022C. **Not a medical device: do not connect to people, animals,
electrodes or stimulation hardware.** USB/scope grounds are not isolated.

## Build (ESP-IDF 5.4.4)

```sh
git clone https://github.com/ballerburg9005/CYD-pulse-generator
cd CYD-pulse-generator
. ~/esp/esp-idf/export.sh
idf.py set-target esp32
idf.py build
idf.py -p /dev/ttyUSB0 flash
```

## Modes and controls

**Version 2 opens in TEST SINE TONE, 1000 Hz, GPIO26 DAC / speaker amplifier.**
It does not start automatically. Press START to begin continuous output;
release the finger, then tap anywhere (including STOP) to stop. Keep the
instrument attended. The stock speaker is the intended audio load.

PREV/NEXT on the first row selects the mode; PREV/NEXT on the second row
selects the parameter. The four adjustment buttons have coarse/fine steps.
Hold an adjustment button for about 0.45 seconds to auto-repeat; after
1.6 seconds it accelerates. START/STOP and navigation do not auto-repeat.
All repetition modes retain 0.5–40.0 Hz; continuous audio test modes have
no low-frequency modulation. Settings are edited while stopped.

| Mode | Adjustable parameters | Output |
|---|---|---|
| TEST sine / triangle / square / saw tone | 200–2000 Hz, DAC level | GPIO26 and stock speaker |
| TEST white noise | DAC level | GPIO26 and stock speaker |
| Logic pulse | repetition, high time 10–10000 us | GPIO23 only |
| Speaker sine / triangle / square LF | repetition, DAC source level | GPIO26 and stock speaker |
| Sine / square burst | repetition, 200–2000 Hz carrier, 10–90% gate | GPIO26 and stock speaker |
| Noise burst | repetition, gate | GPIO26 and stock speaker |

## Troubleshooting a flat oscilloscope trace

1. The previous firmware started in LOGIC PULSE, which never sends a signal
   to the speaker. Select TEST SINE TONE and press START with the stock speaker
   still connected. Listen for an audible tone.
2. Verify the screen says GPIO26 DAC / SPEAKER AMP and OUTPUT ACTIVE.
   DAC CODES and WRITES show the minimum/maximum DAC command and accumulated
   successful calls to the DAC driver. A changing count and nonconstant code
   range indicate software activity, not a verified physical voltage.
3. If the screen displays an output error, capture it and the serial log
   (`idf.py -p /dev/ttyUSB0 monitor`). Initialization and start failures are
   logged rather than silently presenting an active state.
4. A continuous tone is much easier to see than sub-audio signals or short
   bursts. On the low-voltage DAC/input side, identify GPIO26 and board
   ground before probing. On the speaker side, use a rated differential
   probe; never ground either speaker terminal with a grounded scope clip.
   Keep the stock speaker connected. Do not connect the generator to a person,
   animal, electrodes, or external stimulation hardware.

Audio source level is a small digital DAC swing, not calibrated current or
voltage. Audio sampling uses the task-dispatched 10 kHz esp_timer technique
from the clock; jitter and aliasing must be measured. RMT logic uses nominal
1 us timing resolution. In the running view, RMT TX STARTED confirms driver
acceptance only, not physical signal detection. The touch driver attempts
to disable standby and the long-press reset on the first detected touch.
Firmware logs whether the touchscreen accepted those register writes.

The reported chip marking is 8002A CO96IH.1N, consistent with a class-AB
bridge-tied audio amplifier. Exact manufacturer and PCB coupling are unverified.
The onboard amplifier may filter out low frequencies or convert square
edges into brief transients. HF here means audio-frequency carrier, not
radio-frequency generation. It is not a DC-coupled arbitrary waveform
instrument. Keep the stock speaker connected; do not attach external
stimulation circuits or loads. **Never attach an earth-referenced scope
ground clip to either speaker terminal** unless the exact topology is
verified; use a correctly rated differential probe for speaker output.

## Board configuration

Reused driver from [CYD 100% Clock](https://github.com/ballerburg9005/cyd-100-percent-clock).
ST7789 i80 display and CST816S touch; no composite, clock, Wi-Fi, RTC, TF,
media player or contact code.

| Function | GPIO |
|---|---|
| LCD D0..D7 | 15,13,12,14,27,25,33,32 |
| LCD WR/DC/CS/RD | 4/16/17/2 |
| Backlight | 0 |
| CST816S touch (0x15) | SDA21/SCL22 |
| Speaker DAC | 26 |
| SD (unused) | CS5, CLK18, MISO19, MOSI23 |
| Logic test signal | GPIO23 |

GPIO25 is occupied by LCD. Remove the SD card before powering on.
Physical access to GPIO23 is unverified: identify its pad on the actual
board schematic or by continuity with power off. Use high-impedance
bench measurement only, not an external load.

Landscape 320x240, 180-degree rotation, 112% touch edge compensation,
20 px horizontal button margins, visible touch dot. Orientation and
compensation are configurable in menuconfig. Edge expansion is a heuristic.

[Research notes](RESEARCH.md) are background, not clinical settings.
No waveform or amplifier output has been measured on the physical board.
GitHub Actions builds the ESP-IDF firmware; check the Actions tab for
actual build status before flashing.
