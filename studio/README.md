# A16 Photo Studio

![A16 Photo Studio showing a masked recolor of the example photo](editor.png)

Open **A16 Photo Studio** from the app launcher, or run `a16-studio [PHOTO]`. It opens the included NASA astronaut photo when launched without a path.

1. Click **Select**, then click the garment. The selection grows through connected pixels with similar colors and stops at sharp transitions. Adjust **Tolerance** for the next click. Additional clicks add to the selection, including pieces separated by a strap or badge.
2. Use **Brush** and **Erase** to refine the turquoise overlay. Change the brush size for seams. **Save mask** and **Load mask** reuse a grayscale selection with the same oriented photo dimensions.
3. Pick a swatch, use **Pick color**, or enter an RGB hex code and press **Apply color**. This uses the existing CPU recoloring tool and preserves shading.
4. For a generated edit, choose **Ideogram**, describe the change, select the model canvas size, and press **Generate edit**. The app uses the trimmed mask crop. It connects to an existing local editor server when available, otherwise starts a private server on demand and keeps it warm until the app closes.
5. Use **Original**, **Selection**, and **Result** to compare. **Export PNG** saves the edited photo at its original pixel dimensions. Each edit starts from the opened photo, so successive colors can be compared without accumulating changes.

The click tool uses color and connectivity. Patterned clothing, deep shadows, and nearby objects of similar color can require multiple clicks or brush correction. The interactive mask grid uses up to 1536 pixels on its longest edge and is scaled back for export. Brush size is in source-photo pixels.

| Shortcut | Action |
| --- | --- |
| W / B / E | Select / brush / erase |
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

The offscreen suite opens the real window, clicks the photo, paints and erases, applies color, switches views, and types into the prompt. It also checks mask round trips, export protection, undo/redo, themes, and translations. With the weights and tuned server installed, run the optional two-edit GPU test:

```sh
QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software A16_TEST_MODEL=1 build/a16-studio_tests localModelSession
```

The example photo depicts astronaut Eileen Collins and comes from [scikit-image's NASA astronaut sample](https://github.com/scikit-image/scikit-image/blob/v0.25.2/skimage/data/astronaut.png). The desktop scaffold follows Omarchy's application templates. The portal file chooser is adapted from [Omacut](https://github.com/omacom/omacut).
