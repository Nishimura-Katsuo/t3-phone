# Internal microphone

The tested Pixel 4a 5G uses the `sm7250-bolero-snd-card` card. Its RT5514 exposes **ZLatency Capture** as `hw:0,69`. PulseAudio sends mono 16 kHz signed 16-bit samples to the dedicated T3 browser. There is no speaker route. The normal Android capture path stalled on this Debian port.

## What the hardware needed

1. The downstream kernel uses PIL in place of a remoteproc directory. The [preparation script](prepare) makes the audio firmware visible alongside the radio firmware in RAM. The extra service registry must announce its actual QRTR node and port. The DSP can be online while ALSA still has no card.
2. The [load order](order) and [startup checks](start) apply to the exact vendor kernel and firmware in the device manifest. A working PCM alone can yield a click followed by silence. During foreground recording the codec needs both `SoundTrigger1 Enable=ON` and `DSP ADC=on`. The [switch helper](mic-switch) restores `ZERO` and `off` on exit, lost parent or idle capture.
3. The app requires a recent touch at its fixed loopback origin. The seat checks that the app is in front and the display is awake. Navigating away or locking releases capture. Track shutdown is also observed in JavaScript because WebKit can report stale capture state.

## Optional installation

The normal shell and SSH do not need audio. A source deployment supplies the scripts, configuration and unit files. It **does not include** vendor modules, firmware, models or a compiled mapper. Review the [device input restrictions](../README.md#private-inputs) first. Only use locally authorized inputs. Do not substitute a different kernel's files.

On a provisioned device, the root-owned directories `/opt/t3-phone/audio/drivers` and `/opt/t3-phone/audio/firmware` must match [the checksums](vendor.sha256) and be unwritable by group or others. The [installer](install.sh) checks the model, kernel and files before installing dependencies. Run as an administrator on the target only when these conditions are met.

~~~sh
cd /opt/t3-phone
sudo bash audio/install.sh
~~~

This builds [Debian's protection-domain-mapper 1.0](https://packages.debian.org/source/trixie/protection-domain-mapper) from the pinned original source with the [board patch](mapper/bramble.patch). The [upstream license](mapper/LICENSE) travels with it. An optional first argument supplies a local copy of the same source archive. The three units start on demand on opening T3. They are independent of the display boot path. On the development unit the mapper initially ran as a transient systemd unit. The installed replacement has not yet been verified after a cold boot.

## Diagnose without recording

~~~sh
systemctl status t3-audio-map pixel-audio pixel-pulse --no-pager
cat /proc/asound/cards
cat /proc/asound/card0/pcm69c/sub0/status
sudo amixer -c0 cget 'name=DSP ADC'
sudo amixer -c0 cget 'name=SoundTrigger1 Enable'
~~~

After capture ends the PCM should close, the ADC should switch off and the route should return to `ZERO`. A synthetic sentence reached the T3 draft through local transcription. A later physical level check showed a changing signal after the mixer fix. Speech accuracy from a person using the built-in mic is still unconfirmed. Keep voice attachments, logs and test recordings private.
