"""Select installer Bluetooth on the spare and pair an iPhone through its normal system prompts."""
import argparse
import asyncio
import json
from pathlib import Path
import re
import subprocess
import sys
import time
from types import SimpleNamespace
from iphone import control_center,screen_labels
from ios_webview import DashboardInspector,run as app_action


def pair(a):
    hid=[sys.executable,"-m","pymobiledevice3","developer","core-device","universal-hid-service"]
    usb=["--userspace","--udid",a.device]
    def tap(x,y):subprocess.run(hid+["tap",*usb,str(round(x*65535)),str(round(y*65535))],check=True,capture_output=True)
    def action(name):app_action(SimpleNamespace(**vars(a),action=name),phone)
    phone=DashboardInspector(a.port)
    try:
        if not phone.js("!!document.querySelector('#onboarding-dialog[open]')"):action("start")
        deadline=time.monotonic()+110
        started=False
        typed=False
        while time.monotonic()<deadline:
            if phone.js("document.querySelector('.installer-dashboard [data-status]')?.textContent")=="Live over Bluetooth":
                if phone.js("document.querySelector('.installer-unit')?.textContent")!="bz-test-0001":raise AssertionError("Wrong installer controller.")
                return {"unit":"bz-test-0001","paired":True}
            _,lines=asyncio.run(screen_labels(a.device))
            labels=[line.text.casefold() for line in lines]
            text=" ".join(labels)
            if "bluetooth pairing request" in text and any(s.strip()=="pair" for s in labels):
                if not typed:
                    code=phone.js("document.querySelector('.installer-dashboard [data-pin]').textContent.trim()")
                    if not re.fullmatch(r"\d{6}",code or ""):raise RuntimeError("Missing current pairing code.")
                    result=subprocess.run(hid+["type",*usb,"--",code],capture_output=True)
                    if result.returncode:raise RuntimeError("System pairing input failed.")
                    typed=True
                tap(*asyncio.run(control_center(a.device,"Pair")))
            elif "find bluetooth devices" in text:
                tap(*asyncio.run(control_center(a.device,"Allow")))
            elif ("join wlan network" in text or "join wi-fi network" in text) and "bz-test-0001" in re.sub(r"\s+","",text):
                tap(*asyncio.run(control_center(a.device,"Join")))
            elif phone.js("!!document.querySelector('.installer-dashboard[open]')"):
                if not started:
                    phone.js("document.querySelector('.installer-dashboard [data-start-pair]').click()")
                    started=True
                elif phone.js("/disconnected|not found|failed/i.test(document.querySelector('.installer-dashboard [data-status]').textContent)"):
                    raise RuntimeError("iPhone pairing was interrupted. Reopen the labelled setup Wi-Fi and pair again.")
            elif phone.js("!!document.querySelector('#onboarding-bluetooth')"):action("bluetooth")
            elif phone.js("!!document.querySelector('#onboarding-owner')"):action("owner")
            elif phone.js("!!document.querySelector('#onboarding-manual-ready')"):action("joined")
            time.sleep(.25)
        raise TimeoutError("iPhone did not finish pairing.")
    finally:phone.close()


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("--device",required=True)
    p.add_argument("--port",type=int,default=19223);p.add_argument("--owner",type=Path,required=True);p.add_argument("--label",type=Path,required=True)
    print(json.dumps(pair(p.parse_args())))
