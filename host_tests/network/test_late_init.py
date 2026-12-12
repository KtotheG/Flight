"""Exercise the production C6 startup decision with a controlled RPC clock."""
from pathlib import Path
import subprocess
import tempfile

source = (Path(__file__).resolve().parents[2] / "main/network.c").read_text()
start = source.index("    wifi_init_config_t config = ", source.index("esp_err_t flight_wifi_start"))
end = source.index("    if (err != ESP_OK ||", start)
harness = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
typedef int esp_err_t, wifi_mode_t, wifi_init_config_t;
enum { ESP_OK, ESP_FAIL, ESP_ERR_WIFI_NOT_INIT, OTHER };
#define WIFI_INIT_CONFIG_DEFAULT() 0
#define ESP_LOGW(...) ((void)0)
#define pdMS_TO_TICKS(t) (t)
static int initial, answer, elapsed, calls, probes;
static int64_t esp_timer_get_time(void) { return calls ? elapsed : 0; }
static void vTaskDelay(int ms) { assert(ms == 2000); }
static int esp_wifi_init(int *cfg) { assert(*cfg == 0); return calls++ ? ESP_OK : initial; }
static int esp_wifi_get_mode(int *mode) { ++probes; *mode = 0; return answer; }
static int startup(int result, int delay, int probe_result) {
    calls = probes = 0;
    initial = result;
    elapsed = delay;
    answer = probe_result;
    int err;
""" + source[start:end] + r"""
    return err;
}
int main(void) {
    assert(startup(ESP_OK, 5000000, ESP_FAIL) == ESP_OK && calls == 1 && !probes);
    assert(startup(OTHER, 5000000, ESP_OK) == OTHER && !probes);
    assert(startup(ESP_FAIL, 4899999, ESP_OK) == ESP_FAIL && !probes);
    assert(startup(ESP_FAIL, 4900000, ESP_OK) == ESP_OK && probes == 1 && calls == 1);
    assert(startup(ESP_FAIL, 5000000, ESP_ERR_WIFI_NOT_INIT) == ESP_OK && probes == 1 && calls == 2);
    assert(startup(ESP_FAIL, 5000000, ESP_FAIL) == ESP_FAIL && probes == 3 && calls == 1);
    puts("PASS: late C6 init, explicit uninitialized state, bounded timeouts and immediate errors");
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / "test.c"
    path.write_text(harness)
    binary = Path(tmp) / "test"
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                    str(path), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
