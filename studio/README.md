# A16 Photo Studio

![A16 Photo Studio showing a masked recolor of the example photo](editor.png)

Open **A16 Photo Studio** from the app launcher, or run `a16-studio [PHOTO]`. It opens the included NASA astronaut photo when launched without a path.

1. Choose **Select → Include** and click the garment. **Exclude** removes a connected region. Shift-click temporarily reverses the current choice. Lower **Tolerance** when a click reaches the background.
2. Scroll over a seam to zoom in up to 8×. Drag with the middle button or turn on **Pan** to move around. Choose **Fit** to see the whole photo again. Use **Brush** or **Erase** for fine corrections. **Edge softness** feathers inward by up to 24 source-photo pixels. **Save mask** includes that softness so the exported mask can be reused.
3. Choose **Color** and change the hue, swatch, or hex value. **Live color** shows a preview up to 768 pixels on its longest edge. Turn on **Compare** and drag the divider to see the original on the left and the edit on the right. **Apply color** renders at full resolution.
4. For a generated edit, choose **Ideogram**, describe the change, pick a model canvas size, and choose **Generate edit**. The editor shows the stage and sampling step reported by the server. **Cancel edit** or Escape requests cancellation for this job. The server acknowledges at a processing checkpoint and the previous result stays available. Studio connects to an existing local editor server when available, or starts its own and keeps it warm until the app closes.
5. **Result** shows the last applied edit. **Export PNG** saves it at the original photo dimensions. Each edit starts from the opened photo, so you can try several colors on the same selection.

The click tool uses color and connectivity. Patterned clothing, deep shadows, and nearby objects of similar color can require multiple clicks or brush correction. The interactive mask grid uses up to 1536 pixels on its longest edge and is scaled back for export. Brush size is in source-photo pixels.

| Shortcut | Action |
| --- | --- |
| W / B / E | Select / brush / erase |
| Shift-click | Reverse include or exclude for one click |
| Wheel / middle drag / 0 | Zoom at the pointer / pan / fit photo |
| Escape | Cancel the running model edit |
| Ctrl+Z / Ctrl+Shift+Z | Undo / redo |
| Ctrl+Enter | Apply the current color or prompt |
| Ctrl+O / Ctrl+S | Open a photo / export the result |
| F1 / Ctrl+Q | Show shortcuts / quit |

## Build and run

From this directory, run the following on an A16 with Qt 6 Base, Declarative and SVG, a C++17 compiler, CMake, a build tool, Python 3, Pillow and curl. File dialogs use the desktop portal. For model editing, install the tuned server and weights using the [project instructions](../README.md). The CPU color editor works independently.

```sh
bin/test
cmake --install build --prefix "$HOME/.local"
a16-studio
```

The installation includes the Python editing helper. The app defaults to the build checkout's `models/` directory and uses the same server discovery as `edit.py serve`. Set `A16_MODELS` to choose another model directory or `A16_EDITOR_SCRIPT` to select another copy of the helper. For headless operations, use the [Python CLI](../edit.py).

The offscreen suite opens the real window, clicks the photo, paints and erases, applies color, switches views, and types into the prompt. It also checks zoom and pan, the comparison divider, live preview updates, mask round trips, undo/redo, and translations. The optional GPU test completes an edit, cancels a second during sampling, and completes a third on the same server. Run it with the local weights and tuned server installed.

```sh
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software A16_TEST_MODEL=1 build/a16-studio_tests localModelSession
```

On the A16, the CPU preview renderer took a median of 0.76 ms for the 512 × 512 astronaut sample and 4.02 ms for a 683 × 1024 shirt photo over 30 color changes per photo. These timings cover computation and exclude display latency. Scripted clicks on the astronaut suit scored 0.84 intersection-over-union against the project mask. On two Fashionpedia garments, clicks scored 0.12 for a patterned shirt and 0.27 for a pale shirt against a pale background. Short brush corrections raised those scores to 0.55 and 0.33. [Fashionpedia validation annotations](https://github.com/cvdfoundation/fashionpedia)

The example photo depicts astronaut Eileen Collins and comes from [scikit-image's NASA astronaut sample](https://github.com/scikit-image/scikit-image/blob/v0.25.2/skimage/data/astronaut.png). The desktop scaffold follows Omarchy's application templates. The portal file chooser is adapted from [Omacut](https://github.com/omacom/omacut).
