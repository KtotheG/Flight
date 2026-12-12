# Mounted cache and LVGL stack

On the pre-merge tree 0a736ea76eea699ae539d5111a17d47e195c6086 (#7
f69dd6a and #21 269b172), ESP-IDF 5.4.5 rev3, ESP-EMU 1.4.0, an empty
mounted 8 MiB FAT16 card passed twice. Complete JPEG + PNG and JPEG alone
aborted with a stack protection fault in the JPEG/FatFS call chain.
PNG alone and both truncated by 25 bytes passed. Missing C6 is expected
for this offline fixture.

BSP 2.0.0 defaults to a 7168-byte taskLVGL stack. Using the same display
configuration with 16384 bytes passed all four scenarios. A 50 s wall
instrumented run measured 8844 bytes minimum free on taskLVGL versus
6440 bytes free on main. The observed LVGL use was 7540 bytes, 372 more
than the old default. Both sources were selected for complete images,
neither for truncated ones. The instrumentation was removed and all four
mounted scenarios passed again. This is a boot and stability check.
It does not establish correct pixels, sustained headroom with TLS active,
physical card operation or behavior with an arbitrary JPEG.

Reproduce with a matching ROM, ESP_EMU and sourced IDF environment.
Set PILLOW_PYTHON to a Python executable with Pillow and run
`bash host_tests/emulator/cache_sd.sh path/to/build`. The test creates
disposable files and leaves the user's SD card untouched.
