#!/usr/bin/env python3
"""Compile the exact production event handler with minimal ESP event mocks.
HOST only: does not simulate DHCP timer or real network/UI consumers.
"""
from pathlib import Path
import re
import subprocess
import tempfile

source = (Path(__file__).resolve().parents[2] / "main/network.c").read_text()
def function(name):
    match = re.search(r"(?m)^(?:static )?\w+ " + name + r"\([^\n]*\)\n\{", source)
    assert match, name
    start = match.start()
    pos = match.end()
    depth = 1
    while depth:
        depth += (source[pos] == "{") - (source[pos] == "}")
        pos += 1
    return source[start:pos]

for event in ("IP_EVENT_STA_GOT_IP", "IP_EVENT_STA_LOST_IP", "WIFI_EVENT_STA_DISCONNECTED"):
    assert re.search(r"esp_event_handler_register\([^,]+,\s*" + event + r",\s*wifi_event, NULL\)", function("flight_wifi_start")), event

harness = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
typedef const char *esp_event_base_t;
static const char ip[] = "IP", wifi[] = "WIFI";
#define IP_EVENT ip
#define WIFI_EVENT wifi
enum { IP_EVENT_STA_GOT_IP=1, IP_EVENT_STA_LOST_IP=2, WIFI_EVENT_STA_DISCONNECTED=3 };
static atomic_bool online, configured;
static int reconnects;
static int esp_wifi_connect(void) { ++reconnects; return 0; }
""" + function("wifi_event") + "\n" + function("flight_wifi_online") + r"""
int main(void) {
    assert(!flight_wifi_online());
    atomic_store(&configured, true);
    wifi_event(NULL, IP_EVENT, IP_EVENT_STA_GOT_IP, NULL);
    assert(flight_wifi_online());
    wifi_event(NULL, IP_EVENT, IP_EVENT_STA_LOST_IP, NULL);
    assert(!flight_wifi_online() && reconnects == 0);
    wifi_event(NULL, IP_EVENT, IP_EVENT_STA_LOST_IP, NULL);
    assert(!flight_wifi_online() && reconnects == 0);
    wifi_event(NULL, IP_EVENT, IP_EVENT_STA_GOT_IP, NULL);
    assert(flight_wifi_online());
    wifi_event(NULL, WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, NULL);
    assert(!flight_wifi_online() && reconnects == 1);
    wifi_event(NULL, IP_EVENT, IP_EVENT_STA_GOT_IP, NULL);
    assert(flight_wifi_online());
    atomic_store(&configured, false);
    wifi_event(NULL, WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, NULL);
    assert(!flight_wifi_online() && reconnects == 1);
    puts("PASS: production event handler lost-IP, reacquisition, duplicate loss, configured/unconfigured disconnect");
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / "test.c"
    path.write_text(harness)
    binary = Path(tmp) / "test"
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", str(path), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
