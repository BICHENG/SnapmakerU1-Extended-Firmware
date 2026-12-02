# Remote touchscreen over WebRTC

`/screen/` receives H.264 video and sends touch over the same WebRTC connection. HTTP serves the page, authentication and signalling. It also provides diagnostic PNG snapshots and the loopback `/touch` endpoint on port 8092.

With the GPU display package, the presenter publishes complete frames to `/run/ui-frame`. `fb-mpp` encodes the latest complete frame with Rockchip MPP and feeds `stream-screen-webrtc`. Without that producer the encoder uses the visible framebuffer. Video encoding does not depend on the Mali GPU option.

A page reload reuses the tab's owner identity with a newer generation. The server retires the older session; the browser also tries to close obsolete sessions and retries transient limits. Separate viewer tabs keep separate session identities.

`keepalive` carries reliable press, hold and release messages. `screen-motion` is unordered and does not retransmit. The browser keeps only the latest pending position and falls back to the reliable channel when the motion channel is unavailable. The receiver rejects stale positions and grants control to one viewer; a disconnect or expired two-second lease releases its press.

Enable it in Firmware Config. See [Remote screen access](../../../docs/remote_screen.md) for setup and troubleshooting.
