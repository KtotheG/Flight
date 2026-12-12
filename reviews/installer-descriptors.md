# Installer descriptor check — 2026-12-12

On b6dc3ce the packager accepted all four malformed fixtures despite the
expected rejection. Each had a correct segment checksum, image hash and
ESP32-P4 profile. Two had truncated first-segment descriptors (76 instead
of 80 bytes for bootloader, 252 instead of 256 for application). Two
declared a different application project, including airspace_personal_test.

The ESP-IDF headers esp_bootloader_desc.h and esp_app_desc.h fix those
sizes. The latter places project_name[32] at offset 48 in the descriptor.
The root CMake project is airspace_personal. The corrected package gate
rejects all four cases without replacing an existing archive.

- `python3 -B -m unittest discover -s installer` ran 20 tests, OK.
- Repackaged each combined rehearsal payload from source tree
  24ce72d742a3f0f28134f976b95913753a843c64 using the matching test
  manifest and sdkconfig fixture with PackageTests.set_profile.
  Both resulting archives matched the input bytes exactly.
- Early ZIP SHA-256 541c045f0ca1882a19a094e15fea17a7120c0fb3fb4891c711d915b03e1171b6
- Rev3 ZIP SHA-256 948f82a4bebf1dd9d2f24b0cbb01657cac7e4cd5305872360880b0daaae9d5a9

This checks accidental project substitution and descriptor boundaries.
It does not authenticate a build, identify same-name substitutions,
prove clean firmware reproducibility or exercise physical installation.
