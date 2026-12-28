"""One native launch on a private X server using the pinned Lavapipe ICD."""
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import signal
import subprocess as sp
import sys
import tempfile
import time
from contextlib import contextmanager

ROOT = Path(__file__).resolve().parent
cancelled = 0


def stop(signum, _frame):
    # Defer exceptions until the child handle is owned by the context manager.
    global cancelled
    cancelled = signum


def check_cancel():
    if cancelled:
        raise SystemExit(128 + cancelled)


@contextmanager
def child(args, **kwargs):
    check_cancel()
    process = sp.Popen(args, **kwargs)
    try:
        yield process
    finally:
        if process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=5)
            except sp.TimeoutExpired:
                process.kill()
        print(f"{Path(args[0]).name} pid={process.pid} reaped exit={process.wait()}", flush=True)


def render(usr, work, home, args):
    number = str(300 + secrets.randbelow(20000))
    display = ":" + number
    socket = Path("/tmp/.X11-unix") / ("X" + number)
    if socket.exists():
        raise RuntimeError("display already in use")
    authority = home / "auth"
    authority.touch(mode=0o600)
    # Resolve the loader-relative Debian ICD without overriding the ELF RUNPATH.
    icd = json.loads((usr / "share/vulkan/icd.d/lvp_icd.json").read_text())
    icd["ICD"]["library_path"] = str(usr / "lib/x86_64-linux-gnu/libvulkan_lvp.so")
    driver = home / "lvp.json"
    driver.write_text(json.dumps(icd))
    env = dict(PATH="/usr/bin:/bin", LANG="C.UTF-8", HOME=str(home), XDG_RUNTIME_DIR=str(home),
               ERGO_STUDIO_HOME=str(home / "ergo"), VK_DRIVER_FILES=str(driver),
               ERGO_STUDIO_FONT=str(usr / "share/fonts/opentype/ipafont-gothic/ipag.ttf"),
               XAUTHORITY=str(authority), DISPLAY=display)
    sp.run(["xauth", "-q"], text=True, input=f"add {display} . {secrets.token_hex(16)}\n",
           env=env, cwd=work, timeout=5, check=True)
    server = [usr / "bin/Xvfb", display, "-screen", "0", "1600x1000x24",
              "-nolisten", "tcp", "-auth", authority]
    with child(server, env=env, cwd=work) as xvfb:
        for _ in range(100):
            check_cancel()
            if xvfb.poll() is not None:
                raise RuntimeError("Xvfb exited during startup")
            if socket.exists():
                break
            time.sleep(0.05)
        else:
            raise TimeoutError("Xvfb startup")
        with (work / "app.log").open("xb") as log, child(
            [ROOT / "ergo_studio", *args], env=env, cwd=work, stdout=log, stderr=sp.STDOUT
        ) as app:
            deadline = time.monotonic() + 35
            while app.poll() is None:
                check_cancel()
                if xvfb.poll() is not None or time.monotonic() >= deadline:
                    raise RuntimeError("lost X server or exceeded capture timeout")
                time.sleep(0.05)
            if app.returncode:
                raise RuntimeError("capture failed, see app.log")
    if xvfb.returncode or socket.exists():
        raise RuntimeError("Xvfb did not shut down cleanly")


def capture(sysroot, work):
    route = json.loads((ROOT / "ergo-studio-vulkan.json").read_text())
    if (route["schema_version"] != 1 or route["service_code"] != "ergo-studio"
            or route["entry_args"] != ["--capture-vulkan-rgba"] or route["encode"]["audio"] is not False):
        raise ValueError("unexpected capture contract")
    work.mkdir(mode=0o700)
    with tempfile.TemporaryDirectory(dir=work) as home:
        render(sysroot / "usr", work, Path(home), route["entry_args"])
    check_cancel()
    evidence = re.search(r"^capture frame=5 device=llvmpipe .* type=4 vkFormat=50 size=1280x800 "
                         r"bytes=4096000 epoch_ms=\d+$", (work / "app.log").read_text(), re.M)
    raw = (work / "frame.rgba").read_bytes()
    if not evidence or len(raw) != route["output"]["size_bytes"] or len(raw) != 4096000:
        raise ValueError("unexpected device, format or frame size")
    print(evidence.group())
    # The argument array comes from the versioned, checksummed contract in this package.
    sp.run(["ffmpeg", *route["encode"]["argv"]], check=True, cwd=work, timeout=20)
    png = "studio-vulkan.png"
    probe = sp.check_output(["ffprobe", "-v", "error", "-count_frames", "-show_streams",
                             "-of", "json", png], cwd=work, timeout=20)
    stream, = json.loads(probe)["streams"]
    if [stream[k] for k in ("codec_name", "width", "height", "pix_fmt", "nb_read_frames")] != [
            "png", 1280, 800, "rgba", "1"]:
        raise ValueError("unexpected PNG stream")
    decoded = sp.check_output(["ffmpeg", "-v", "error", "-nostdin", "-i", png, "-an", "-frames:v",
                               "1", "-f", "rawvideo", "-pix_fmt", "rgba", "-"], cwd=work, timeout=20)
    if raw != decoded:
        raise ValueError("lossless readback mismatch")
    check_cancel()
    (work / "probe.json").write_bytes(probe)
    for name in ("frame.rgba", png):
        data = (work / name).read_bytes()
        print(hashlib.sha256(data).hexdigest(), len(data), name)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit("usage: capture.py SYSROOT NEW_OUTPUT_DIR")
    os.umask(0o077)
    for sig in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
        signal.signal(sig, stop)
    sp.run(["sha256sum", "--quiet", "-c", "SHA256SUMS"], check=True, cwd=ROOT)
    capture(Path(sys.argv[1]).resolve(strict=True), Path(sys.argv[2]).resolve())
