"""Build just the reference walk on a fresh checkout without Unity."""
from hashlib import sha256
from struct import pack
from urllib.request import urlopen

from BakeMotion import bake, clips, root, source


def main():
    source.mkdir(parents=True, exist_ok=True)
    trial = source / "02_01.bvh"
    if trial.is_file():
        data = trial.read_bytes()
    else:
        url = "https://raw.githubusercontent.com/una-dinosauria/cmu-mocap/master/data/002/02_01.bvh"
        with urlopen(url, timeout=45) as response:
            data = response.read()
    if sha256(data).hexdigest() != "cf56db43157acc3d200b3d4215523f54d354a8926bea67e1f6c8031bd335ba7e":
        raise ValueError("Reference motion checksum mismatch")
    if not trial.exists():
        trial.write_bytes(data)
    walk = b"CMU2" + pack("<i", 1) + bake(0, clips[0], "Walk")
    output = root / "artifacts/Locomotion.bytes"
    if output.exists():
        previous = output.read_bytes()
        if previous[:4] != b"CMU2" or previous[8:len(walk)] != walk[8:]:
            raise ValueError("Different local library found. Existing file preserved.")
    else:
        output.write_bytes(walk)
    print("Reference walk ready")


if __name__ == "__main__":
    main()
