# Standalone network probe build check

ESP-IDF 5.4.5, esp32p4. The revised standalone probe built on #7
437ab948fb0623ccfa38686b98bdf58e56b8e838 without either optional source.

For the compatibility check, export that tree to scratch. Apply the following
diffs in order with git diff -U1 from 2fd8fc3 and git apply.

* #10 acfcd202bf023b7aaf090cd2967bc6f145789037 — main/network.c and .h,
  components/flight_data/flight_http_headers.c and include/flight_http_headers.h
* #11 0360b7fb349b064aecd9ca4da71cf571abfd4ad4 — main/network.c
  and host_tests/network/test_lost_ip.py
* #21 269b172e6d551ee312236668922add973a7d11e4 — main/network.c,
  components/flight_data/flight_cache.c and include/flight_cache.h

Run idf.py reconfigure build in host_tests/emulator/network after changing
the source set. The original probe failed to find flight_cache.h. With
the revised CMake file both helper objects compiled and the probe linked.
From the scratch root, python3 host_tests/network/test_lost_ip.py passed
loss, reacquisition, duplicate loss and configured/unconfigured disconnect.

This isolates build dependencies. Full application integration, live network
continuity and physical Wi-Fi recovery remain separate gates.
