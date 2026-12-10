# Ideogram 4.6 Dev on the ASUS Zenbook A16

An independent project exploring local image generation and editing on the Snapdragon X2 Elite Extreme Zenbook A16 (UX3607OA) running Omarchy Linux.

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

### Component checks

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
