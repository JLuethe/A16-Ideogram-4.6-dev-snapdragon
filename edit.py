"""Run local Ideogram edits or recolor masked fabric with an RGB swatch."""

import argparse
import base64
import http.client
from io import BytesIO
from itertools import accumulate
import json
import os
from pathlib import Path
import select
import shutil
import socket as sockets
import sys
import subprocess
import tempfile
import time

from PIL import Image, ImageChops, ImageColor, ImageOps


def serve(args):
    models = args.models.resolve()
    server = args.server or shutil.which("sd-server-a16")
    if not server:
        cached = Path.home() / ".cache/a16-ideogram/stable-diffusion.cpp/build/bin/sd-server-a16"
        if not cached.is_file():
            raise SystemExit("Set --server to your tuned sd-server executable.")
        server = str(cached)
    cmd = [
        server, "--listen-ip", str(args.socket), "--model-dir", str(models),
        "--diffusion-model", str(models / "diffusion_models/ideogram_4.6-Q4_K_M.gguf"),
        "--llm", str(models / "text_encoders/Qwen3-VL-8B-Instruct-Q4_K_M.gguf"),
        "--vae", str(models / "vae/flux2-vae.safetensors"),
        "--backend", "vulkan0", "--params-backend", "vulkan0", "--max-vram", "vulkan0=10",
        "--mmap", "--conditioning-cache-size", "2", "--steps", "3", "-s", "42",
    ]
    os.execvp(cmd[0], cmd)


def studio_job(socket_path, png, canvas, prompt, seed):
    """Run one native server job. Studio sends cancel on stdin and reads JSON progress."""
    def request(method, route, data=None):
        connection = http.client.HTTPConnection("localhost", timeout=15)
        try:
            connection.sock = sockets.socket(sockets.AF_UNIX, sockets.SOCK_STREAM)
            connection.sock.settimeout(15)
            connection.sock.connect(str(socket_path))
            connection.request(method, route, json.dumps(data) if data is not None else None,
                               {"Content-Type": "application/json"})
            response = connection.getresponse()
            body = json.load(response)
            if response.status >= 400:
                raise RuntimeError(str(body.get("error", response.reason)))
            return body
        finally:
            connection.close()

    job = request("POST", "/sdcpp/v1/img_gen",
                  {"prompt": prompt, "width": canvas[0], "height": canvas[1], "seed": seed,
                   "ref_images": [base64.b64encode(png).decode("ascii")], "output_format": "png"})
    route = "/sdcpp/v1/jobs/" + job["id"]
    cancelled = False
    terminal = False
    try:
        previous = None
        while True:
            snapshot = request("GET", route)
            status = snapshot["status"]
            progress = snapshot.get("progress") or {}
            event = {key: progress.get(key) for key in ("stage", "completed", "total")}
            event["stage"] = event["stage"] or status
            if event != previous:
                print(json.dumps(event), flush=True)
                previous = event
            if status in ("completed", "cancelled", "failed"):
                terminal = True
                if cancelled or status == "cancelled":
                    raise SystemExit(130)
                if status == "failed":
                    raise RuntimeError(str(snapshot.get("error")))
                return snapshot["result"]["images"][0]["b64_json"]
            if cancelled:
                time.sleep(0.25)
            elif select.select([sys.stdin], [], [], 0.25)[0]:
                command = sys.stdin.readline()
                if not command or command.strip() == "cancel":
                    request("POST", route + "/cancel")
                    cancelled = True
    finally:
        if not terminal and not cancelled:
            try:
                request("POST", route + "/cancel")
            except (OSError, ValueError, RuntimeError, http.client.HTTPException):
                pass


