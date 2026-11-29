"""Durable recovery coordinator for the single-unit 2623563 -> 2623570 transition.

The backend owns acquisition and authorisation. It must exclusively own its bus,
identify the unit on every operation and separately verify protected configuration.
Only the isolated bench backend is implemented.
"""

import fcntl
import hashlib
import json
import os
from pathlib import Path


class RecoveryHold(RuntimeError):
    """A new observation or an operator decision is required."""


def save(path, record):
    temp = path.with_suffix(".tmp")
    with temp.open("w", encoding="utf-8") as stream:
        json.dump(record, stream, sort_keys=True)
        stream.flush()
        os.fsync(stream.fileno())
    os.replace(temp, path)
    directory = os.open(path.parent, os.O_RDONLY)
    try:
        os.fsync(directory)
    finally:
        os.close(directory)


def recover(work, backend, retry_source=False):
    """Reconcile against fresh device state, including after an unclean worker exit."""
    work = Path(work)
    path = work / "job.json"
    # The caller supplies a private job directory; the backend's bus lock also
    # covers independent jobs targeting the same transport.
    with (work / "job.lock").open("a") as lock, backend.exclusive():
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        inputs = {k: hashlib.sha256(v.read_bytes()).hexdigest() for k, v in backend.inputs.items()}
        backend.check_inputs()
        unit, firmware = backend.identify()
        if unit != backend.unit or firmware not in (2623563, 2623570):
            raise RecoveryHold("Unexpected unit or firmware; observe again")
        if path.exists():
            job = json.loads(path.read_text())
            if job["unit"] != unit or job["inputs"] != inputs:
                raise RecoveryHold("Job identity or artifacts changed")
        else:
            if firmware != 2623563 or not backend.source_matches():
                raise RecoveryHold("A new job needs its verified original source")
            job = dict(unit=unit, inputs=inputs, stage="prepared", flash_attempts=0, restore_attempts=0)
            save(path, job)
        stage = job["stage"]
        if stage not in ("prepared", "programming", "target_booted", "protected", "restoring", "verified"):
            raise RecoveryHold("Unrecognized journal stage")
        if firmware == 2623563:
            if stage != "prepared" and not (stage == "programming" and retry_source):
                raise RecoveryHold("Source still boots; explicit programming retry required")
            if not backend.source_matches():
                raise RecoveryHold("Source settings no longer match the backup")
            job.update(stage="programming", flash_attempts=job["flash_attempts"] + 1)
            save(path, job)
            backend.program()
            if backend.identify() != (unit, 2623570):
                raise RecoveryHold("Target application boot unconfirmed")
        elif stage == "prepared":
            raise RecoveryHold("Target changed before this job began programming")
        if job["stage"] == "programming":
            job["stage"] = "target_booted"
            save(path, job)
        # Every path reaching here observed the target firmware. Re-entry can
        # only inspect or restore; it cannot call program().
        if not backend.protection_verified():
            if stage == "verified":
                raise RecoveryHold("Protected configuration changed after verification")
            job["stage"] = "protected"
            save(path, job)
            backend.restore_protection()
            if not backend.protection_verified():
                raise RecoveryHold("Protected system configuration unconfirmed")
        if not backend.settings_match():
            if stage == "verified":
                raise RecoveryHold("Settings changed after verification; review before restoring")
            backend.check_restore_candidate()
            job.update(stage="restoring", restore_attempts=job["restore_attempts"] + 1)
            save(path, job)
            backend.restore()
        if backend.identify() != (unit, 2623570) or not backend.settings_match() or not backend.protection_verified():
            raise RecoveryHold("Target identity, protected configuration or settings readback failed")
        job["stage"] = "verified"
        save(path, job)
        return job
