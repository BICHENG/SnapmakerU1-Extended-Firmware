# Personal feature branches

Checked on 2026-11-29 against upstream `258e4acbce310aef9988125d4c9c868daced17ab`, 24 commits after the previously integrated `e086afa`. Publish work to the owner's fork. Opening a PR remains a separate user decision. Repository updates do not deploy firmware.

| Branch | Responsibility | Build profile |
| --- | --- | --- |
| fancurves | Fan curves, editor and native Klipper live apply during printing | extended |
| balanced-low-current | Permit Balanced with reduced X/Y current; retain the Aggressive restriction | extended |
| printers-sonic | Network microphone through ALSA and snd-aloop | extended-BICHENG |
| gpu | Mali runtime, native factory/Helix widget drawing, shared G-code and complete-frame presentation | extended-BICHENG |
| gui-remote | Complete-frame capture, MPP/WebRTC video and DataChannel touch | extended |
| gui | Integration of gpu and gui-remote | extended-BICHENG |
| stock-ui | Daily integration of gui, fancurves, balanced-low-current and printers-sonic | extended-BICHENG |
| develop | Unmodified upstream develop | Upstream defaults |

All eight maintained branches contain upstream `258e4ac` and select stock 2.1.2.159 / Helix 1.1.1. The factory private ABI and assertion sites were audited against the new ELF; Helix is rebuilt from its pinned 1.1.1 source with the shared native renderer. Unknown binaries and mismatched Helix assets remain rejected.

The large-model parser and machine-layer following belong to `gpu`. The camera compatibility guard belongs to `gui-remote`. Live fan apply belongs to `fancurves`. `gui` merges the UI features; `stock-ui` merges the complete feature tips, including audio and Balanced compatibility. Preserve these ancestry relationships and published history. Passing an offline test or firmware build does not constitute a printer deployment or live acceptance.

`71-ui-gpu` owns GPU startup, shared GPU output, widget renderers, the G-code library, presentation and the Helix adapter. `72-stock-ui` owns only the factory G-code controls and lifecycle adapter. It does not keep a second parser, camera or rendering engine. See [GPU architecture](gpu-architecture.md) for tested behavior, failure handling and measurements.

The existing `stock-ui.yaml` builds the seven delivery branches and verifies the pinned Helix artifact where required. Artifacts contain the firmware and SHA256SUMS. The workflow does not create PRs, publish releases or flash printers.

Balanced plus reduced current remains distinct from current upstream: both upstream enable paths still reject the combination. Remove the patch only after upstream supports both enable orders with the same intended restrictions.

`gui-gcode`, `gui-gpu`, `fan-curves`, `feature/max-speed-reduced-current`, `feature/snd-aloop`, `auxmic` and `personal-ui` are historical references. Native widget drawing has graduated into `gpu`; the old `gui-gpu` compositor and automated recreation research are not the production implementation. No historical branch needs to be merged merely to obtain the new renderer.
