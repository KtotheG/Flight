# Flight simulator captures

Source revision 8b6b2dd83eae00ac1925d4c8d7d6f770718dfa3a, candidate PR #25. Captured from the running 1024×600 LVGL/SDL simulator on Linux using the SDL dummy driver and deterministic fixture clock. All ten PNGs are unmodified renderer captures saved by SDL_RenderReadPixels, encoded as BMP by SDL_SaveBMP, then losslessly converted to PNG by ImageMagick. The synthetic inputs exercise actual UI controls. They do not validate live feeds, physical touch or deployed firmware.

The workflow passed the range, mode, theme, track, weather tabs, report scrolling, map viewport, visibility toggle, ICAO keyboard, relocation, offline view and ring color assertions. Only the capture harness was instrumented in a temporary copy. The UI and map sources came from the specified revision.

| File | What to look for |
|---|---|
| map25.png | Initial 25 NM map, two simulated aircraft |
| map30.png | Same tracks reprojected after changing to 30 NM. The historical capture variable FLIGHT_SIM_RADAR_50 records 30 NM here. |
| rain.png | Rain control at 45%, one fixture pixel and the precipitation caption. No live tiles. |
| selection.png | Touching SIM100 opens simulated aircraft data |
| details.png | Extended synthetic report before scrolling |
| taf.png | TAF tab selected after simulated traffic expires |
| keyboard.png | QWER typed with on-screen keys |
| relocate.png | Home change confirmation |
| offline.png | Injected offline state, no traffic or weather |
| settings.png | Amber ring selection while offline |

Capture checksums are in [hashes.txt](hashes.txt). The rotating sweep can vary with capture timing.

![Selected simulated aircraft](selection.png)

![Airport keyboard](keyboard.png)

![Offline state](offline.png)

## Smaller integration candidate

[Separate captures](pair/) show the local #7 and #21 combination from tree
0a736ea76eea699ae539d5111a17d47e195c6086, using the same capture method
and synthetic inputs. There is no trial precipitation control on this tree.

![Aircraft selection on the smaller candidate](pair/selection.png)

![Settings on the smaller candidate](pair/settings.png)
