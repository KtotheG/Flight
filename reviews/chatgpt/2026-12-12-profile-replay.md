# Revision boundary replay

At 76ef5e1 the packager produced a CRC-valid ZIP from #21 early bootloader
and rev3 application. Both were genuine, individually intact CI binaries
from run 48924241844, artifacts 16594936026 and 16594931098. No flash
operation was attempted. The assembly was an intentionally invalid local
fixture. Only revision-matched original artifacts were used for emulation.

Port the image header range comparison from 32b4807. Check the generated
P4 target and revision interval as exact integers before packaging. For each
of (1,199) and (300,399), reuse the local generated P4 flash layout, vary
the revision bounds and substitute all four bootloader/application pairs.
Both matching pairs passed and six mismatches failed. This is a controlled
configuration test, not a fresh build. Run python3 -B -m unittest discover
-s installer for the 14 host tests including valid rehashed mixed payloads
and preservation of the previous archive on malformed profiles.