def request_edit(photo, side, prompt, seed, socket, trim_padding=False, studio=False):
    longest = max(photo.size)
    fitted = tuple(max(1, round(side * length / longest)) for length in photo.size)
    scaled = photo.resize(fitted, Image.Resampling.LANCZOS)
    # Ideogram 4.6 aligns its reference dimensions to 32 pixels. Keep the long edge fixed.
    canvas = (side, side)
    if trim_padding:
        canvas = tuple(max(64, (length + 31) // 32 * 32) for length in fitted)
    left, top = (canvas[0] - scaled.width) // 2, (canvas[1] - scaled.height) // 2
    frame = Image.new("RGB", canvas)
    frame.paste(scaled, (left, top))
    encoded = BytesIO()
    frame.save(encoded, "PNG")
    if studio:
        payload = studio_job(socket, encoded.getvalue(), canvas, prompt, seed)
    else:
        options = json.dumps({"seed": seed})
        result = subprocess.run([
            "curl", "--silent", "--show-error", "--fail-with-body", "--unix-socket", str(socket),
            "-F", "image=@-;filename=input.png;type=image/png", "-F", f"size={canvas[0]}x{canvas[1]}",
            "--form-string", f"prompt={prompt}<sd_cpp_extra_args>{options}</sd_cpp_extra_args>",
            "http://localhost/v1/images/edits",
        ], input=encoded.getvalue(), stdout=subprocess.PIPE)
        if result.returncode:
            raise SystemExit(result.stdout[:500].decode(errors="replace") or "Start the server with edit.py serve.")
        payload = json.loads(result.stdout)["data"][0]["b64_json"]
    with Image.open(BytesIO(base64.b64decode(payload, validate=True))) as image:
        if image.size != canvas:
            raise SystemExit(f"Unexpected server output dimensions {image.size}")
        return image.convert("RGB").crop((left, top, left + scaled.width, top + scaled.height))


def recolored_fabric(crop, patch, selection):
    # Transfer one hue from the generated garment, keeping source texture and shading.
    hue, saturation, _ = patch.convert("HSV").split()
    chromatic = saturation.point(lambda value: 255 if value >= 50 else 0)
    counts = hue.histogram(mask=ImageChops.multiply(selection, chromatic))
    if not any(counts):
        raise SystemExit("The generated region has no distinct hue. Omit --recolor.")
    # Hue wraps at 256, so reds at either end of the histogram count together.
    def nearby_count(center):
        return sum(counts[(center + offset) % 256] for offset in range(-3, 4))

    target = max(range(256), key=nearby_count)
    _, saturation, value = crop.convert("HSV").split()
    return Image.merge("HSV", (Image.new("L", crop.size, target), saturation, value)).convert("RGB")


def read_photo(path, output):
    if output.exists():
        raise SystemExit(f"Choose a new output filename: {output}")
    with Image.open(path) as image:
        photo = ImageOps.exif_transpose(image).convert("RGB")
    return photo


def read_mask(path, size):
    with Image.open(path) as image:
        mask = image.convert("L")
    if mask.size != size or mask.getbbox() is None:
        raise SystemExit("Use a nonempty grayscale mask matching the oriented photo dimensions.")
    return mask


def save_output(output, path, start):
    # Publish only a complete PNG, and preserve an existing output on concurrent runs.
    with tempfile.NamedTemporaryFile(dir=path.parent) as temp:
        output.save(temp, "PNG")
        temp.flush()
        os.link(temp.name, path)
    print(f"{output.width} x {output.height} in {time.monotonic() - start:.3f} s")


def edit(args):
    start = time.monotonic()
    photo = read_photo(args.photo, args.output)
    if args.recolor and not args.mask:
        raise SystemExit("--recolor requires a garment mask.")
    if args.mask:
        mask = read_mask(args.mask, photo.size)
        x0, y0, x1, y1 = mask.getbbox()
        margin = round(max(x1 - x0, y1 - y0) * 0.08)
        box = (max(0, x0 - margin), max(0, y0 - margin),
               min(photo.width, x1 + margin), min(photo.height, y1 + margin))
        crop = photo.crop(box)
        patch = request_edit(crop, args.size, args.prompt, args.seed, args.socket, args.trim_padding, args.studio_job)
        patch = patch.resize(crop.size, Image.Resampling.LANCZOS)
        selection = mask.crop(box)
        if args.recolor:
            patch = recolored_fabric(crop, patch, selection)
        photo.paste(patch, box, selection)
        output = photo
    else:
        output = request_edit(photo, args.size, args.prompt, args.seed, args.socket, args.trim_padding, args.studio_job)

    save_output(output, args.output, start)


def parse_color(value):
    try:
        rgb = ImageColor.getrgb(value)
    except ValueError:
        raise argparse.ArgumentTypeError("Use an RGB color name or hex code, such as '#228b22'.") from None
    if len(rgb) != 3:
        raise argparse.ArgumentTypeError("Use an RGB color without an alpha channel.")
    return rgb


def color(args):
    start = time.monotonic()
    photo = read_photo(args.photo, args.output)
    mask = read_mask(args.mask, photo.size)
    box = mask.getbbox()
    selection = mask.crop(box)
    lightness = photo.crop(box).convert("L")
    # Estimate the fabric midtone from the solid selection when available.
    core = selection.point(lambda value: 255 if value >= 128 else 0)
    counts = lightness.histogram(mask=core if core.getbbox() else selection)
    halfway = (sum(counts) + 1) // 2
    pivot = next(i for i, total in enumerate(accumulate(counts)) if total >= halfway)
    rgb = args.color
    # Reserve some tonal range for changes to pure black or white.
    if rgb == (0, 0, 0):
        rgb = (12, 12, 12)
    elif rgb == (255, 255, 255):
        rgb = (243, 243, 243)
    channels = []
    for mid in rgb:
        shadows = [round(mid * i / pivot) for i in range(pivot)]
        highlights = [round(mid + (255 - mid) * (i - pivot) / (255 - pivot))
                      for i in range(pivot + 1, 256)]
        channels.append(lightness.point(shadows + [mid] + highlights))
    photo.paste(Image.merge("RGB", channels), box, selection)
    save_output(photo, args.output, start)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(required=True)
    server = commands.add_parser("serve", help="keep the tuned model on a local Unix socket")
    server.add_argument("--server", help="path to tuned sd-server")
    server.add_argument("--models", type=Path, default=Path(__file__).resolve().parent / "models")
    server.set_defaults(run=serve)
    client = commands.add_parser("edit", help="edit a reference photo")
    client.add_argument("photo", type=Path)
    client.add_argument("output", type=Path)
    client.add_argument("--prompt", required=True)
    client.add_argument("--mask", type=Path, help="grayscale mask, white to replace, black to preserve")
    client.add_argument("--recolor", action="store_true",
                        help="transfer the generated garment's dominant hue while preserving the original texture")
    client.add_argument("--size", type=int, choices=(256, 384, 512), default=256,
                        help="model canvas side (default: 256). A masked output retains the photo dimensions.")
    client.add_argument("--studio-job", action="store_true", help=argparse.SUPPRESS)
    client.add_argument("--seed", type=int, default=42)
    client.add_argument("--trim-padding", action="store_true",
                        help="reduce the model canvas along the short edge for rectangular photos or masks")
    client.set_defaults(run=edit)
    swatch = commands.add_parser("color", help="apply a known fabric color locally using the mask and source shading")
    swatch.add_argument("photo", type=Path)
    swatch.add_argument("output", type=Path)
    swatch.add_argument("--mask", type=Path, required=True)
    swatch.add_argument("--color", type=parse_color, required=True, help="fabric midtone, e.g. navy or '#228b22'")
    swatch.set_defaults(run=color)
    for command in (server, client):
        runtime_dir = os.environ.get("XDG_RUNTIME_DIR", f"/run/user/{os.getuid()}")
        command.add_argument("--socket", type=Path, default=Path(runtime_dir) / "a16-ideogram.sock")
    args = parser.parse_args()
    if hasattr(args, "socket"):
        args.socket = args.socket.absolute()
    args.run(args)


if __name__ == "__main__":
    main()
