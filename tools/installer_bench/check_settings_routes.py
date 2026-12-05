"""Compare actual web mutation routes with the installer Dashboard command catalogue."""
import json
import re
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]
SRC=ROOT/"firmware/vebus_listener/src"

# Operations outside the settings registry have separate owners in the product.
# An unclassified new POST must fail the check, even when no mobile model was added.
OTHER={
    "device/installer/nearby":"Owner approval of a nearby phone on the Wi-Fi Dashboard",
    "device/installer/pair":"Owner-authenticated AP enrolment",
    "device/installer/invite":"Pairing window opened on the commissioned Wi-Fi Dashboard",
    "settings/read":"Typed settings file transfer",
    "upload":"Typed settings file transfer",
    "upload/write":"Typed settings file application",
    "upload/clear":"Typed settings file close",
    "upload/cancel":"Web file job cancellation",
    "upload/test-access":"Web file authorization diagnostic",
    "firmware/upload":"Typed firmware image transfer",
    "firmware/release/check":"Online updater on the Wi-Fi Dashboard; the offline Dashboard stages a selected file",
    "firmware/release/stage":"Online updater on the Wi-Fi Dashboard; the offline Dashboard stages a selected file",
    "firmware/release/cancel":"Online updater on the Wi-Fi Dashboard; the offline Dashboard stages a selected file",
    "firmware/mp2/preflight":"Separate MP2 bench firmware build",
    "firmware/mp2/stage":"Separate MP2 bench firmware build",
}


def check():
    source=(SRC/"web.cpp").read_text(encoding="utf8")
    table=source.split("const ControlRoute CONTROL_ROUTES[] = {",1)[1].split("\n};",1)[0]
    shared={name for name,write in re.findall(r'\{"([^"]+)",\s*\w+,\s*(\w+|\[\])',table) if write!="nullptr"}
    direct=set(re.findall(r'private_route\("/api/([^"]+)",\s*HTTP_POST',source))
    models={name for name,writer in re.findall(r'MODEL\(\d+, "([^"]+)", \w+, (\w+),',(SRC/"installer_models.inc").read_text()) if writer!="nullptr"}
    missing=sorted((shared|direct)-models-OTHER.keys())
    if missing:raise AssertionError("Unclassified web mutation routes: "+", ".join(missing))
    stale=sorted(OTHER.keys()-direct)
    if stale:raise AssertionError("Outdated web route classifications: "+", ".join(stale))
    return {"web_post_routes":len(shared|direct),"shared_settings_and_actions":sorted((shared|direct)&models),
            "separate_workflows":OTHER}


if __name__=="__main__":print(json.dumps(check(),indent=2))
