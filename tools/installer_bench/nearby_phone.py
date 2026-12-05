"""Verify owner-approved pairing on a phone and the signed-in spare Dashboard.

Use the existing USB WebView forwarding for Android or iOS. The bench owner
password is read from a local file. No pairing numbers or credentials are logged.
"""
import argparse
import json
import re
import subprocess
import time
from pathlib import Path
from xml.etree import ElementTree

from playwright.sync_api import sync_playwright, expect

from ios_webview import DashboardInspector


def android_prompt(serial):
    def adb(*cmd):
        return subprocess.check_output(["adb", "-s", serial, "shell", *cmd], stderr=subprocess.DEVNULL, timeout=8)
    adb("uiautomator", "dump", "/data/local/tmp/bz-nearby.xml")
    tree = ElementTree.fromstring(adb("cat", "/data/local/tmp/bz-nearby.xml"))
    nodes = [n.attrib for n in tree.iter("node")]
    number = next((m.group() for n in nodes if (m := re.search(r"\b\d{6}\b", n["text"]))), None)
    pair = next((n for n in nodes if n["text"].lower() in ("pair", "allow") and n["package"] in
                 ("com.android.settings","com.android.bluetooth","com.miui.securitycenter","com.android.systemui")), None)
    if not (number and pair):
        # MIUI may deliver the system comparison as a notification.
        adb("cmd","statusbar","expand-notifications")
        time.sleep(.3)
        adb("uiautomator","dump","/data/local/tmp/bz-nearby.xml")
        shade=ElementTree.fromstring(adb("cat","/data/local/tmp/bz-nearby.xml"))
        target=next((n for n in shade.iter("node") if "pairing request" in n.get("text","").lower()),None)
        if target is not None:
            x1,y1,x2,y2=map(int,re.findall(r"\d+",target.get("bounds")))
            adb("input","tap",str((x1+x2)//2),str((y1+y2)//2))
        else: adb("cmd","statusbar","collapse")
    if number and pair:
        x1,y1,x2,y2 = map(int, re.findall(r"\d+", pair["bounds"]))
        return number, lambda: adb("input","tap",str((x1+x2)//2),str((y1+y2)//2))
    return None, None


def enter_system_pin(a, pin):
    if a.phone=="iphone":
        script="""import asyncio,sys
from iphone import screen_labels,control_center
async def system_pair():
    _,rows=await screen_labels(sys.argv[1])
    assert any("bluetooth pairing request" in row.text.lower() for row in rows)
    print(*await control_center(sys.argv[1],"Pair"))
asyncio.run(system_pair())"""
        xy=subprocess.check_output([a.ios_python,"-c",script,a.udid],cwd=Path(__file__).parent,timeout=15).split()
        hid=[a.ios_python,"-m","pymobiledevice3","developer","core-device","universal-hid-service"]
        usb=["--userspace","--udid",a.udid]
        if subprocess.run(hid+["type",*usb,"--",pin],capture_output=True).returncode:
            raise RuntimeError("Could not type into iPhone pairing request")
        subprocess.run(hid+["tap",*usb,*[str(round(float(v)*65535)) for v in xy]],check=True,capture_output=True)
        return
    def adb(*args):
        return subprocess.check_output(["adb","-s",a.serial,"shell",*args],timeout=8)
    for _ in range(6):
        focus=adb("dumpsys","window").decode(errors="replace")
        if not re.search(r"mCurrentFocus=.*BluetoothPairing",focus):
            android_prompt(a.serial)
            continue
        adb("uiautomator","dump","/data/local/tmp/bz-nearby.xml")
        root=ElementTree.fromstring(adb("cat","/data/local/tmp/bz-nearby.xml"))
        if not any(n.get("class")=="android.widget.EditText" for n in root.iter("node")):
            raise AssertionError("Expected a PIN input in the Android Bluetooth dialog")
        adb("input","text",pin)
        button=next(n for n in root.iter("node") if n.get("resource-id")=="android:id/button1")
        x1,y1,x2,y2=map(int,re.findall(r"\d+",button.get("bounds")))
        adb("input","tap",str((x1+x2)//2),str((y1+y2)//2))
        return
    raise RuntimeError("Android pairing request unavailable")


def run(a):
    with sync_playwright() as w:
        owner = w.chromium.launch(channel="msedge")
        dashboard = owner.new_page()
        dashboard.goto(a.controller+a.page)
        dashboard.get_by_role("textbox",name="Password").fill(a.password_file.read_text().strip())
        dashboard.get_by_role("button",name="Sign in").click()
        expect(dashboard.locator("#nearby-request")).to_be_attached()
        identity = dashboard.evaluate("async()=> (await (await fetch('/api/system')).json()).controller")
        if identity != a.unit: raise ValueError("Wrong controller")
        if a.phone=="android":
            page=w.chromium.connect_over_cdp("http://127.0.0.1:"+str(a.port)).contexts[0].pages[0]
            js=page.evaluate
        else:
            phone=DashboardInspector(a.port); js=phone.js
        def click(css): js("document.querySelector("+repr(css)+").click()")
        def visible(css): return js("!!document.querySelector("+repr(css)+")?.offsetWidth")
        def status(): return js("document.querySelector('.installer-dashboard[open] [data-status]')?.textContent") or ""
        if visible('.installer-dashboard[open] [data-close]'):click('.installer-dashboard [data-close]')
        if not visible('#pair-nearby'):
            click('#s3-dashboard-menu')
        click('#pair-nearby')
        deadline=time.monotonic()+85
        decided=False; last=""
        while time.monotonic()<deadline:
            found=js("[...document.querySelectorAll('#nearby-devices button')].map(b=>b.textContent)")
            choice="brain_zero "+a.radio[-5:].upper()
            if choice in found:
                js("[...document.querySelectorAll('#nearby-devices button')].find(b=>b.textContent==="+repr(choice)+").click()")
            msg=status()
            if msg!=last and msg:
                print(re.sub(r"\b\d{6}\b","[number]",msg),flush=True); last=msg
            if msg=="Live over Bluetooth":
                assert decided and a.decision=="approve", "Unexpected live Dashboard"
                assert js("JSON.parse(localStorage.getItem('brain-zero-installer-phones-v1')).some(d=>d.id==="+repr(a.radio)+")")
                print("Approved phone received an enrolled live snapshot.",flush=True);break
            if decided and a.decision=="decline" and ("ended" in msg.lower() or "disconnect" in msg.lower() or "not connected" in msg.lower()):
                print("Declined phone received no Dashboard session.",flush=True);break
            if not decided and dashboard.locator('#nearby-request').is_visible() and dashboard.locator('#nearby-code').inner_text()=='':
                assert 'Approve this phone' in dashboard.locator('#nearby-instruction').inner_text()
                dashboard.locator('#nearby-allow' if a.decision=="approve" else '#nearby-deny').click()
                decided=True
                if a.decision=="approve":
                    code=dashboard.locator('#nearby-code')
                    expect(code).to_have_text(re.compile(r"^\d{6}$"),timeout=6500)
                    enter_system_pin(a,code.inner_text())
                    print("Entered the owner Dashboard PIN in the phone's Bluetooth request.",flush=True)
                continue
            if not decided and dashboard.locator('#nearby-request').is_visible():
                expected=dashboard.locator('#nearby-code').inner_text()
                assert re.fullmatch(r"\d{6}",expected)
                match=re.search(r"\b\d{6}\b",msg)
                confirm=None
                if not match and a.phone=="android":
                    shown,confirm=android_prompt(a.serial)
                elif not match:
                    # The USB iOS runtime may live in a separate virtual environment.
                    probe = """import asyncio,json,re,sys
from iphone import screen_labels,control_center
async def prompt():
    _,lines=await screen_labels(sys.argv[1])
    labels=[line.text for line in lines]
    if not any('bluetooth pairing request' in label.lower() for label in labels):return None
    code=next((m.group() for label in labels if (m:=re.search(r'(?<![0-9])[0-9]{6}(?![0-9])',label))),None)
    if code:return [code,*await control_center(sys.argv[1],'Pair')]
print(json.dumps(asyncio.run(prompt())))"""
                    found=json.loads(subprocess.check_output([a.ios_python,"-c",probe,a.udid],cwd=Path(__file__).parent,timeout=15))
                    shown=found[0] if found else None
                    if found:
                        _,x,y=found
                        def confirm():
                            subprocess.run([a.ios_python,"-m","pymobiledevice3","developer","core-device","universal-hid-service","tap","--userspace","--udid",a.udid,str(round(x*65535)),str(round(y*65535))],check=True,capture_output=True)
                else: shown=match.group()
                if shown:
                    assert shown==expected,"Phone and controller show different numbers"
                    print("Phone and owner Dashboard show the same number.",flush=True)
                    if confirm and a.decision=="approve":confirm()
                    dashboard.locator('#nearby-allow' if a.decision=="approve" else '#nearby-deny').click()
                    decided=True
            time.sleep(.25)
        else:
            detail=js("document.querySelector('#discovery-status')?.textContent+' '+document.querySelector('#s3-dashboard-error')?.textContent")
            raise TimeoutError("Pairing did not finish. "+re.sub(r"\b\d{6}\b","[number]",last+" "+str(detail)))
        if a.phone=="iphone": phone.close()
        owner.close()


if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("--phone",choices=["android","iphone"],required=True)
    p.add_argument("--port",type=int,required=True)
    p.add_argument("--serial");p.add_argument("--udid");p.add_argument("--ios-python")
    p.add_argument("--page",default="/firmware");p.add_argument("--controller",required=True);p.add_argument("--unit",required=True)
    p.add_argument("--radio",required=True);p.add_argument("--password-file",type=Path,required=True)
    p.add_argument("--decision",choices=["approve","decline"],default="approve")
    run(p.parse_args())
