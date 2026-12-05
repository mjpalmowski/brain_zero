"""Set one dummy voltage using the physical iPhone's rendered Dashboard and verify its write."""
import argparse
import json
import time

from dummy import dummy,eventually
from ios_webview import DashboardInspector


def set_float(p, url, target, expected):
    original,writes=dummy(url)
    if original["float_v"]!=expected or abs(target-expected)>.011:
        raise ValueError("Expected a one-step change from the dummy's known setting.")
    if p.js("document.querySelector('.installer-unit')?.textContent")!="bz-test-0001":
        raise ValueError("Expected the labelled spare.")
    if p.js("document.querySelector('.installer-dashboard [data-status]')?.textContent")!="Live over Bluetooth":
        raise ValueError("Open the connected spare's Dashboard.")
    c=p.dashboard_frame()
    if p.js("window.dashboardPath",c)!="/charger":
        p.js("document.querySelector('a[href=\"/charger\"]').click()",c)
    def charger_context():
        try:
            frame=p.dashboard_frame()
            return frame if p.js("document.querySelector('#charger-view')?.dataset.ready",frame)=="true" else None
        except (RuntimeError,StopIteration):return None
    c=eventually(charger_context,bool,35)
    def reading():
        return p.js("({value:document.querySelector('#float_voltage').value,ready:!document.querySelector('#charger-save').disabled&&!document.querySelector('#float_voltage').disabled,feedback:document.querySelector('#charger-feedback').textContent})",c)
    eventually(lambda:p.js("!document.querySelector('#charger-read').disabled",c),bool,30)
    p.js("document.querySelector('#charger-read').click()",c)
    eventually(reading,lambda v:"Reading charger settings" in v["feedback"],12)
    eventually(reading,lambda v:v["ready"] and v["value"]==f"{expected:.2f}" and "Charger settings read from the inverter" in v["feedback"])
    # The normal input event keeps the user's draft while live snapshots arrive.
    p.js("(()=>{const f=document.querySelector('#float_voltage');f.value="+json.dumps(f"{target:.2f}")+";f.dispatchEvent(new Event('input',{bubbles:true}));document.querySelector('#charger-save').click()})()",c)
    def prompt():return p.js("document.querySelector('#dashboard-confirm-title')?.parentElement.querySelector('p')?.textContent") or ""
    eventually(prompt,lambda t:"Save these charger settings" in t and f"{target:.2f}" in t,10)
    p.js("document.querySelector('#dashboard-confirm-title').parentElement.querySelector('[value=continue]').click()")
    updated,after=eventually(lambda:dummy(url),lambda result:result[0]["float_v"]==target)
    eventually(reading,lambda v:"confirmed by inverter readback" in v["feedback"])
    if after!=writes+1 or updated!={**original,"float_v":target}:raise AssertionError("Unexpected change to the dummy.")
    return {"setting":"float_voltage","before":expected,"verified":target,"dummy_writes":[writes,after]}


if __name__=="__main__":
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--dummy",required=True);ap.add_argument("--port",type=int,default=19223)
    ap.add_argument("--target",type=float,required=True);ap.add_argument("--expected",type=float,required=True)
    args=ap.parse_args()
    phone=DashboardInspector(args.port)
    try:print(json.dumps(set_float(phone,args.dummy,args.target,args.expected)))
    finally:phone.close()
