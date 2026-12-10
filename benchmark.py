"""Time a square Ideogram reference edit on Linux."""

import argparse
from contextlib import contextmanager
from pathlib import Path
import resource
import subprocess
from tempfile import TemporaryDirectory
import time


@contextmanager
def prepared_reference(path, longest_edge):
    if longest_edge is None:
        yield path
        return
    try:
        from PIL import Image
    except ImportError:
        raise SystemExit("--reference-size requires Pillow") from None
    with TemporaryDirectory() as directory:
        reference = path
        with Image.open(path) as image:
            if max(image.size) > longest_edge:
                reference = Path(directory) / "reference.png"
                resized = image.convert("RGB")
                resized.thumbnail((longest_edge, longest_edge), Image.Resampling.LANCZOS)
                resized.save(reference)
        yield reference


def main():
    models = Path(__file__).resolve().parent / "models"
    checkpoints = {
        "int8": models / "diffusion_models/ideogram_4.6_int8_convrot.safetensors",
        "q4": models / "diffusion_models/ideogram_4.6-Q4_K_M.gguf",
    }
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path, help="astronaut reference PNG")
    parser.add_argument("output", type=Path, help="new output PNG")
    parser.add_argument("--cli", default="sd-cli", help="path to the built sd-cli")
    parser.add_argument("--backend", default="vulkan0", choices=("vulkan0", "cpu"))
    parser.add_argument("--steps", type=int, default=12, help="Euler sampling steps (default: 12)")
    parser.add_argument(
        "--size", type=int, choices=(256, 384, 512), default=512,
        help="output width and height in pixels (default: 512)",
    )
    parser.add_argument(
        "--reference-size", type=int,
        help="limit the reference photo's longest edge in pixels (requires Pillow)",
    )
    parser.add_argument(
        "--weights",
        choices=checkpoints,
        default="q4" if checkpoints["q4"].is_file() else "int8",
        help="diffusion checkpoint format (prefers Q4 when installed)",
    )
    args = parser.parse_args()
    if args.steps < 1:
        parser.error("--steps must be positive")
    if args.reference_size is not None and args.reference_size < 1:
        parser.error("--reference-size must be positive")
    diffusion = checkpoints[args.weights]
    encoder = models / "text_encoders/Qwen3-VL-8B-Instruct-Q4_K_M.gguf"
    vae = models / "vae/flux2-vae.safetensors"
    for path in (args.reference, diffusion, encoder, vae):
        if not path.is_file():
            parser.exit(1, f"Missing file: {path}\n")
    if args.output.exists():
        parser.exit(1, f"Choose a new output path: {args.output}\n")

    command = [
        args.cli,
        "--backend", args.backend,
        "--diffusion-model", diffusion,
        "--llm", encoder,
        "--vae", vae,
        "-p", "Change the astronaut's orange suit to deep blue. Keep everything else the same.",
        "-W", str(args.size), "-H", str(args.size), "--steps", str(args.steps), "-s", "42",
        "--params-backend", "disk", "--mmap",
        "-o", args.output,
    ]
    if args.backend == "vulkan0":
        command.extend(["--max-vram", "vulkan0=10"])
    start = time.monotonic()
    with prepared_reference(args.reference, args.reference_size) as reference:
        result = subprocess.run([*command, "--ref-image", reference])
    elapsed = time.monotonic() - start
    peak_kib = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss
    print(f"Elapsed {elapsed:.1f} s, peak process RSS {peak_kib / 1024**2:.2f} GiB")
    result.check_returncode()
    if not args.output.is_file() or not args.output.stat().st_size:
        parser.exit(1, f"The runtime did not write {args.output}\n")


if __name__ == "__main__":
    main()
