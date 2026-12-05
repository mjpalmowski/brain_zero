"""Save and restore a real settings file using the USB iPhone, iOS Files and the MK3 dummy."""
import argparse
import asyncio
import json
import re
import subprocess
import sys
import time

from dummy import dummy,eventually
from iphone import control_center,find,screen_labels
from iphone_charger import set_float
from ios_webview import DashboardInspector


async def preview_button(device,name,timeout=150):
    # WebKit presents confirmations in SpringBoard. The accessibility service
    # can retain the previous Files process across this handoff.
    end=time.monotonic()+timeout
    expected=re.escape(name)+r".{0,3}1changedsetting\.Applyandverifythisfileontheinverter\?"
    while time.monotonic()<end:
        bitmap,lines=await screen_labels(device)
        content=re.sub(r"\s+",""," ".join(l.text for l in lines))
        cancel=next((l for l in lines if l.text.casefold()=="cancel"),None)
        if cancel and re.search(expected,content,re.IGNORECASE):
            for line in lines:
                if line.text.casefold()=="ok":
                    box=line.words[0].bounding_rect
                    return ((box.x+box.width/2)/bitmap.pixel_width,(box.y+box.height/2)/bitmap.pixel_height)
            # Some iOS versions render the affirmative button as a checkmark.
            box=cancel.words[0].bounding_rect
            x=(box.x+box.width/2)/bitmap.pixel_width
            if .15<x<.45:return (1-x,(box.y+box.height/2)/bitmap.pixel_height)
        await asyncio.sleep(.6)
    raise TimeoutError("Expected the exact one-setting file preview.")


def run(args):
    phone=DashboardInspector(args.port)
    name="multi-settings-bz-test-0001.rvsc"
    status="document.querySelector('.installer-dashboard [data-file-status]').textContent"
    control=lambda op:"document.querySelector('.installer-dashboard [data-"+op+"]')"
    def wait_label(pattern,timeout=20):
        asyncio.run(asyncio.wait_for(find(args.device,pattern,timeout),timeout+5))
    def tap(point):
        subprocess.run(hid+["tap",*usb,*[str(round(v*65535)) for v in point]],check=True,capture_output=True)
    def native(pattern,text=None,point=None,timeout=20):
        wait_label(pattern,timeout)
        tap(point or asyncio.run(control_center(args.device,text)))
    def trigger(action):
        if phone.js(control(action)+".disabled"):raise ValueError("The Dashboard's file controls are busy.")
        phone.js(control(action)+".click()")
    hid=[sys.executable,"-m","pymobiledevice3","developer","core-device","universal-hid-service"]
    usb=["--userspace","--udid",args.device]
    before,writes=dummy(args.dummy)
    try:
        if phone.js("document.querySelector('.installer-unit')?.textContent")!="bz-test-0001":raise ValueError("Only the spare may be tested.")
        baseline=before["float_v"]
        changed=round(baseline-.01,2)
        if not args.existing:
            trigger("download")
            wait_label("On My iPhone, Header",180)
            wait_label(re.escape(name.removesuffix(".rvsc"))+"(?:,.*)?")
            # The top-right Files toolbar uses an icon on recent iOS versions.
            wait_label("Save, Button")
            subprocess.run(hid+["swipe",*usb,*[str(round(v*65535)) for v in (.49,.24,.49,.74)]],check=True,capture_output=True)
            native("Save, Button",point=(.915,.084))
            if not eventually_exported(phone,status,3):
                wait_label(".*multi-settings-bz-test-0001.*already exists.*",15)
                native("Replace, Button","Replace")
            if not eventually_exported(phone,status,25):raise RuntimeError("The native export was not acknowledged.")
        print("Changing the spare charger through Dashboard.",flush=True)
        set_float(phone,args.dummy,changed,baseline)
        print("Charger write verified. Selecting the saved file.",flush=True)
        trigger("upload")
        file_label=re.escape(name)+", File, .*"
        try:
            native(file_label,"RVSC",timeout=40)
        except (RuntimeError,TimeoutError):
            native("Search(?:, (?:Search Field|Button))","Search",timeout=30)
            subprocess.run(hid+["type",*usb,"--",name.removesuffix(".rvsc")],check=True,capture_output=True)
            native(file_label,"RVSC")
        # Require exact file, exactly one plain change, and the normal confirmation.
        tap(asyncio.run(preview_button(args.device,name)))
        print("Confirmed one file change. Waiting for inverter readback.",flush=True)
        eventually(lambda:phone.js(status),lambda v:v=="Upload verified against a fresh inverter read.",150)
        after,final=dummy(args.dummy)
        if before!=after or final!=writes+2:raise AssertionError("Unexpected dummy state or write count after file application.")
        return {"file":name,"float_v":[baseline,changed,baseline],"writes":[writes,final],"verified":True}
    finally:
        try:
            if dummy(args.dummy)[0]["float_v"]!=before["float_v"]:
                set_float(phone,args.dummy,round(before["float_v"],2),round(before["float_v"]-.01,2))
        finally:phone.close()


def eventually_exported(phone,status,seconds):
    try:
        eventually(lambda:phone.js(status),lambda v:bool(re.fullmatch(r"Settings file exported . \d+ bytes verified\.",v or "")),seconds)
        return True
    except TimeoutError:return False


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--port",type=int,default=19223);p.add_argument("--device",required=True)
    p.add_argument("--dummy",required=True)
    p.add_argument("--existing",action="store_true",help="Use the already verified exported bench file in On My iPhone.")
    print(json.dumps(run(p.parse_args()),indent=2))
