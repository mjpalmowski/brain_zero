"""Check unattended foreground, lock and Bluetooth handoffs on two enrolled USB phones."""
import argparse
from contextlib import ExitStack
import json
import os
import re
import subprocess
import time

from playwright.sync_api import sync_playwright
from ios_webview import DashboardInspector
from two_phones import Phone


LIVE = "Live over Bluetooth"


def command(*args):
    result = subprocess.run(args, capture_output=True, text=True, encoding="utf-8",
                            errors="replace", timeout=30, env={**os.environ, "PYTHONIOENCODING":"utf-8"})
    if result.returncode:
        raise RuntimeError(f"{args[0]} failed: {result.stderr[-600:]}")
    return result.stdout


def observe_stream(phone):
    phone.js("""(() => {
      const d = document.querySelector('.installer-dashboard[open]');
      if (d.querySelector('.installer-unit').textContent !== 'bz-test-0001') throw Error('Wrong controller');
      window.benchObserver?.disconnect();
      window.benchFrames = 0;
      const status = d.querySelector('[data-status]');
      window.benchObserver = new MutationObserver(() => {
        if (status.textContent === 'Live over Bluetooth') window.benchFrames++;
      });
      window.benchObserver.observe(status,{childList:true});
    })()""")


def verify_stream(phone):
    deadline = time.monotonic()+10
    while time.monotonic()<deadline:
        value = phone.js(r"""(() => {
          const d=document.querySelector('.full-dashboard[open]');
          const volts=d?.querySelector('[data-v]').textContent;
          return window.benchFrames >= 2 && /^\d+(\.\d+)? V$/.test(volts) ? volts : '';
        })()""")
        if value and phone.status()==LIVE:
            return value
        time.sleep(.2)
    raise AssertionError(f"{phone.name} did not receive two fresh Dashboard snapshots and a battery reading")


def run(a):
    usb = ["--userspace","--udid",a.iphone]
    def android(*args):
        return command("adb","-s",a.android,"shell",*args)
    def iphone(*args):
        return command(a.ios_python,"-m","pymobiledevice3","developer","core-device",*args)
    def launch_android():
        android("am","start","-n",a.package+"/uk.mjpalmowski.brainzero.configure.MainActivity")

    with ExitStack() as stack:
        inspector=DashboardInspector(a.iphone_port)
        stack.callback(inspector.close)
        pw=stack.enter_context(sync_playwright())
        browser=pw.chromium.connect_over_cdp(f"http://127.0.0.1:{a.android_port}")
        page=next(p for ctx in browser.contexts for p in ctx.pages if p.locator("#s3-dashboard-menu").count())
        phones={"android":Phone("android",page.evaluate),"iphone":Phone("iphone",inspector.js)}
        holder=phones[a.holder]
        waiter=phones["iphone" if a.holder=="android" else "android"]
        if a.prepare:
            waiter.close()
        holder.open()
        holder.wait(lambda s:s==LIVE)
        observe_stream(holder)
        verify_stream(holder)
        waiter.open()
        busy=waiter.wait(lambda s:s.startswith("Another phone is using this controller"))
        if holder.status()!=LIVE:
            raise AssertionError("The waiter displaced the active phone")
        observe_stream(waiter)
        start=time.monotonic()
        try:
            if a.event=="background":
                if holder.name=="android":
                    android("input","keyevent","KEYCODE_HOME")
                    if a.package in next(line for line in android("dumpsys","window").splitlines() if "mCurrentFocus=" in line):
                        raise AssertionError("Android Dashboard is still foreground")
                else:
                    iphone("launch-application",*usb,"--no-kill-existing","com.apple.Preferences")
            elif a.event=="lock":
                if holder.name=="android":
                    android("input","keyevent","KEYCODE_SLEEP")
                else:
                    iphone("hid","button",*usb,"lock")
            elif a.event=="link-loss":
                holder.js("""(() => {
                  const d=JSON.parse(localStorage.getItem('brain-zero-installer-phones-v1'))
                    .find(d=>d.name==='bz-test-0001');
                  const deviceId=Capacitor.getPlatform()==='ios' ? d?.peerId : d?.id;
                  if(!deviceId)throw Error('Missing paired controller identifier');
                  window.benchDropped=false;
                  void Capacitor.Plugins.BluetoothLe.disconnect({deviceId})
                    .then(()=>{window.benchDropped=true});
                })()""")
            elif a.event=="suspend" and holder.name=="android":
                debugger=page.context.new_cdp_session(page)
                debugger.send("Debugger.enable")
                debugger.send("Debugger.pause")
            else:
                raise ValueError("Suspend is supported on the Android bench WebView")
            waiter.wait(lambda s:s==LIVE)
            elapsed=round(time.monotonic()-start,1)
            volts=verify_stream(waiter)
            if a.event=="lock" and holder.name=="android":
                power=android("dumpsys","power")
                policy=android("dumpsys","window","policy")
                if not re.search(r"mWakefulness=(?:Asleep|Dozing)",power) or not re.search(r"^\s*showing=true$",policy,re.M):
                    raise AssertionError("Android did not report both sleep and a showing keyguard")
            if a.event=="lock" and holder.name=="iphone":
                key="com.apple.springboard.lockstate"
                state=command(a.ios_python,"-m","pymobiledevice3","notification","get-state",*usb,key)
                if not json.loads(state)[key]:
                    raise AssertionError("SpringBoard did not report a locked iPhone")
            print(json.dumps(dict(holder=holder.name,event=a.event,connected=waiter.name,
                                  automatic_handoff_s=elapsed,battery=volts,busy=busy)),flush=True)
            if a.event=="link-loss" and not holder.js("window.benchDropped"):
                raise AssertionError("The native Bluetooth plugin did not confirm the controlled disconnect")
        finally:
            if a.event=="suspend" and holder.name=="android":
                debugger.send("Debugger.resume")
                debugger.detach()
            if a.event=="background" and holder.name=="android":
                launch_android()
            if a.event=="background" and holder.name=="iphone":
                iphone("launch-application",*usb,"--no-kill-existing","uk.mjpalmowski.brainzero.configure")
        if a.event!="lock":
            holder.wait(lambda s:"Reconnect" in s and s!=LIVE)
            observe_stream(waiter)
            verify_stream(waiter)
            print("The returning phone left the new holder connected.",flush=True)


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--android",required=True)
    p.add_argument("--android-port",required=True,type=int)
    p.add_argument("--package",default="uk.mjpalmowski.brainzero.configure.onboarding")
    p.add_argument("--iphone",required=True)
    p.add_argument("--iphone-port",default=19223,type=int)
    p.add_argument("--ios-python",required=True)
    p.add_argument("--holder",choices=["android","iphone"],required=True)
    p.add_argument("--event",choices=["background","lock","link-loss","suspend"],required=True)
    p.add_argument("--prepare",action="store_true",help="Release the other phone before establishing the starting state")
    run(p.parse_args())
