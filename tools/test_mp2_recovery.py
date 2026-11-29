"""Linux host tests for restart decisions; no hardware or serial transport."""
from contextlib import contextmanager, nullcontext
from pathlib import Path
import tempfile


from mp2_recovery import recover, RecoveryHold


class Target:
    unit = "dummy"
    exclusive = staticmethod(nullcontext)

    def __init__(self, root):
        self.inputs = {"source":root/"fixture"}
        self.inputs["source"].write_bytes(b"fixture")
        self.identity = self.unit
        self.firmware = 2623563
        self.protected = self.restored = False
        self.writes = []
        self.stop_on = "program"

    def check_inputs(self): pass
    def source_matches(self): return self.firmware == 2623563
    def identify(self): return self.identity, self.firmware
    def protection_verified(self): return self.protected
    def settings_match(self): return self.restored
    def check_restore_candidate(self): pass

    def program(self):
        self.writes.append("flash")
        self.firmware = None
        if self.stop_on == "program": raise ConnectionError()
        self.firmware = 2623570

    def restore_protection(self):
        self.writes.append("protected")
        self.protected = self.stop_on != "protection"

    def restore(self):
        self.writes.append("restore")
        if self.stop_on == "restore": raise ConnectionError()
        self.restored = True


@contextmanager
def raises(expected):
    try:
        yield
    except expected:
        return
    raise AssertionError(f"Expected {expected.__name__}")


def interrupted(root):
    backend = Target(root)
    with raises(ConnectionError):
        recover(root, backend)
    return backend


def test_unknown_or_different_unit_never_reflashed(tmp_path):
    target = interrupted(tmp_path)
    for ident, fw in [("dummy", None), ("dummy", 2623556), ("other", 2623570)]:
        target.identity, target.firmware = ident, fw
        with raises(RecoveryHold):
            recover(tmp_path, target, True)
    assert target.writes == ["flash"]


def test_changed_inputs(tmp_path):
    target = interrupted(tmp_path)
    target.firmware = 2623570
    target.inputs["source"].write_bytes(b"different")
    with raises(RecoveryHold):
        recover(tmp_path, target)
    assert target.writes == ["flash"]


def test_failed_protection_blocks_restore(tmp_path):
    target = interrupted(tmp_path)
    target.firmware = 2623570
    target.stop_on = "protection"
    with raises(RecoveryHold):
        recover(tmp_path, target)
    assert target.writes == ["flash", "protected"]


def test_target_boot_reconciles_after_each_restart(tmp_path):
    target = interrupted(tmp_path)
    target.firmware = 2623570
    target.stop_on = "restore"
    with raises(ConnectionError):
        recover(tmp_path, target)
    target.stop_on = None
    assert recover(tmp_path, target)["stage"] == "verified"
    recover(tmp_path, target)
    assert target.writes == ["flash", "protected", "restore", "restore"]
    target.restored = False
    with raises(RecoveryHold):
        recover(tmp_path, target)
    assert len(target.writes) == 4


def test_source_needs_explicit_retry(tmp_path):
    target = interrupted(tmp_path)
    target.firmware = 2623563
    with raises(RecoveryHold):
        recover(tmp_path, target)
    assert target.writes == ["flash"]
    target.stop_on = None
    assert recover(tmp_path, target, True)["flash_attempts"] == 2


def test_confirmed_target_stays_latched_after_observation_fails(tmp_path):
    target = interrupted(tmp_path)
    target.firmware = 2623570
    def connection_lost():
        raise ConnectionError()
    target.protection_verified = connection_lost
    with raises(ConnectionError):
        recover(tmp_path, target)
    target.firmware = 2623563
    with raises(RecoveryHold):
        recover(tmp_path, target, True)
    assert target.writes == ["flash"]


if __name__ == "__main__":
    tests = [test_unknown_or_different_unit_never_reflashed, test_changed_inputs,
             test_failed_protection_blocks_restore, test_target_boot_reconciles_after_each_restart,
             test_source_needs_explicit_retry, test_confirmed_target_stays_latched_after_observation_fails]
    for test in tests:
        with tempfile.TemporaryDirectory() as directory:
            test(Path(directory))
    print(f"{len(tests)} recovery tests passed")
