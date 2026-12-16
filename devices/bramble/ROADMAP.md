# Remaining work on bramble

1. **Verify a cold start with audio installed.** Keep USB recovery available. Confirm systemd, SSH, the T3 user unit and display first. Open T3 and check that the persistent mapper, audio and PulseAudio units start without the earlier transient helper. Check PCM closure and both mixer controls on exit.
2. **Check voice end to end.** With the operator's consent, dictate a short phrase into a disposable draft and verify the transcript and release on lock. Do not retain a recording. Investigate playback separately. Clock alerts remain visual.
3. **Measure power before enabling suspend.** Compare idle, blank display, active GPU and software fallback on battery and USB. Test wake sources, clock continuity and low-charge recovery with a recovery host present.
4. **Protect stored sessions.** Evaluate encrypted storage and real user authentication before treating this as a personal device. Review local T3 pairing, the privileges of the service account and WebKit isolation on a newer supported kernel.
5. **Track regressions.** Repeat panel readback, focus and keyboard behavior, cache timing and memory measurements after WebKit, Mesa or T3 upgrades. Test USB and SSH independently of the UI.

## Deferred hardware work

The [camera fault](camera/README.md) remains unresolved. Camera support is a low priority for a headless server. Keep the sensor disabled and restrict investigation to offline analysis.

There is no verified cellular calling or mobile data path. New hardware work belongs in a [separate port](../README.md#adding-a-port).
