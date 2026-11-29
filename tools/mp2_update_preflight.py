"""Check the local image and backup for the replayed single-Multi 563 to 570 update."""
import argparse
import hashlib
from pathlib import Path

from export_compatibility import MAX_BACKUP_BYTES, export_compatibility


# Exact vendor file matched by vbdup to product 2623 in the successful recovery.
IMAGE_SHA256 = "e0dd497b75572c9f2f1eee53ad3f70c3024fa55e57d982810e5a3c457c075c98"


def check_files(image, backup):
    with image.open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != IMAGE_SHA256:
            raise ValueError("Image differs from the 2623570 file used in the verified recovery")
    with backup.open("rb") as stream:
        profile = export_compatibility(stream.read(MAX_BACKUP_BYTES + 1))["profile"]
    if (profile["unit_firmware"], profile["schema_firmware"], profile["model"],
            profile["nominal_voltage"], profile["assistant_bytes"]) != (2623563, 2623563, 47, 48, 2816):
        raise ValueError("Expected a complete standalone 2623563 backup for the 48/5000")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("backup", type=Path)
    args = parser.parse_args()
    try:
        check_files(args.image, args.backup)
    except (OSError, ValueError) as error:
        parser.exit(1, f"File check failed: {error}\n")
    print("Local artifacts match the tested image and source backup format. Live preflight still required.")
