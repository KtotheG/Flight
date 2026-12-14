#!/usr/bin/env python3
"""Build production network.c against deterministic host Wi-Fi, RTOS and HTTP doubles."""
from pathlib import Path
import os
import subprocess
import tempfile

here = Path(__file__).resolve().parent
root = here.parents[1]
data = root / "components/flight_data"

with tempfile.TemporaryDirectory() as tmp:
    headers = Path(tmp)
    (headers / "freertos").mkdir()
    for name in ("esp_err", "esp_crt_bundle", "esp_event", "esp_http_client",
                 "esp_netif", "esp_netif_sntp", "esp_wifi", "esp_heap_caps",
                 "freertos/FreeRTOS", "freertos/semphr", "freertos/task"):
        (headers / (name + ".h")).touch()
    binary = headers / "test"
    subprocess.run([
        os.environ.get("CC", "cc"), "-std=c11", "-D_POSIX_C_SOURCE=200809L",
        "-Wall", "-Wextra", "-Werror", "-fsanitize=undefined", "-fno-sanitize-recover=all",
        "-I", str(headers), "-I", str(root / "main"), "-I", str(data / "include"),
        str(here / "test_network.c"), str(data / "flight_http_headers.c"),
        str(data / "flight_cache.c"), str(data / "flight_netdiag.c"), "-o", str(binary)
    ], check=True)
    diag = headers / "netdiag"
    subprocess.run([
        os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
        "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-I", str(data / "include"),
        str(here / "test_netdiag.c"), str(data / "flight_netdiag.c"), "-o", str(diag)
    ], check=True)
    subprocess.run([str(diag)], check=True, timeout=10)
    for args in (["mutex"], ["worker"], ["sntp"], []):
        subprocess.run([str(binary), *args], check=True, timeout=10)
