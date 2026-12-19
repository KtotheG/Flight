# Production network emulator coverage

Base candidate: `2fd8fc389e696386488aa8dad4d128c498f4b506` on
`codex/integration`. This adds a separate ESP-EMU target project that compiles
the candidate's actual `main/network.c` with ESP-IDF 5.4.5, ESP-Hosted 1.4.7
and Wi-Fi Remote 0.14. The probe requires the production event handler to
report DHCP, auto-reconnect after an explicit station disconnect, resolve a
public hostname, obtain synchronized time and complete certificate-validated
HTTPS requests to AviationWeather.gov, IEM and adsb.lol through
`flight_https_text`. The probe accepts HTTP 200 with a nonempty response or
HTTP 204 from each provider.

## Local checks

- `ASAN_OPTIONS=detect_leaks=0 bash host_tests/core/run_tests.sh`: passed, 4/4
  executables; 52 named test cases and 36,832 checks. Leak detection is disabled
  because LeakSanitizer fails under this sandbox tracer, as recorded in the
  earlier candidate evidence.
- `ASAN_OPTIONS=detect_leaks=0 CJSON_DIR=/tmp/flight-cjson bash host_tests/data/run_tests.sh`:
  passed, including data freshness and short-ICAO bounds regressions.
- `CJSON_DIR=/tmp/flight-cjson bash host_tests/phone/run_tests.sh`: passed.
- The ESP-IDF and ESP-EMU executables are not installed in this workspace, so
  the new P4/C6 target project has not been built or run locally. The dedicated
  workflow must pass before this experiment can be counted as successful.
- Initial PR CI reached CMake configuration and failed because the probe named
  `esp_crt_bundle` as a standalone component. ESP-IDF 5.4.5 exposes it through
  `mbedtls`; that dependency was corrected. No emulator result was produced by
  that run.
- The next CI build reached C compilation, then correctly rejected the test
  component's undeclared `esp_timer` dependency. `esp_timer` has now been added
  to the component requirements.
- The third CI run compiled and linked the P4 probe, then exited before the C6
  build. Review of the combined build script found it looked for the managed
  component and dependency lock under the build directory; IDF places both
  beside the source project. The workflow paths have been corrected. It did
  not produce an emulator result.
- The fourth run successfully built and executed the P4/C6 pair. Production
  Wi-Fi reached DHCP, reconnected after a forced disconnect, resolved DNS and
  synchronized SNTP. HTTPS to `example.com` failed in TLS with MbedTLS
  `-0x4C80` (invalid EC key), so no HTTPS pass is claimed. The probe now targets
  the actual AviationWeather.gov METAR API used by the application, to
  determine whether the failure is endpoint-specific. See run
  [48377443247](https://github.com/KtotheG/Flight/actions/runs/48377443247).
- The fifth run repeated DHCP, reconnect, DNS and SNTP successfully. TLS to
  AviationWeather.gov also failed with MbedTLS `-0x4C80`; DNS resolved it to
  `172.66.147.243`. See run
  [48378781173](https://github.com/KtotheG/Flight/actions/runs/48378781173).
- The sixth run found that adsb.lol passed with HTTP 200, while AviationWeather.gov
  and IEM failed during TLS with the same MbedTLS `-0x4C80`; it repeated after
  correcting the IEM URL encoding. The probe now enables ESP-IDF's verbose
  MbedTLS diagnostics to identify the failing key operation before changing
  production crypto settings. See run
  [48380382407](https://github.com/KtotheG/Flight/actions/runs/48380382407) and
  [48381150902](https://github.com/KtotheG/Flight/actions/runs/48381150902).
- The verbose diagnostic run then hit a stack-protection fault while writing
  its trace to UART, before completing any HTTPS request. The probe now matches
  the production 12 KB main-task stack and uses debug rather than verbose
  logging. No diagnostic result was obtained. See run
  [48382578996](https://github.com/KtotheG/Flight/actions/runs/48382578996).
- The debug-level run completed DHCP, reconnect, DNS and SNTP. Its TLS trace
  showed an expiration flag for IEM. AWC failed in the same handshake stage
  and adsb.lol succeeded. The emulator had only checked
  that the clock exceeded 2023, so the probe/workflow now records device and
  runner UTC epochs to test whether the virtual SNTP clock caused the
  expiration flag. See run
  [48383842190](https://github.com/KtotheG/Flight/actions/runs/48383842190).
- Run 48385625329 built both P4 and C6 images and recorded runner epoch
  `1796844618` and SNTP epoch `1796844632` (14 seconds later), so the emulator
  clock was current. DHCP, forced reconnect, DNS and SNTP passed again.
  `adsb.lol` returned HTTP 200
  (8,005 bytes). The IEM trace showed expired/revoked flags. AviationWeather.gov's
  certificate verified, but the handshake failed in
  `mbedtls_ecdh_make_public()` with `-0x4c80` (`ECP - Invalid private or public
  key`). The overall provider probe failed. The CI logs and artifact include
  both clock values and the TLS trace.
  [Run 48385625329](https://github.com/KtotheG/Flight/actions/runs/48385625329)
- The subsequent ECC isolation traced both failures to the ESP-IDF 5.4.5
  rev3 hardware P-256 implementation. IEM's P-256 intermediate failed to parse,
  leaving the verification result uninitialized (`0xFFFFFFFF`). That value
  accounts for the expired/revoked flags in the historical trace. The probe and
  production rev3 profile now use software ECC with certificate verification
  enabled. The production network job passed at
  `f08fef56acf4b37fffb48220379c44b782074312`.
  [ECC isolation](https://github.com/KtotheG/Flight/issues/1#issuecomment-7575909428)
  · [Run 48478527407](https://github.com/KtotheG/Flight/actions/runs/48478527407/job/148919974617)

## Review follow-up checks

- HOST: The workflow path filter matches `sdkconfig.rev3`. The build compares
  hardware ECC in the generated emulator configuration against the production
  rev3 profile. Shell checks accepted matching enabled and disabled settings
  and rejected mismatched, missing, invalid and duplicate settings. Embedded
  Bash and `bash -n host_tests/emulator/network/run.sh` passed.
- HOST: A harness with mocked ESP events ran the actual probe entry point.
  Reconnect passed for immediate and delayed online → offline → online
  transitions. It failed for absent events, disconnect alone, IP before
  disconnect, and either event when the production state failed to change.
- HOST: `host_tests/core/run_tests.sh` passed all 52 tests and 36,832 checks.
  `host_tests/data/run_tests.sh` and `host_tests/phone/run_tests.sh` passed with
  cJSON v1.7.19. The host runs used `ASAN_OPTIONS=detect_leaks=0`.
- EMULATOR: Run 48478527407 covers the earlier commit above. The strengthened
  reconnect and ECC checks still need their own GitHub Actions run.

The firmware's provider adapters, LVGL Wi-Fi dialog and live external APIs are
not covered by this small network-module probe. The exact board radio and
physical reconnection still require hardware acceptance.
