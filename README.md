# Ideogram 4.6 Dev on the ASUS Zenbook A16

An independent project exploring local image generation and editing on the Snapdragon X2 Elite Extreme Zenbook A16 (UX3607OA) running Omarchy Linux.

## Desktop photo editor

A16 Photo Studio lets you select a garment, zoom in to refine its edges, and preview colors with a draggable before/after divider. You can also run a local Ideogram prompt edit, follow its sampling progress, and cancel it from the editor. Export saves the edited photo at its original resolution. [Build, launch, and use the editor](studio/README.md)

## Model files

Ideogram maintains the inference code on GitHub and distributes the weights on Hugging Face. Sign in to Hugging Face and accept Ideogram’s model terms to download the weights. Store downloaded files in `models/` at the root of this repository. Git ignores that directory.

- [Ideogram’s inference code and documentation](https://github.com/ideogram-oss/ideogram4.6)
- [Official Ideogram 4.6 Dev weights](https://huggingface.co/ideogram-ai/Ideogram-4.6-dev)
- [Official package with INT8 weights](https://huggingface.co/ideogram-ai/Ideogram-4.6-dev-Comfy)
- [Q4_K_M GGUF conversion for stable-diffusion.cpp](https://huggingface.co/leejet/Ideogram-4.6-dev-GGUF)
- [Ideogram’s model license](https://github.com/ideogram-oss/ideogram4.6/blob/main/model_licenses/LICENSE-IDEOGRAM-4-6-NON-COMMERCIAL)

## A16 benchmark result

On December 9, 2026, switching the diffusion checkpoint to Q4_K_M cut a local edit from **31 min 59 s to 3 min 52 s** on the Zenbook A16. Both runs used the same 512 × 512 reference, prompt, seed, runtime build, and 12 Euler steps. Both turned the astronaut’s orange suit deep blue. The pose, helmet, and shuttle stayed recognizable, with small differences in the face and patches. [Original photograph](https://raw.githubusercontent.com/scikit-image/scikit-image/v0.25.2/skimage/data/astronaut.png) · [Q4 edit](results/astronaut-blue-q4-512.png) · [INT8 edit](results/astronaut-blue-512.png)

| One local edit per format, seed 42 | Q4_K_M GGUF | INT8 ConvRot |
| --- | ---: | ---: |
| End-to-end wall time, including model loading and PNG save | 232.2 s | 1,919.3 s |
| Euler sampling, 12 steps | 219.04 s | 1,905.99 s |
| Peak process RSS | 6.79 GiB | 8.65 GiB |
| Peak memory charged to the benchmark service (Linux cgroup) | 15.84 GiB | 18.10 GiB |
| Peak swap charged to the service | 0 B | 0 B |

Both runs selected the Adreno X2-90 through Mesa Turnip (Vulkan 1.4.363). GPU engine counters show where the speedup came from. During Q4 step 3, the GPU was active for 17.57 of 17.61 seconds. During INT8 step 5, the GPU was active for 2.29 of 158 seconds and the process accumulated 2,203 CPU-seconds across cores.

### Four-step edit

With the same Q4 model, photo, prompt, and seed, `--steps 4` produced a deep-blue suit in **85.9 seconds** end to end, about 2.7× faster than the 12-step Q4 run. The face, patches, helmet, and shuttle remain recognizable in this example. The four-step setting is optional. [Four-step image](results/astronaut-blue-q4-4step.png) · [Twelve-step image](results/astronaut-blue-q4-512.png)

### Adreno X2-90 Vulkan tuning

The [A16 Vulkan patch](patches/adreno-x2-90-matmul.patch) changes how ggml divides a 64 × 64 matrix output tile among GPU threads. On the Adreno X2-90 with Mesa Turnip and 64-lane subgroups, the tuned kernel assigns that tile to one subgroup. The diffusion model uses these matrix multiplications in every sampling step.

On December 10, 2026, the tuned build cut mean end-to-end time from **89.8 s to 66.2 s** (26.3% less time) on the four-step, 512 × 512 Q4_K_M edit. The comparison used one binary, switched its Vulkan layout at process start, and ran each layout twice in opposite orders. All four decoded RGB images matched pixel for pixel. Both image processing and text encoding used Vulkan. The system had Mesa Turnip 26.3.1.

| Run order | Upstream layout | A16 layout |
| --- | ---: | ---: |
| Upstream first | 85.7 s | 64.3 s |
| A16 first | 93.9 s | 68.1 s |
| Mean | **89.8 s** | **66.2 s** |

To build it, follow the pinned runtime checkout below. After updating its submodules and before running CMake, apply the patch from the runtime checkout. Set the path in the first line to your copy of this benchmark repository.

```sh
a16_repo="$HOME/A16-Ideogram-4.6-dev-snapdragon"
git -C ggml apply --check "$a16_repo/patches/adreno-x2-90-matmul.patch"
git -C ggml apply "$a16_repo/patches/adreno-x2-90-matmul.patch"
```

After building, you can install the tuned executable as `sd-cli-a16` with `install -Dm755 "$SD_CLI" "$HOME/.local/bin/sd-cli-a16"`. Run the four-step edit from the benchmark repository with `python benchmark.py --cli "$SD_CLI" --weights q4 --steps 4 reference.png edited.png`. To compare with the upstream layout using the same binary, prefix that command with `GGML_VK_DISABLE_A16_TUNING=1` and use a fresh output filename.

### Faster previews

The tuned GPU build can use different sizes for the reference and output. On the astronaut edit, a 256-pixel reference produced a blue suit in under 20 seconds at preview size. At 512 × 512 output, reducing the reference size softened the face and suit patches. Keep the full reference when those details matter.

| Reference | Output | Elapsed time, Q4, three Euler steps |
| --- | --- | --- |
| 256 × 256 | 256 × 256 | 19.8 s |
| 256 × 256 | 384 × 384 | 29.2 s |
| 256 × 256 | 512 × 512 | 45.8 s |
| 512 × 512 | 384 × 384 | 38.9–39.0 s |
| 512 × 512 | 512 × 512 | 51.7–54.5 s in the comparison runs |

`--reference-size` uses Pillow to resize a temporary copy, preserves the aspect ratio, and includes resizing in the elapsed time. Omit it to use the original photo. To reproduce the fastest preview, run the following in the benchmark directory.

```sh
python benchmark.py --cli sd-cli-a16 --weights q4 --steps 3 --size 256 --reference-size 256 reference.png preview.png
```

### Reuse the model for a session of edits

For several edits in a row, build the `sd-server` target in the same patched runtime checkout as `sd-cli` (`cmake --build build --target sd-server -j4`). A persistent server reuses loaded model components. When the photo and prompt match, it can also reuse the encoded prompt across seeds. In two local sessions with a 256 × 256 photo and output, the first request took 19.0–20.5 s and a new color prompt took 12.2–13.4 s. Changing just the seed took 12.5 s in one verified run. All used three Euler steps.

With the full 512 × 512 photo and output, changing the suit to green took 48.8 s on the warm server and 55.6 s in a fresh CLI process. The two outputs matched pixel for pixel. Diffusion sampling accounted for 41.1 s of the warm request.

Start the local server from this repository. The helper uses the tuned A16 server in `PATH` or the local A16 build directory. For another build location, pass `--server /path/to/sd-server`. The client requires Pillow and curl. Press Ctrl+C in the server terminal to release the model after editing.

```sh
python edit.py serve
```

Use another terminal for edits. With the original astronaut photo in `reference.png`, the following requests use the same server. The first renders a preview, the second transfers the generated hue to the selected fabric at the original photo dimensions, and the third regenerates the full frame. Each command expects a new output filename.

```sh
prompt="Change the astronaut's orange suit to bright green. Keep everything else the same."
python edit.py edit reference.png preview.png --prompt "$prompt"
python edit.py edit reference.png shirt.png --mask results/astronaut-suit-mask.png --recolor --prompt "$prompt"
python edit.py edit reference.png full.png --size 512 --prompt "$prompt"
```

### Editing a garment at the original photo size

If you already know the color, the `color` command works directly on the masked photo using Pillow on the CPU. It accepts color names or RGB hex codes and runs without the model server. It maps the fabric's median brightness to the chosen color, retains shadows and highlights, and blends soft mask edges. Black and white reserve a little tonal range for visible folds.

```sh
python edit.py color reference.png forest-green.png --mask results/astronaut-suit-mask.png --color '#228b22'
```

Eight forest-green edits on the A16 took a median **0.136 s** from launching Python to process exit, including reading the photo and mask and saving a 512 × 512 PNG. All 194,403 pixels outside the mask matched the original. This timing assumes the mask is already prepared. Use the prompt-based editor for changes that require the model to generate patterns or material details. [View the CPU recolor](results/astronaut-forest-green.png)

Supply a grayscale mask matching the oriented photo, with white on the garment, black on areas to preserve, and gray at soft edges. The [example mask](results/astronaut-suit-mask.png) is specific to the original 512 × 512 astronaut photo. The client crops around the selection, includes context, and fits the crop into the model canvas (256 × 256 by default). It blends the result back at the original coordinates. Mask preparation time is separate from the edit timings.

Use `--recolor` for a single hue on colored fabric. It takes the dominant hue from the generated patch and applies it to the source fabric while preserving texture, saturation and brightness. For patterns, neutral colors, or structural edits, omit that flag to blend the generated pixels directly. A tighter mask preserves more of the surroundings. [Example recolor](results/astronaut-green-masked.png)

In a matched warm-server session, the texture-preserving recolor took 13.5 s and the full-frame green edit took 48.4 s using the same source, prompt and seed. Both output files were 512 × 512. Two repeats of the recolor with the conditioning cached took 11.3 s each. The direct masked edit took 12.4 s in a separate session. These times include reading the photo, preparing the crop, making the request, compositing and saving the PNG as applicable. All 194,403 pixels outside the nonzero mask matched the source exactly. Thin warm-colored edges remain where the mask misses the fabric.

For prompt-based edits to a narrow region, add `--trim-padding`. The client keeps the same long edge and rounds the short edge up to the next 32 pixels, with a minimum of 64. This reduces both reference encoding and diffusion work. The generated detail can change with the canvas shape, even at the same seed. With the supplied sleeve mask, the model works at 160 × 256 and the client composites back to the 512 × 512 original.

```sh
python edit.py edit reference.png sleeve.png --mask results/astronaut-sleeve-mask.png --trim-padding \
  --prompt "Change the astronaut's orange suit to bright green. Keep everything else the same."
```

After warming both canvas sizes, the three-step green sleeve edit averaged **8.06 s** at 160 × 256 and **12.42 s** at 256 × 256 (two runs each in opposite order). Both produced a green sleeve and preserved every pixel outside the mask. A separate request for a blue sleeve with two white stripes failed to produce the requested pattern on either canvas. [View the Ideogram sleeve edit](results/astronaut-green-sleeve.png)

### Additional GPU kernel trial

We compiled an isolated variant that doubled the reduction tile depth for the existing X2-90 medium matrix multiplication layout (16 to 32 for the regular path, 32 to 64 for the quantized path). Four three-step, 512 × 512 blue edits ran in baseline / candidate / candidate / baseline order. The existing kernel took 51.5 and 51.6 s. The candidate took 70.2 and 69.9 s. All four images matched pixel for pixel. The published patch and default server use the faster existing layout.

A later compiled trial tested three more variants on two actual model weight matrices. Splitting the output tile between two 64-lane subgroups along rows or columns slowed both projections. Halving the regular kernel's reduction depth from 16 to 8 tied the baseline on the matrix tests. In four complete 512 × 512 edits the existing build took 54.9 and 56.0 s and the shorter-depth candidate took 56.8 and 56.0 s. The four images matched pixel for pixel. The default remains the earlier single-subgroup implementation.

### Component checks

An earlier paired four-step, 512 × 512 test on the Hexagon-enabled CLI placed only Qwen3-VL prompt encoding on the NPU. The GPU-only run took 85.3 s, including 3.45 s for the prompt. The hybrid run took 83.5 s, including 1.57 s for the prompt. Diffusion took about 74.5 s in both. This was one pair on an earlier build. The resulting images differed by an average of 0.23 per RGB channel on a 0–255 scale.

Two components also ran independently on the A16 with the weights listed below.

| Component check | Result |
| --- | --- |
| Encode the suit-recolor prompt with Qwen3-VL | Produced the conditioning tensor in 8.21 s |
| Encode and reconstruct the 512 × 512 reference with the FLUX.2 VAE | 2.26 s to encode, 4.78 s to decode, 34.89 dB PSNR against the input |

These are individual component timings reported by the runtime. Both checkpoint formats use the same encoder, VAE, and 12-step edit recipe. [Upstream runtime support and recipe](https://github.com/leejet/stable-diffusion.cpp/pull/2565)

## Reproduce the 512 × 512 edit

Build the CLI with CMake, Ninja, a C++ compiler, Vulkan and SPIR-V headers, the Vulkan loader, and `glslc`. The pinned revision includes Ideogram 4.6 reference editing.

```sh
git clone https://github.com/leejet/stable-diffusion.cpp
cd stable-diffusion.cpp
git checkout 1f843098c1f25f432846aa7e4fc11011b53ff51c
git submodule update --init --recursive
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DSD_VULKAN=ON -DSD_WEBP=OFF -DSD_WEBM=OFF
cmake --build build --target sd-cli -j4
export SD_CLI="$PWD/build/bin/sd-cli"
"$SD_CLI" --list-devices
```

From the A16 benchmark repository, download the Q4 diffusion model, Qwen3-VL encoder, and FLUX.2 VAE using the Hugging Face CLI. An existing INT8 setup only needs the first download.

```sh
hf download leejet/Ideogram-4.6-dev-GGUF ideogram_4.6-Q4_K_M.gguf --revision b04f25e3dbe125cfbcd83d4eeea372eef9ebd70b --local-dir models/diffusion_models
hf download unsloth/Qwen3-VL-8B-Instruct-GGUF Qwen3-VL-8B-Instruct-Q4_K_M.gguf --revision b93a7ee713758252c555be4210c00540df954dc2 --local-dir models/text_encoders
hf download Comfy-Org/flux2-dev split_files/vae/flux2-vae.safetensors --revision 9630c1b4b6e690497ae0c19bb6b1b35d4ebedcb7 --local-dir models
mkdir -p models/vae
mv models/split_files/vae/flux2-vae.safetensors models/vae/
```

Use the NASA astronaut photograph distributed by scikit-image. The benchmark defaults to Q4 when installed and supports INT8-only installations. It requests a blue suit, uses seed 42 and 12 steps, and reports elapsed wall time and peak process resident memory. It memory-maps weights, loads them from disk on demand, and sets a 10 GiB Vulkan memory budget. GPU allocations can consume shared system memory outside the process RSS measurement.

```sh
run_dir=$(mktemp -d)
curl -fLsS https://raw.githubusercontent.com/scikit-image/scikit-image/v0.25.2/skimage/data/astronaut.png -o "$run_dir/reference.png"
python benchmark.py --weights q4 --cli "$SD_CLI" "$run_dir/reference.png" "$run_dir/edited.png"
```

To repeat the original INT8 run, accept the terms in the official Comfy model repository, sign in with `hf auth login`, and use a separate output filename.

```sh
hf download ideogram-ai/Ideogram-4.6-dev-Comfy diffusion_models/ideogram_4.6_int8_convrot.safetensors --revision d93b2476272e07ca999f8931ed950b7d8691c2ac --local-dir models
python benchmark.py --weights int8 --cli "$SD_CLI" "$run_dir/reference.png" "$run_dir/edited-int8.png"
```

## License

The scripts, patches, notes and measurements in this repository are released under the [MIT License](LICENSE). [`patches/adreno-x2-90-matmul.patch`](patches/adreno-x2-90-matmul.patch) modifies ggml as used by stable-diffusion.cpp, both MIT licensed. [`studio/`](studio/LICENSE) carries its own MIT notice for the Omarchy app-template starter files. The Ideogram 4.6 weights are not included and are licensed separately.
