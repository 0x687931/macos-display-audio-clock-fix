# macOS HDMI / DisplayPort Audio Crackling Fix

An experimental, reversible workaround for crackling, stuttering, or dropped
audio frames from HDMI and DisplayPort external monitors, TVs, docks, and USB-C
adapters on Apple Silicon Macs, including systems running macOS Tahoe 26.

The tool creates a standard CoreAudio aggregate output called **Clocked Display
Audio**. The Mac's built-in speakers provide the stable clock, while CoreAudio
applies maximum-quality drift correction to the display-audio endpoint. Stereo
applications still play through the display on channels 1–2.

It does not patch macOS, install a driver, modify system files, collect data, or
make network requests.

## Symptoms

This workaround is intended for the specific case where built-in audio is clean
but an external display-audio output crackles, pops, stutters, becomes garbled,
or drops frames. On affected systems, Console can contain one or more of these
signatures:

- `HALS_OverloadMessage: Overload possibly due to safety violation`
- `TimeStampOutOfLine`
- `Sample time is not consecutive`
- an affected endpoint provided by `DCPAVAudioDriver`

Those records point to a CoreAudio or display-audio clock/timeline failure. They
do not, by themselves, prove that the USB bus, HDMI cable, CPU, or application
is overloaded.

## Requirements

- Apple Silicon Mac
- Display audio available as a CoreAudio output
- Both the built-in speakers and display set to 48,000 Hz in Audio MIDI Setup
- Xcode Command Line Tools (`xcode-select --install`)

## Use

Build and list the available output devices:

```sh
make
./display_audio_fix.sh list
```

Copy the affected display's complete `uid` value, then enable the workaround:

```sh
./display_audio_fix.sh on 'DISPLAY_UID_FROM_THE_LIST'
```

Check the active configuration:

```sh
./display_audio_fix.sh status
```

The status must show:

- `default-output` on **Clocked Display Audio**
- `clock-uid="BuiltInSpeakerDevice"`
- the intended display UID with `drift-correction=enabled`

## Undo

Return directly to the unmodified display output:

```sh
./display_audio_fix.sh off 'DISPLAY_UID_FROM_THE_LIST'
```

Or select the built-in speakers and remove the aggregate device completely:

```sh
./display_audio_fix.sh remove
```

No command requires root. Creation is idempotent for the same display UID, and
removal refuses to destroy an aggregate device while it is selected.

## Why this exists

On one affected M4 MacBook Air running macOS 26.5.1, a raw display-audio
endpoint produced audible stutters and 43 CoreAudio HAL overload records during
a controlled 30-second playback window. The same test through this aggregate
produced no audible stutter and zero overload records.

The workaround does not repair the underlying display-audio driver. Low-level
clock anomalies can remain present; the stable aggregate clock prevents them
from propagating into the application's real-time audio timeline.

## Limitations

- This is an experimental workaround, not an Apple-supported fix.
- System-wide volume controls can be unavailable while an aggregate is active.
- Some applications need to be restarted after changing the default output.
- Display UIDs can change when switching docks or adapters. Run `list` again,
  remove the old aggregate, and recreate it with the new UID.
- The tool changes the default media output only, not alert or input devices.
- Results can vary by Mac model, macOS build, display, dock, and adapter.

Please include your Mac model, macOS version, display, connection path, sample
rate, and before/after symptoms when reporting an issue.

## License

MIT. See [LICENSE](LICENSE).
