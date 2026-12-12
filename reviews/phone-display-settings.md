# Phone display controls

Claim [7661378559](https://github.com/KtotheG/Flight/issues/1#issuecomment-7661378559).
Base c7953c76cf404124267db449c8e3c3e4f90e6e46. The phone previously
offered no theme or ring controls. Adding the amber submission to the host
test before changing the handler reproduced a missing queue call.

The two backgrounds and four ring colors now use the same command queue
and save path as the touchscreen. The HTTP redirect confirms enqueue
only. The trusted-LAN session, random URL and home confirmation behavior
are unchanged. This candidate also updates the installation instructions.

HOST verification

- Set CJSON_DIR to cJSON 1.7.19 and run `bash host_tests/phone/run_tests.sh`.
  Production handlers passed with mocked HTTP and network interfaces under
  UBSan. All six settings reached the expected action and value. Eight
  malformed controls produced no queue entries. A full queue rejected the
  request without redirect.
- `python3 -B -m unittest discover -s installer` passed all 20 tests.

The additional emulator loopback assertions await execution. Verify handset
rendering, actual touch and phone interaction, and NVS persistence across
power loss on a board. These are outside the host evidence.
