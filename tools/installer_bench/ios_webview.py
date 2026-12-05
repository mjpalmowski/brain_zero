"""Drive the TestFlight app's opt-in Web Inspector through a trusted USB connection."""
import argparse
import json
import re
import time
from pathlib import Path
from urllib.parse import urlparse

import requests
import websocket


class DashboardInspector:
    def __init__(self, port):
        rows=requests.get(f"http://127.0.0.1:{port}/json/list",timeout=4).json()
        targets=[r for r in rows if r["url"].rstrip("/")=="capacitor://localhost" and r["title"]=="brain_zero"]
        if len(targets)!=1:raise RuntimeError("Expected one inspectable brain_zero app on the attached iPhone.")
        endpoint=targets[0]["webSocketDebuggerUrl"]
        if urlparse(endpoint).hostname not in ("127.0.0.1","localhost"):raise ValueError("Expected a USB forwarding endpoint.")
        self.socket=websocket.create_connection(endpoint,timeout=12)
        self.next_id=0
        self.contexts={}

    def command(self, method, params):
        self.next_id+=1
        self.socket.send(json.dumps(dict(id=self.next_id,method=method,params=params)))
        while True:
            reply=json.loads(self.socket.recv())
            if reply.get("method")=="Runtime.executionContextCreated":
                c=reply["params"]["context"]
                self.contexts[c["auxData"]["frameId"]]=c["id"]
            if reply.get("id")==self.next_id:
                if "error" in reply:raise RuntimeError("Web Inspector refused "+method)
                return reply["result"]

    def js(self, expression, context=None):
        params={"expression":expression,"returnByValue":True}
        if context is not None:params["contextId"]=context
        reply=self.command("Runtime.evaluate",params)
        if reply.get("wasThrown") or "exceptionDetails" in reply:raise RuntimeError("Dashboard control unavailable.")
        return reply.get("result",{}).get("value")

    def dashboard_frame(self):
        self.command("Runtime.enable",{})
        tree=self.command("Page.getResourceTree",{})["frameTree"]
        target=next((f["frame"]["id"] for f in tree.get("childFrames",[])
                     if f["frame"]["url"].startswith("capacitor://localhost/dashboard/")),None)
        end=time.monotonic()+4
        while target and target not in self.contexts and time.monotonic()<end:
            self.js("true");time.sleep(.05)
        if target not in self.contexts:raise RuntimeError("Waiting for a packaged Dashboard view.")
        return self.contexts[target]

    def close(self):self.socket.close()


def run(a,p=None):
    owns=p is None
    if owns:p=DashboardInspector(a.port)
    q="document.querySelector"
    try:
        if a.action=="state":
            print(p.js("""JSON.stringify([...document.querySelectorAll('dialog[open]')].map(d=>({title:d.querySelector('h2')?.textContent,
             controls:[...d.querySelectorAll('button,input,summary')].filter(e=>e.getClientRects().length).map(e=>e.id||e.name||e.textContent.trim().slice(0,55)),
             status:[...d.querySelectorAll('[role=status]')].filter(e=>e.getClientRects().length).map(e=>e.textContent.slice(0,200))})))"""))
        elif a.action=="saved":
            if not p.js("!!document.querySelector('.installer-dashboard[open]')"):
                p.js("document.querySelector('#s3-dashboard-menu').click()")
                p.js("[...document.querySelectorAll('dialog[open] button')].find(b=>b.textContent.includes('bz-test-0001')&&b.textContent.includes('Bluetooth')).click()")
            elif p.js("document.querySelector('.installer-dashboard [data-connect]')?.offsetWidth>0"):
                p.js("document.querySelector('.installer-dashboard [data-connect]').click()")
            end=time.monotonic()+35
            while p.js("document.querySelector('.installer-dashboard [data-status]')?.textContent")!="Live over Bluetooth":
                if time.monotonic()>end:raise TimeoutError("Saved controller did not reconnect.")
                time.sleep(.25)
        elif a.action=="start":
            label=json.loads(a.label.read_text(encoding="utf-8-sig"))
            if label["ssid"]!="bz-test-0001":raise ValueError("Use the spare controller label.")
            p.js("(()=>{const d=document.querySelector('#onboarding-dialog');if(d?.open)return;const b=document.querySelector('#onboarding-start')||[...document.querySelectorAll('button')].find(b=>b.textContent==='Set up brain_zero');b.click()})()")
            p.js("(()=>{const f=document.querySelector('#onboarding-manual');f.closest('details').open=true;f.elements.ssid.value="+json.dumps(label["ssid"])+";f.elements.key.value="+json.dumps(label["password"])+";f.requestSubmit()})()")
        elif a.action=="joined":p.js(q+"('#onboarding-manual-ready').click()")
        elif a.action=="owner":
            pw=json.dumps(a.owner.read_text().strip())
            p.js("(()=>{const f=document.querySelector('#onboarding-owner');f.elements.password.value="+pw+";if(f.elements.confirm)f.elements.confirm.value="+pw+";f.requestSubmit()})()")
        elif a.action=="bluetooth":p.js(q+"('#onboarding-bluetooth').click()")
        elif a.action=="pair":
            pin=p.js(q+"('[data-pin]').textContent.trim()")
            if not re.fullmatch(r"\d{6}",pin or ""):raise ValueError("Expected the displayed pairing code.")
            a.pin.write_text(pin)
            p.js(q+"('[data-start-pair]').click()")
        elif a.action in ("download","upload"):
            if p.js(q+"('.installer-unit').textContent.trim()")!="bz-test-0001":raise RuntimeError("Only the spare may be exercised.")
            if p.js(q+"('[data-status]').textContent.trim()")!="Live over Bluetooth":raise RuntimeError("The spare is offline.")
            b=q+"('.installer-dashboard [data-"+a.action+"]')"
            if p.js(b+".disabled"):raise RuntimeError("File controls are busy.")
            p.js(b+".click()")
    finally:
        if owns:p.close()


if __name__=="__main__":
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("action",choices=["state","saved","start","joined","owner","bluetooth","pair","download","upload"])
    ap.add_argument("--port",type=int,default=19223)
    for name in ("label","owner","pin"):ap.add_argument("--"+name,type=Path)
    run(ap.parse_args())
