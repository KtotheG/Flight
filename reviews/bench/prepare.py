"""Offline staging for the specific c7953c7 bench kit. Never accesses a device."""
import hashlib
import io
from pathlib import Path
import re
import sys
from zipfile import ZipFile, BadZipFile

DIGESTS = {
    'early': 'd455a9a408e4c077064253e464a36c4ac69c17d9e54efcffe4ef1fbe0699260b',
    'rev3': '68677e0dfc36b9bda4371765035895d04ecbfbd65dec1bd149ba7ae31948c94a',
}
FLASH = {'bootloader.bin': '0x2000', 'partition-table.bin': '0x8000',
         'airspace_personal.bin': '0x10000'}


def profile(revision):
    match = re.fullmatch(r'[vV]?([013])\.([0-9]{1,2})', revision)
    if not match or not any(int(value) for value in match.groups()):
        raise ValueError('Unsupported P4 silicon revision. Stop and verify the chip.')
    return 'rev3' if match[1] == '3' else 'early'


def prepare(folder, revision):
    name = profile(revision)
    archive = folder / f'airspace-personal-7b-{name}.zip'
    raw = archive.read_bytes()
    if hashlib.sha256(raw).hexdigest() != DIGESTS[name]:
        raise ValueError('Archive mismatch. Obtain the original c7953c7 kit.')
    with ZipFile(io.BytesIO(raw)) as z:
        payload = {key: z.read(key) for key in FLASH}
        manifest = z.read('SHA256SUMS').decode('ascii').splitlines()
    for key, data in payload.items():
        if f'{hashlib.sha256(data).hexdigest()}  {key}' not in manifest:
            raise ValueError(f'Invalid manifest entry for {key}')
    out = folder / f'Flight-c7953c7-{name}'
    out.mkdir()
    for key, data in payload.items():
        with (out / key).open('xb') as target:
            target.write(data)
        if (out / key).read_bytes() != data:
            raise OSError(f'Readback mismatch for {key}')
    return out


if __name__ == '__main__':
    if len(sys.argv) != 2:
        sys.exit('Supply the detected P4 silicon revision, including major and minor.')
    try:
        destination = prepare(Path(__file__).resolve().parent, sys.argv[1])
    except (ValueError, OSError, BadZipFile, KeyError) as error:
        sys.exit(f'STOP. Do not flash. {error}')
    print('Verified three files in', destination)
    for filename, offset in FLASH.items():
        print(offset, filename)
    print('No device was accessed. Check 7B model and 32 MB flash before proceeding.')
