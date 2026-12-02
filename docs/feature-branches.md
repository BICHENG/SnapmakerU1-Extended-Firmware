# Maintaining the BICHENG fork

`develop` and `main` mirror paxx12's rolling and stable branches. `stock-ui` is the daily firmware source. The factory UI stays primary; the same G-code engine also supports Helix.

| Branch | What to change here | Firmware profile |
| --- | --- | --- |
| `fancurves` | Fan curves, their editor and live Klipper application | `extended` |
| `balanced-low-current` | Allow Balanced and reduced X/Y current in either enable order; keep the Aggressive restriction | `extended` |
| `printers-sonic` | Phone capture, audio recovery and the ALSA `auxmic` device | `extended-BICHENG` |
| `gpu` | Mali and native drawing, shared G-code and complete-frame presentation; see [GPU architecture](gpu-architecture.md) | `extended-BICHENG` |
| `gui-remote` | Screen capture, MPP/WebRTC video, touch and camera compatibility; see [remote screen access](remote_screen.md) | `extended` |
| `gui` | Integrate `gpu` and `gui-remote` for display testing | `extended-BICHENG` |
| `stock-ui` | Integrate `gui`, `fancurves`, `balanced-low-current` and `printers-sonic` | `extended-BICHENG` |

Merge the latest `upstream/develop` into each feature branch. Then merge the complete feature tips into `gui` and `stock-ui`, as listed above. Verify each tip is an ancestor of `stock-ui` and that the published tips match the verified local commits. The complete-frame header is the producer/consumer contract and must agree in `gpu` and `gui-remote`.

In the existing **Original UI firmware** Action, select `stock-ui` for the combined image. Match the run's commit and verify `SHA256SUMS` before installation. A build, installation and on-device acceptance are separate results. Only open a PR when the owner requests one.

`gui-gcode`, `gui-gpu`, `fan-curves`, `feature/max-speed-reduced-current`, `feature/snd-aloop`, `auxmic` and `personal-ui` preserve historical references. Do not sync them into daily firmware. The same separation applies to local UI remake and motor-noise experiments.
