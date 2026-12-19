# Firmware and release profiles

Base 1f39d9720f853a7fb414c36ed1fe271ae2d4ab3e. Only the reproducible
build option comes from #25. The merged #24 installer already checks
image revision fields. It accepted four mismatched official filenames
before the guard, including uppercase spellings. Run
`python3 -B -m unittest discover -s installer` to verify all 19 cases,
including both profile directions and preservation of previous output.
Generic names still work and the internal README identifies the profile.

Local host checks passed with cJSON 1.7.19 and LVGL 9.3.0, including
52 core tests, data, phone, mocked lost-IP transitions and SDL controls.

For each of early and rev3 use two separate clean source and build
directories with ESP-IDF 5.4.5 and identical managed dependency versions.
Append sdkconfig.rev3 only for rev3. Run idf.py build and package each
result with installer/package.py using airspace-personal-7b-early.zip
or airspace-personal-7b-rev3.zip as appropriate. Compare bootloader,
partition table and application separately, then the whole ZIP.
Repeat packaging from one build only checks archive determinism.
No physical or cross-toolchain equivalence is implied.
