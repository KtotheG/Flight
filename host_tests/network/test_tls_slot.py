"""Compile the frame trial's actual HTTPS admission and release paths."""
from pathlib import Path
import subprocess
import tempfile

source = (Path(__file__).resolve().parents[2] / "main/network.c").read_text()
code = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#define FLIGHT_FRAME_TRIAL 1
#define pdTRUE 1
#define pdMS_TO_TICKS(ms) (ms)
#define ESP_LOGI(tag, fmt, ok, elapsed) ((void)(elapsed))
static int64_t esp_timer_get_time(void) { return 0; }
typedef struct { int status, retry_after_s; bool timed_out; } flight_http_result;
typedef int SemaphoreHandle_t;
static int background_slot, traffic_slot, held, blocked, releases, calls;
static bool reusable_query(const char *url, const char *payload) { return false; }
static int xSemaphoreTake(int slot, int ms) {
    assert(slot && !held && (ms == 7000 || ms == 1500));
    return held = !blocked;
}
static void xSemaphoreGive(int slot) {
    assert(slot && held);
    held = 0;
    ++releases;
}
static int exchange_body(const char *url, const char *payload, int ms,
                         char **out, size_t *len, flight_http_result *info) {
    assert(held);
    ++calls;
    return 0;
}
static bool download_image(const char *url, const char *path, bool png) {
    assert(held);
    ++calls;
    return true;
}
""" + source[source.index("#ifdef FLIGHT_FRAME_TRIAL\nstatic bool take_tls_slot"):] + r"""
int main(void) {
    char *out = "invalid";
    size_t len = 5;
    flight_http_result info = {.status = 200};
    assert(!flight_https_exchange("", NULL, 0, &out, &len, &info));
    assert(!out && !len && info.timed_out && !info.status && info.retry_after_s == -1);
    background_slot = blocked = 1;
    assert(!flight_https_exchange("", NULL, 1500, &out, &len, NULL));
    assert(!flight_https_image("", "", false));
    assert(!calls && !releases);
    blocked = 0;
    assert(!flight_https_exchange("", NULL, 0, &out, &len, NULL));
    assert(flight_https_image("", "", true));
    assert(!held && calls == 2 && releases == 2);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "test"
    subprocess.run(["cc", "-std=c11", "-Wall", "-Werror", "-x", "c", "-", "-o", exe],
                   input=code, text=True, check=True)
    subprocess.run([exe], check=True)
print("PASS: TLS slot unavailable, timeout, transport failure and image success")
