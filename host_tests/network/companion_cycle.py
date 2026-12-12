"""ESP-EMU-only companion power interruption. Use a disposable simulated C6
flash with the default test AP already saved, never a device credential dump.
Pass the matching C6 ELF and an ordinary rev3 P4 build with saved-ui fixtures.
"""
import argparse
import os
from pathlib import Path
import socket
import subprocess
import tempfile
import time

def control(port, command):
    with socket.create_connection(("127.0.0.1", port), timeout=5) as channel:
        channel.sendall((command + "\n").encode())
        if channel.makefile("rb").readline().strip() != b"ok":
            raise RuntimeError(f"Emulator rejected {command}")

def main():
    args = argparse.ArgumentParser(description=__doc__)
    for name in ("build", "c6_flash", "c6_elf", "output"):
        args.add_argument(name, type=Path)
    args.add_argument("--seconds", type=int, choices=[5,41,90], default=5)
    args.add_argument("--repeat", action="store_true", help="Interrupt again after reassociation")
    a = args.parse_args()
    expected = 3 if a.repeat else 2
    a.output.mkdir(parents=True, exist_ok=False)
    c6log = a.output / "radio.log"
    p4log = a.output / "application.log"
    harness = Path(__file__).resolve().parents[1] / "emulator/boot.sh"
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
    with tempfile.TemporaryDirectory() as tmp, c6log.open("wb") as radio:
        bridge = Path(tmp) / "bridge.sock"
        slave = subprocess.Popen([os.environ["ESP_EMU"], "--chip", "esp32c6",
            "--firmware", a.c6_flash, "--elf", a.c6_elf, "--net", "user",
            "--control-tcp", f"127.0.0.1:{port}", "--hosted", f"bridge:slave:{bridge}",
            "--timeout", "420s"], stdout=radio, stderr=subprocess.STDOUT,
            stdin=subprocess.DEVNULL)
        host = None
        try:
            for _ in range(60):
                if bridge.is_socket():
                    break
                time.sleep(.5)
            else:
                raise RuntimeError("C6 bridge did not start")
            time.sleep(2)
            control(port, "ping")
            host = subprocess.Popen(["bash", harness, a.build, "saved-ui"], env={
                **os.environ, "FLIGHT_TRIAL_SOCKET": str(bridge), "FLIGHT_EMU_LOG": str(p4log)})
            for _ in range(180):
                if b"Sta mode connected" in c6log.read_bytes():
                    break
                if host.poll() is not None:
                    raise RuntimeError("P4 stopped before association")
                time.sleep(.5)
            else:
                raise RuntimeError("Missing initial association")
            time.sleep(12)
            control(port, "en low")
            start = time.monotonic()
            time.sleep(a.seconds)
            control(port, "en high")
            print("C6 held low for %.3fs" % (time.monotonic() - start), flush=True)
            if a.repeat:
                deadline = time.monotonic() + 230
                while c6log.read_bytes().count(b"Sta mode connected") < 2:
                    if time.monotonic() >= deadline:
                        raise RuntimeError("No second association to interrupt")
                    time.sleep(1)
                time.sleep(14)
                control(port, "en low")
                time.sleep(5)
                control(port, "en high")
                print("Second fault injected", flush=True)
            if host.wait(timeout=400):
                raise RuntimeError("Application boot checks failed")
        finally:
            if host and host.poll() is None:
                host.wait(timeout=400)
            slave.terminate()
            try:
                slave.wait(timeout=5)
            except subprocess.TimeoutExpired:
                slave.kill()
                slave.wait()
    boots = p4log.read_text(errors="replace").split("Repeated local C6 timeouts, restarting to restore SDIO")
    if len(boots) != expected:
        raise RuntimeError(f"Expected {expected - 1} controlled restarts")
    for boot in boots:
        for marker in ("UI ready, home=READY", "range=2.5 NM, mode=photo, theme=1, ring=3", "sta ip:"):
            if marker not in boot:
                raise RuntimeError("Missing pre- or post-fault evidence for " + marker)
    if c6log.read_bytes().count(b"Sta mode connected") < expected:
        raise RuntimeError("Missing expected C6 association")
    print("PASS: saved UI, home, association and DHCP before and after companion restart")

if __name__ == "__main__":
    main()
