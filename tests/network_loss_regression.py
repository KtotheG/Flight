#!/usr/bin/env python3
from pathlib import Path
import subprocess, tempfile
src=Path("main/network.c").read_text()
body=src[src.index("static atomic_bool online;"):src.index("esp_err_t flight_wifi_start")]
assert "esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP," in src
template="#include <assert.h>\n#include <stdbool.h>\n#include <stdint.h>\n#include <stdatomic.h>\n#include <stddef.h>\ntypedef int esp_event_base_t;\nenum {IP_EVENT=1,WIFI_EVENT=2,IP_EVENT_STA_GOT_IP=3,IP_EVENT_STA_LOST_IP=4,WIFI_EVENT_STA_DISCONNECTED=5,WIFI_EVENT_STA_CONNECTED=6};\ntypedef struct { unsigned reason; } wifi_event_sta_disconnected_t;\n#define ESP_LOGW(tag,fmt,arg) ((void)(arg))\n#define ESP_LOGI(tag,fmt) ((void)0)\nstatic int calls;\nstatic int esp_wifi_connect(void){return ++calls;}\n@@BODY@@\nint main(void){\nassert(!atomic_load(&online));\nfor(int i=0;i<10000;i++){\nwifi_event(NULL,IP_EVENT,IP_EVENT_STA_GOT_IP,NULL);assert(atomic_load(&online));\nwifi_event(NULL,IP_EVENT,IP_EVENT_STA_LOST_IP,NULL);assert(!atomic_load(&online));\nwifi_event(NULL,IP_EVENT,IP_EVENT_STA_GOT_IP,NULL);assert(atomic_load(&online));\natomic_store(&configured,true);\nwifi_event(NULL,WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,NULL);assert(!atomic_load(&online));assert(calls==i+1);\natomic_store(&configured,false);\nwifi_event(NULL,WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,NULL);assert(calls==i+1);\n}\nreturn 0;\n}\n"
with tempfile.TemporaryDirectory() as d:
 p=Path(d)/"test.c"
 p.write_text(template.replace("@@BODY@@",body))
 subprocess.run(["cc","-std=c11","-Wall","-Wextra","-Werror","-fsanitize=undefined","-fno-sanitize-recover=all",str(p),"-o",str(p.with_suffix(""))],check=True)
 subprocess.run([str(p.with_suffix(""))],check=True)
print("PASS: 10000 IP loss/recovery and disconnect cycles")
