# Interaction sounds

**Settings → General → Interaction sounds** is off by default. Turn it on to hear clicks, typing and alerts. The choice follows the device across sign-out and account switches. You can also bind **Toggle interaction sounds** in Keyboard shortcuts. Muting clears pending sounds and stops playback. Typing feedback is limited to accepted edits in mail, calendar and chat. The audio code receives a number, never a key, email address, message or credential.

The local [Ruido library](../packages/ruido/README.md) by Ana (@AnaArsonist) provides the synthesis, effects, and glass, wood and synth themes. Boltmail adds its own bolt theme, a quick upward spark into a rising fifth, for sending, arrivals, reminders and mail actions in [the sound design](../tools/sound_design.blood.in). Each stereo recording is rendered offline so the UI never runs an oscillator, filter or reverb. The bank includes [Ruido’s MIT notice](../packages/ruido/LICENSE).

With the pinned Blood toolchain, run `node tools/compile_sounds.mjs --reel build/cues.wav` to regenerate the bank, cue IDs and an audition file. The compiler stages the local library in a temporary directory, uses its locked audio dependency and writes deterministic 24 kHz stereo samples. Use `--check` to verify the generated assets with the same compiler and architecture.

Every cue is mastered to full scale. A short-lived worker plays individual cues at unity gain and limits only peaks that overlap. The queue retains repeated taps, including identical cues during device startup. It retries a failed audio block after reopening the output. Muting invalidates the queue.

Linux uses PulseAudio or the PipeWire compatibility server with an ALSA fallback. Windows uses waveOut. macOS primes an Audio Queue before playback and packages the same two notification cues for Notification Center. System volume and alert controls stay in effect.

Run `bash tests/native_checks.sh` on Linux. The checks exercise repeated taps, device failures, overlapping cues, mute and shutdown. With ALSA available, a private file sink verifies all 27 cues against the audio bank.
