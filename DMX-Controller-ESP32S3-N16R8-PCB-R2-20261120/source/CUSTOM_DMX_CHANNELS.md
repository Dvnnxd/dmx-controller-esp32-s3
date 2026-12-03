# Custom DMX / Moving Head

Firmware supports user-defined channel layouts without a built-in vendor fixture
personality. No Redsun channel chart is assumed. Existing fixture limits are
1–32 channels per segment and 512 channels per output (two outputs).

## Setup

1. Open **Fixture Library → Custom DMX / Moving Head**. This fills a draft, not a
   saved fixture. The initial 16 channels are an editable example, not Redsun's
   verified mode. Set the actual channel count (1–32).
2. Use **GENERIC_DMX**, **CUSTOM**, and usually **1 segment** for a moving head.
   Channel order initially contains CH1, CH2, etc. Rename slots when the chart is
   available, for example Pan, PanFine, Tilt, TiltFine, Dimmer, Shutter, Gobo.
   Labels remain unique ASCII strings of at most 16 characters.
3. Save the profile, add it to **Universe Patch**, and set the output's starting
   channel. Patch rows are sequential; subsequent fixtures follow the previous
   row. Set the same DMX start address and mode in each lamp's own menu. This
   generic profile does not provide address writing or RDM discovery.
4. In **Scene Editor**, select the matching **Profile**, **Fixture**, or **Group**
   target. Choose **Custom Channels** under Effect, then open **Channels**.
5. Configure slots, **Preview**, then **Save**. **Run** uses the saved scene.
   Editing a slider only changes the draft; use Preview again to transmit it.
   Playlist/default scene and standalone source selection use the existing scene
   engine. Art-Net reception remains available through the existing source modes.

## Channel controls

| Setting | Behavior |
| --- | --- |
| Off / untouched | Does not overwrite earlier layers; otherwise the output is 0 |
| Fixed | Sends the From value continuously |
| Triangle | Moves From → To → From once per layer period |
| Ramp | Moves From → To and restarts once per layer period |
| 8-bit | Values 0–255 |
| 16-bit coarse / fine | Values 0–65535; sends the high / low byte respectively |
| Scale with brightness | Optional for 8-bit dimmer/intensity channels only |

CH1 means the first channel in **each targeted fixture segment**, not absolute
universe channel 1. Quantity applies the same values to each targeted instance.
For different fixture behaviors, use separate layers (maximum four per scene).
Slots beyond a target's channel count are ignored.

For a coarse/fine pair, select the appropriate format on both physical slots and
give both the same mode and From/To values. Their period and phase are shared by
the layer. Coarse and fine slots need not be adjacent. The controller does not
guess which physical slot belongs to pan or tilt.

Position, color-wheel, gobo, shutter, and other raw values do not scale with scene,
layer, or synchronized master brightness. Enable the brightness checkbox only
for the lamp's actual intensity channel. Use REPLACE for positions and discrete
functions; MAX/ADD retain the existing byte-level blending semantics.

Custom motion uses layer Period (100–60000 ms) and Phase (0–359 degrees). With Loop
disabled, after one period Triangle holds From and Ramp holds To. Spatial
Direction/Width/Tail and RGB palettes do not control Custom Channels.

All controls initially remain Off. Mapping and value ranges still need the
fixture's channel chart; no automatic shutter-open, lamp-on, reset, or other
vendor command is generated. Existing Emergency OFF sends zero to every channel;
its physical effect depends on the lamp's own DMX behavior.

## Compatibility and verification

Scene wire/record v2 appends 768 bytes of controls to the original 608-byte scene
prefix (1376 bytes total). The firmware reads v1 scenes from LittleFS/microSD and
zeroes appended controls. Saving writes v2, with microSD retaining the old record
in `.bak`. CRC validation/recovery also accepts a v1 backup after a v2 save. Old
firmware cannot read v2 scenes; retain backups before downgrading.

HTTP/form buffers accommodate the complete 2752-character scene hex payload.
Rendering uses fixed storage and performs no per-frame allocation. GPIO, UART,
DMX frame size/timing, SD pins, and address-write configuration are unchanged.

Automated checks cover browser startup and editor controls, browser-to-C++ wire
decoding, full HTTP parsing, 32-channel fixtures through channel 512, targets,
8/16-bit movement, dimmer isolation including synchronized brightness, legacy
records and CRC backup recovery, plus existing controller regression tests.
No physical moving-head verification or firmware upload has been performed.

Run tests with `py scripts/run_diagnostics_tests.py --compiler <zig.exe or c++ compiler>`.
UI helpers are maintained in `assets/custom_channels_ui.js`; run
`py scripts/embed_custom_channels_ui.py` after editing that asset. The embed step
is idempotent and keeps the helpers inside the SPA's lexical scope.
