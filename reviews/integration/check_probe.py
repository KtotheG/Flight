"""Replay #7's network evidence and test optional probe source registration."""
import argparse
from ipaddress import IPv4Address
from pathlib import Path
import re
import subprocess
import tempfile
from zipfile import ZipFile


def check_registration(cmake):
    """Run only on a trusted source checkout. No workflow edits required."""
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        probe = root / "host_tests/emulator/network/main"
        probe.mkdir(parents=True)
        (probe / "CMakeLists.txt").write_bytes(cmake.read_bytes())
        data = root / "components/flight_data"
        data.mkdir(parents=True)
        script = root / "check.cmake"
        script.write_text('''function(idf_component_register)
  cmake_parse_arguments(P "" "" "SRCS;INCLUDE_DIRS;PRIV_REQUIRES" ${ARGN})
  foreach(source IN LISTS P_SRCS)
    get_filename_component(name "${source}" NAME)
    message("source=${name}")
  endforeach()
  foreach(dir IN LISTS P_INCLUDE_DIRS)
    get_filename_component(dir "${dir}" ABSOLUTE)
    message("include=${dir}")
  endforeach()
endfunction()
include("${CMAKE_CURRENT_LIST_DIR}/host_tests/emulator/network/main/CMakeLists.txt")
''')
        helpers = ["flight_cache.c", "flight_http_headers.c"]
        for mask in range(4):
            expected = ["network_probe.c", "network.c"]
            for bit, name in enumerate(helpers):
                file = data / name
                if mask & (1 << bit):
                    file.touch()
                    expected.append(name)
                else:
                    file.unlink(missing_ok=True)
            result = subprocess.run(["cmake", "-P", str(script)], check=True,
                                    text=True, capture_output=True)
            output = result.stderr.splitlines()
            actual = [x[7:] for x in output if x.startswith("source=")]
            if sorted(actual) != sorted(expected) or f"include={data}/include" not in output:
                raise ValueError(f"helper mask {mask} mismatch: {output}")


def verify_log(log):
    if re.search(r"Firmware abort|Guru Meditation|ESP_ERROR_CHECK failed|FLIGHT_PRODUCTION_\w+_FAIL", log):
        raise ValueError("Failure in capture")
    events = re.findall(r"flight_net_probe: FLIGHT_PRODUCTION_(\w+)_PASS\b([^\r\n]*)", log)
    if [e[0] for e in events] != ["DHCP", "RECONNECT", "DNS", "SNTP",
                                 "PROVIDER", "PROVIDER", "PROVIDER", "HTTPS", "NETWORK"]:
        raise ValueError("Missing, repeated or unordered milestone")
    IPv4Address(events[2][1].strip())
    if not re.fullmatch(r" epoch=[0-9]{10}", events[3][1]):
        raise ValueError("Missing SNTP epoch")
    outcomes = {}
    for key, (_, line) in zip(("AWC", "IEM", "ADSB"), events[4:7]):
        match = re.fullmatch(rf" name={key} status=(200|204) bytes=(\d+)", line)
        if not match or (match[1] == "200" and int(match[2]) == 0):
            raise ValueError(f"Invalid provider response for {key}")
        outcomes[key] = "transport only" if match[1] == "204" else int(match[2])
    return outcomes


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("probe_cmake", type=Path)
    parser.add_argument("artifact", type=Path)
    args = parser.parse_args()
    check_registration(args.probe_cmake)
    print("All four helper registration combinations passed")
    with ZipFile(args.artifact) as archive:
        print(archive.read("emulator-version.txt").decode().strip())
        if archive.read("hardware-ecc.txt").strip() != b"CONFIG_MBEDTLS_HARDWARE_ECC=n":
            raise ValueError("Unexpected rev3 ECC setting")
        print(verify_log(archive.read("runtime/p4.log").decode(errors="replace")))
