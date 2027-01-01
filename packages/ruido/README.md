# Ruido for Blood

A standalone interaction sound library for native Blood apps. Play a tap, hold
a loading sound until work finishes, or design a theme from individual voices.
The mixer generates stereo samples in Blood. It needs no browser, JavaScript,
sample files, or app code.

## Credits

This is a Blood fork of [Ruido](https://github.com/AnaArsonist/ruido) by
[Ana (@AnaArsonist)](https://github.com/AnaArsonist).
**All credit for the original library, cues, and sound designs goes to Ana.**
The port follows [@anaarsonist/ruido 0.2.4 at c6629f1](https://github.com/AnaArsonist/ruido/tree/c6629f19256d353865027c8617c33723b8f55fd0/packages/ruido)
and retains the [MIT license](LICENSE). Ana credits
[torph](https://github.com/lochie/torph) for the library structure and
[Cuelume](https://github.com/danielwh2/cuelume) for sound design techniques.

## Use it in another app

The core package is `packages/ruido`. With Blood 0.0.30 and Git read access, add the `ruido` dependency and a
`grants` entry to your app's manifest, then run `blood pkg lock`. Put grants
in the workspace manifest if your app uses a workspace.

The only core dependency is Blood's [audio](https://github.com/anomalyco/blood/tree/v0.0.30/pkg/audio)
package. Blood requires the `.Fs` grant for that package's WAV file helpers.
Mixing uses memory only. If your app already depends directly on `audio` with
`.Fs`, keep that direct dependency and omit the transitive grant.

### Apps with an audio stream

Create one engine per stream and keep it across interactions. The default is
48 kHz. Use `ruido.Engine.with_rate(rate, seed)?` for another rate or a
repeatable variation sequence.

```blood
let sounds = ruido.Engine.new()
sounds.themes.set_theme("wood")
sounds.unlock()
let _ = sounds.play("tap")
let busy = sounds.start("loading")

// Pull interleaved left/right float samples on each audio tick.
let samples: Vec<f32> = Vec.filled(2 * ruido.BLOCK, 0.0)
sounds.mix(mut samples)

// When work completes, continue pulling through the release and effect tails.
sounds.release(busy)
let _ = sounds.play("success", ruido.Play { emphasis: .Strong })
```

- `play` schedules a one-shot. `start` holds sustained layers until `release`.
  Use `playing(handle)`, `stop(handle)` or `stop_all()` to manage playback.
  Unknown cues and throttled plays return silent handles.
- `mix` fills the supplied buffer. Pass two samples per frame, in any whole
  number of frames. The mixer preserves unused samples across calls. Add this
  buffer to your app's stream or queue it to an output device.
- The clock advances as the host pulls samples. Send UI commands to the thread
  that owns the engine. Scheduling can allocate and prepare convolvers, so use
  a worker to feed a real-time device. Optional `unlock()` warms the current
  space and noise tables. A host can pause when `idle()` and its queue is empty.
- `set_enabled(false)` stops voices. `set_volume(0.5)` applies master gain
  after compression and soft clipping. Settings belong to this engine.
- Repeated cues replace the previous voice unless configured to stack. The
  engine fades the oldest voice at 32 concurrent plays. Active voices share
  matching sends, which expire after their tails and a short idle period.

### Apps that need device playback

The optional [ruido_sdl](sdl/device.blood) package queues floating-point
stereo PCM to SDL2. Include its dependency with `allow_ffi: true` only if you
want this output path. Install the SDL2 development library for your target
and make it available to the linker. The adapter uses SDL2's 64-bit
little-endian desktop ABI.

Apps with their own stream can omit SDL2 entirely.

## Sounds and themes

| Theme | Character |
| --- | --- |
| [glass](src/themes/glass.blood) | Default. Glass bars, small knocks and air |
| [wood](src/themes/wood.blood) | Marimba, wooden blocks and a damped room |
| [synth](src/themes/synth.blood) | FM bells, filtered sweeps, echo and saturation |

Every theme provides `tap`, `type`, `select`, `toggle`, `open`, `close`,
`success`, `warning`, `error`, `notify` and `loading`. All three themes are
registered on startup. A `Play` can override the theme, emphasis, volume,
pitch in semitones, pan, delay in seconds and stretch. Subtle emphasis omits
ornaments and strong emphasis adds accents.

### Custom cues

```blood
let sounds = ruido.Engine.new()
let mine = ruido.glass().extend("desk")
mine.define("notify", ruido.Cue {
    layers: [
        ruido.fm(660.0, ruido.Fm { ratio: 3.5, index: 3.5, index_to: 0.2 },
            ruido.Options { decay: 1.6, peak: 0.06 })
        ruido.struck(1320.0, ruido.Strike { material: .Bell },
            ruido.Options { decay: 1.4, peak: 0.04, minimum: .Normal })
    ]
    effects: [ruido.hall()]
})
sounds.themes.register(move mine)
let _ = sounds.play("notify", ruido.Play { theme: "desk" })
```

Use `play_cue(key, cue)` to play a cue directly. The key controls throttling
and replacement. [Layer helpers](src/layers.blood) include `tone`, `fm`,
`noise`, `struck`, `knock`, `tick`, `click`, `air` and `thud`. Options cover
attack, decay, sustain, release, hold, peak, offset, pan, glide, vibrato,
tremolo and filtering. Supply custom ratio/level pairs in `Strike.modes` or
a stateful sample function in `Generator` for a new source.

[Effects](src/effects.blood) run in list order. Saturation is an insert.
Echo and reverb tap the signal at their positions. All partials from a single
layer helper share its chain before the cue chain. A theme's space receives
the final signal scaled by the cue and theme room amounts. Use `space: .None`
for a dry theme. Custom effects use `define_effect` with per-instance state.
Give each distinct custom send configuration a unique key.

## Native controls

[Bindings](src/bind.blood) take native events and stable control IDs. Keep one
set per event root and dispatch each accepted event once, passing the path
from the target to its ancestors. Bindings inherit emphasis and theme.
Attaching the same ID again updates it.

```blood
let sounds = ruido.Engine.new()
let controls = ruido.bind()
controls.attach(1, ruido.Binding { control: .Container, theme: "wood" })
controls.attach(2, ruido.Binding { release: .Some("") })
let _ = controls.dispatch(mut sounds, [2, 1], ruido.Event { action: .Down, pointer: 7 })
let _ = controls.dispatch(mut sounds, [], ruido.Event { action: .Up, pointer: 7 })
controls.clear(mut sounds)
```

Buttons default to click, choices to change and text fields to editing keys.
A bare release gives a lower press and lighter release. Supply a cue name
for a distinct release sound. Forward pointer and key endings even outside the
control. Use `.Hold` for a sustained sound that releases on up, leave, cancel
or detach. Password fields and disabled paths stay silent. Classify keys in
the host so no typed text passes into Ruido.

## Offline rendering and verification

`ruido.Registry.new().render("success", ruido.RenderOptions {})?` returns an
`audio.Buffer` with interleaved float samples. For an unregistered cue call
`ruido.render_to_buffer(cue, theme, options)?`. Choose a seed to repeat a
waveform or set `tail: false` to trim the effect tail from the buffer length.
Live and offline rendering use the same DSP. Web Audio implementations vary
in oscillator, compressor and resampling behavior, so samples can differ
from a browser render.

Run the core tests from this directory. They include all 99 upstream duration
snapshots, rendered signal checks, effect routing, held sounds, voice limits
and control bindings. The SDL2 adapter is a separate package.

```sh
blood pkg fetch
blood test --release
blood check
blood lint
(cd sdl && SDL_AUDIODRIVER=dummy blood test)
```
