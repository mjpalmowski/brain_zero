"""Select Installer Bluetooth in AP setup and pair a dedicated Android bench phone over USB."""
import argparse
import json
import re
import subprocess
import time
from pathlib import Path
from xml.etree import ElementTree

from playwright.sync_api import sync_playwright,expect


def run(args):
    unit=json.loads(args.label.read_text(encoding="utf-8-sig"))
    if unit["ssid"]!="bz-test-0001":raise ValueError("Expected the labelled spare.")
    def adb(*cmd):
        return subprocess.check_output(["adb","-s",args.serial,*cmd],timeout=20,stderr=subprocess.DEVNULL).decode(errors="replace").strip()
    def tap(target):
        adb("shell","uiautomator","dump","/data/local/tmp/bz-bench-ui.xml")
        tree=ElementTree.fromstring(adb("shell","cat","/data/local/tmp/bz-bench-ui.xml"))
        for node in tree.iter("node"):
            attr=node.attrib
            if target.casefold() in (attr.get("text","").casefold(),attr.get("resource-id","").casefold()):
                bounds=list(map(int,re.findall(r"\d+",attr["bounds"])))
                adb("shell","input","tap",str((bounds[0]+bounds[2])//2),str((bounds[1]+bounds[3])//2))
                return True
        return False
    import shlex
    adb("shell","svc","wifi","enable")
    if not args.system_join:
        adb("shell","cmd wifi connect-network "+shlex.quote(unit["ssid"])+" wpa2 "+shlex.quote(unit["password"]))
    pid=adb("shell","pidof",args.package)
    if not pid.isdigit():raise RuntimeError("Launch the bench app on the connected Android phone.")
    port=adb("forward","tcp:0","localabstract:webview_devtools_remote_"+pid)
    endpoint="http://127.0.0.1:"+port
    with sync_playwright() as pw:
        browser=pw.chromium.connect_over_cdp(endpoint);page=browser.contexts[0].pages[0];page.set_default_timeout(12000)
        def visible(selector):
            return page.locator(selector).is_visible()
        if not visible(".installer-dashboard"):
            if not visible("#onboarding-dialog"):
                if visible("#onboarding-start"): page.locator("#onboarding-start").click()
                else:
                    page.locator("#mobile-menu").click()
                    page.get_by_role("button",name="Set up brain_zero",exact=True).last.click()
            if page.locator("#onboarding-manual").count():
                page.locator("#onboarding-manual").locator("..").locator("summary").click()
                manual=page.locator("#onboarding-manual")
                manual.locator("[name=ssid]").fill(unit["ssid"]);manual.locator("[name=key]").fill(unit["password"])
                manual.locator("button").click()
            until=time.monotonic()+95
            saw_chooser=False
            while not visible("#onboarding-bluetooth") and time.monotonic()<until:
                focus=adb("shell","dumpsys","window")
                if re.search(r"mCurrentFocus=.*NetworkRequestDialogActivity",focus):
                    saw_chooser=True
                    tap("Connect")
                    time.sleep(.5)
                elif visible("#onboarding-owner [name=password]"):
                    owner=page.locator("#onboarding-owner")
                    password=args.owner.read_text().strip()
                    owner.locator("[name=password]").fill(password)
                    if owner.locator("[name=confirm]").count():owner.locator("[name=confirm]").fill(password)
                    owner.locator("button[type=submit],button:not([type])").last.click()
                    page.locator("#onboarding-bluetooth").wait_for(timeout=15000)
                elif visible("#onboarding-manual-ready"):
                    page.locator("#onboarding-manual-ready").click()
                    time.sleep(.8)
                else:
                    tap("Connect")
                    time.sleep(.4)
            page.locator("#onboarding-bluetooth").click()
            if args.system_join and not saw_chooser:
                raise AssertionError("Expected Android to present its Wi-Fi chooser.")
        pin=page.locator("[data-pin]").inner_text()
        if not re.fullmatch(r"\d{6}",pin):raise RuntimeError("The app did not show a six-digit pairing code.")
        page.locator("[data-start-pair]").click()
        until=time.monotonic()+50
        while time.monotonic()<until:
            if "Live over Bluetooth"==page.locator("[data-status]").inner_text():break
            focus=adb("shell","dumpsys","window")
            if re.search(r"mCurrentFocus=.*BluetoothPairing",focus):
                adb("shell","input","text",pin)
                if not tap("android:id/button1"):raise RuntimeError("System Pair button unavailable.")
                break
            adb("shell","cmd","statusbar","expand-notifications")
            if not tap("Pairing request"):adb("shell","cmd","statusbar","collapse")
        expect(page.locator("[data-status]")).to_have_text("Live over Bluetooth",timeout=30000)
        expect(page.locator(".installer-unit")).to_have_text(unit["ssid"])
        if re.search(r"mCurrentFocus=.*NetworkRequestDialogActivity",adb("shell","dumpsys","window")):
            raise AssertionError("Android's Wi-Fi chooser is still covering the live Dashboard.")
        print(json.dumps({"unit":unit["ssid"],"paired":True,"cdp":endpoint}))
        # Keep the port for the Dashboard acceptance command.


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--serial",required=True);p.add_argument("--package",required=True)
    p.add_argument("--system-join",action="store_true",help="Start on another Wi-Fi network and exercise the native chooser.")
    p.add_argument("--label",required=True,type=Path);p.add_argument("--owner",required=True,type=Path)
    run(p.parse_args())
