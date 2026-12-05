"""Export the spare's .rvsc, change one dummy setting, then restore it through the file picker."""
import argparse
import hashlib
import json
import re
import time

from playwright.sync_api import sync_playwright,expect
from android_picker import Picker
from dummy import dummy,eventually


def run(args):
    original,writes=dummy(args.dummy)
    unit="bz-test-0001"
    name="installer-bench-"+str(int(time.time()))+".rvsc"
    picker=Picker(args.serial)
    with sync_playwright() as pw:
        b=pw.chromium.connect_over_cdp(args.cdp)
        page=next(p for c in b.contexts for p in c.pages if p.locator(".installer-dashboard[open]").count())
        page.set_default_timeout(30000)
        expect(page.locator(".installer-unit")).to_have_text(unit)
        expect(page.locator("[data-status]")).to_have_text("Live over Bluetooth")
        files=page.locator("[data-files]")
        label=files.locator("[data-file-status]")
        files.locator("[data-download]").click()
        picker.save(name)
        expect(label).to_contain_text("bytes verified",timeout=180000)
        exported=picker.adb("exec-out","cat","/sdcard/Download/"+name)
        if not 0<len(exported)<=12288:raise ValueError("Invalid Android export length")
        frame=page.frame_locator("iframe[title=Dashboard]")
        frame.get_by_role("link",name="Charger",exact=True).click()
        form=frame.locator("#charger-view")
        expect(form).to_have_attribute("data-ready","true")
        form.locator("#charger-read").click()
        expect(form.locator("#charger-feedback")).to_contain_text("Reading charger settings",timeout=10000)
        expect(form.locator("#charger-feedback")).to_contain_text("Charger settings read from the inverter",timeout=60000)
        voltage=form.locator("#float_voltage")
        baseline=original["float_v"]
        changed=round(baseline-.01,2)
        def set_voltage(value):
            voltage.fill(f"{value:.2f}")
            form.locator("#charger-save").click()
            confirmation=page.locator("#dashboard-confirm-title").locator("..")
            expect(confirmation).to_contain_text("Save these charger settings")
            confirmation.get_by_role("button",name="Continue").click()
            eventually(lambda:dummy(args.dummy),lambda x:x[0]["float_v"]==value)
            expect(form.locator("#charger-feedback")).to_contain_text("confirmed by inverter readback",timeout=60000)
        confirmations=[]
        def approved(text):
            return bool(re.fullmatch(re.escape(name)+r" .*1 changed settings?\. Apply and verify this file on the inverter\?",text.strip()))
        def review(dialog):
            if confirmations:return  # DocumentsUI may already have acknowledged this alert.
            text=dialog.message
            if approved(text):
                dialog.accept();confirmations.append(True)
            else:dialog.dismiss()
        page.on("dialog",review)
        try:
            expect(voltage).to_have_value(f"{baseline:.2f}")
            expect(voltage).to_be_enabled()
            set_voltage(changed)
            files.locator("[data-upload]").click()
            picker.open(name)
            deadline=time.monotonic()+150
            while not confirmations and time.monotonic()<deadline:
                # A WebView JavaScript dialog is native on some Android versions.
                page.wait_for_timeout(300)
                if confirmations:break
                nodes=[n.attrib for n in picker.nodes()]
                message=next((n["text"] for n in nodes if approved(n.get("text",""))),None)
                button=next((n for n in nodes if n.get("resource-id")=="android:id/button1"),None)
                if message and button:
                    picker.press(button);confirmations.append(True)
            expect(label).to_have_text("Upload verified against a fresh inverter read.",timeout=180000)
            if not confirmations:raise AssertionError("Expected an explicit one-setting file confirmation.")
            result,final=eventually(lambda:dummy(args.dummy),lambda x:x[0]==original)
            assert final==writes+2,"Unexpected dummy write count"
        finally:
            if dummy(args.dummy)[0]["float_v"]!=baseline:
                form.locator("#charger-read").click()
                expect(form.locator("#charger-feedback")).to_contain_text("Charger settings read from the inverter",timeout=60000)
                set_voltage(baseline)
        return {"unit":unit,"file_bytes":len(exported),"sha256":hashlib.sha256(exported).hexdigest(),
                "changed_float_v":changed,"restored_float_v":baseline,"dummy_writes":[writes,final]}


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cdp",required=True);parser.add_argument("--serial",required=True)
    parser.add_argument("--dummy",required=True)
    print(json.dumps(run(parser.parse_args()),indent=2))
