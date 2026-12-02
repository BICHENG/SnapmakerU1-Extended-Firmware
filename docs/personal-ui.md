# G-code preview on the U1 touchscreen

The factory screen keeps Snapmaker's file selection, material mapping and printing controls. Tap the file image to open the full-screen G-code preview. On the printing page the image shows the live preview for supported files. Fluidd has its own viewer.

The full-screen canvas stays in place when dragged. Back is at the upper left, zoom and 2D/3D are at the upper right, and the layer and time are at the bottom. Drag the thin slider to inspect another layer. Tap **当前层** to return to the layer being printed. The selected layer is opaque, surrounding layers are translucent, and there is no printhead marker. Remaining time comes from the printer.

The GPU option in Firmware Config preserves the selected interface. The factory UI can run without GPU drawing. Helix needs its matching resource bundle on `/oem`; select it in Firmware Config if you want that interface. Both interfaces use the same G-code renderer. See [GPU and display architecture](gpu-architecture.md) for the current version pins, renderer limits and measured results.
