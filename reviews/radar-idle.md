# Disabled radar memory lifecycle

On c9ec92e two canvases could remain allocated indefinitely after switching rain off.
The off click now detaches LVGL's source. The application waits for any queued or
in-flight job to return before dropping cache references and releasing the spare
canvas (2,457,600 bytes). The current frame remains available for quick toggles
only through the existing five-minute refresh window. On the first idle disabled
draw thereafter the other 2,457,600 bytes are also released. HTTP throttling stays
in force. Active peak canvas memory is unchanged.

Host checks on the patch:

- With LVGL 9.3.0, cJSON and the host UI build configured, `bash host_tests/radar/run.sh`
  passed ASan and UBSan including a complete unpublished frame, disabled cleanup,
  preserved 403 cooldown, reuse window, release and restart.
- SDL dummy `--test` passed including a null image source after switching off.
- A separate temporary queue double exercising production rain_layer_update
  verified no release while busy, result draining on disable, retained frame on
  early re-enable, hide after full release, and publication after restart.

No hardware heap, network or long-duration validation claimed.
