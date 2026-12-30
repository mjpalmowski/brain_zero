"""Run the host suite against the public Rev C battery feature set.

Build the listener target first so its pinned NimBLE source is available.
The host toolchain can be selected with CXX.
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
FW = HERE.parent
ROOT = FW.parent.parent
PACKAGES = Path(os.environ.get("PLATFORMIO_CORE_DIR") or Path.home() / ".platformio") / "packages"
CXX = os.environ.get("CXX") or str(PACKAGES / "toolchain-gccmingw32/bin/g++.exe")
CJSON_INCLUDE = os.environ.get("CJSON_INCLUDE") or str(
    PACKAGES / "framework-arduinoespressif32/tools/sdk/esp32s3/include/json/cJSON")
CJSON_C = os.environ.get("CJSON_C") or str(PACKAGES / "framework-espidf/components/json/cJSON/cJSON.c")
FLAG = "BRAIN_ZERO_BLE"
SPLIT_LITERAL = ')HTML"\nR"HTML('


def resolve(text, on):
    """The source as the preprocessor sees it for this one flag. Page literals split for it are joined."""
    out, stack = [], []  # stack: [is the flag's, this branch is taken]
    for line in text.replace("\r\n", "\n").split("\n"):
        word = re.match(r"\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b\s*(\w*)", line)
        if word:
            kind, name = word.groups()
            if kind in ("if", "ifdef", "ifndef"):
                ours = name == FLAG and kind != "if"
                stack.append([ours, (kind == "ifdef") == on if ours else True])
                if ours:
                    continue
            elif stack and stack[-1][0]:
                if kind == "endif":
                    stack.pop()
                else:
                    stack[-1][1] = not stack[-1][1]
                continue
            elif kind == "endif" and stack:
                if all(taken for _, taken in stack):
                    out.append(line)
                stack.pop()
                continue
        if all(taken for _, taken in stack):
            out.append(line)
    if stack:
        raise ValueError("unbalanced preprocessor condition")
    return "\n".join(out).replace(SPLIT_LITERAL, "")


def variant_tree(temp):
    root = Path(temp) / "brain_zero"
    fw = root / "firmware" / "vebus_listener"
    shutil.copytree(str(FW), str(fw), ignore=shutil.ignore_patterns(".pio", "wifi_secrets.h", "free_power_secrets.h"))
    for folder in ("assets/brand", "tools/brand", "tools/bms_ble"):
        shutil.copytree(str(ROOT / folder), str(root / folder))
    for path in [*(fw / "src").iterdir(), fw / "test" / "web_auth_test.cpp"]:
        text = path.read_bytes().decode("utf-8")
        if FLAG in text:
            path.write_bytes(resolve(text, True).encode("utf-8"))
    extra = fw / "test" / "ble"
    for path in sorted(extra.rglob("*")):
        if path.is_file():
            target = fw / "test" / path.relative_to(extra)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(str(path), str(target))
    # there, the Bluetooth catalogue is the catalogue
    sys.path.insert(0, str(root / "tools/brand"))
    import embed_languages
    merged = embed_languages.catalogue(bluetooth=True)
    (root / "assets/brand/ui-translations.json").write_text(embed_languages.compact(merged), encoding="utf-8")
    shutil.copyfile(str(fw / "src/language_assets_ble.h"), str(fw / "src/language_assets.h"))
    return root, fw


def run(command, cwd):
    env = dict(os.environ, PATH=str(Path(CXX).parent) + os.pathsep + os.environ.get("PATH", ""))
    try:
        return subprocess.run([str(c) for c in command], cwd=str(cwd), env=env, capture_output=True, text=True,
                              encoding="utf-8", errors="replace", timeout=600)
    except subprocess.TimeoutExpired:
        return subprocess.CompletedProcess(command, 124, "", "timeout")


def main():
    failed = []

    def report(name, result):
        lines = [line for line in (result.stdout + result.stderr).strip().splitlines() if line.strip()]
        if result.returncode:
            failed.append(name)
            wrong = [line for line in lines if re.search(r"error|FAIL|Assert|undefined reference", line)]
            print(f"FAIL {name}: " + "\n     ".join((wrong or lines[-3:])[:4]), flush=True)
        else:
            print(f"ok   {name}: {lines[-1][:100] if lines else ''}", flush=True)
        return not result.returncode

    with tempfile.TemporaryDirectory(prefix="bz-ble-variant-") as temp:
        root, fw = variant_tree(temp)
        build = Path(temp) / "build"
        build.mkdir()
        objects = []  # every source that builds without ESP headers
        for source in sorted((fw / "src").glob("*.cpp")):
            obj = build / f"{source.stem}.o"
            if not run([CXX, "-std=gnu++14", "-O1", "-I", "src", "-I", CJSON_INCLUDE, "-c", source, "-o", obj], fw).returncode:
                objects.append(obj)
        cjson = build / "cjson.o"
        if not run([CXX, "-x", "c", "-std=gnu99", "-I", CJSON_INCLUDE, "-c", CJSON_C, "-o", cjson], fw).returncode:
            objects.append(cjson)
        library = build / "libfw.a"
        run([str(Path(CXX).with_name("ar.exe" if CXX.endswith(".exe") else "ar")), "rcs", library, *objects], fw)

        built = {}
        for index, test in enumerate(sorted((fw / "test").glob("*_test.cpp"))):
            if test.name == "mp2_bench_preflight_test.cpp":
                continue  # Separate inverter-programming target, requires a VFF fixture and OpenSSL.
            if test.name in ("web_auth_test.cpp", "parser_test.cpp", "battery_ble_notification_test.cpp", "smartsolar_test.cpp"):
                continue  # built by the checks below
            extra, includes = [], []
            if test.name == "firmware_release_job_test.cpp":
                extra = ["src/firmware_release_job.cpp", "src/firmware_release_parser.cpp"]
                includes = ["-I", "test/release_stubs"]
            # Windows applies an elevation heuristic to an executable named "installer".
            exe = build / f"host-test-{index}.exe"
            made = run([CXX, "-std=gnu++14", "-O1", "-static", *includes, "-I", "src", "-I", "test", "-I", ".",
                        "-I", CJSON_INCLUDE, test, *extra, library, "-o", exe], fw)
            if made.returncode:
                report(test.name, made)
            elif report(test.name, run([exe], fw)):
                built[test.stem] = exe
        report("smartsolar_check.py", run([sys.executable, "-B", "test/ble/smartsolar_check.py"], FW))
        if "battery_mqtt_test" in built:
            report("battery_mqtt_check.py",
                   run([sys.executable, "-B", "test/battery_mqtt_check.py", built["battery_mqtt_test"]], fw))
        for script in ("battery_translation_check.py", "web_auth_check.py", "security_check.py"):
            report(script, run([sys.executable, "-B", f"test/{script}"], fw))
        report("commissioned installer invitations", run([sys.executable, "-B", "test/web_auth_check.py", "--installer"], fw))
        nimble = FW / ".pio/libdeps/listener/NimBLE-Arduino/src/NimBLEUtils.cpp"
        report("test_task_notification_isolation.py",
               run([sys.executable, "-B", root / "tools/bms_ble/test_task_notification_isolation.py",
                    "--cxx", CXX, "--nimble-utils", nimble], fw))
        for script in sorted((fw / "test").glob("*.mjs")):
            report(script.name, run(["node", script], fw))
    print("Bluetooth build:", f"{len(failed)} failed {failed}" if failed else "all tests passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
