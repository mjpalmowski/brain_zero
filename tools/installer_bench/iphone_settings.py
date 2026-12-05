"""Verify reversible controller settings from four real Dashboard forms on the paired bench."""
import argparse
import json
import time
from dummy import dummy,eventually
from ios_webview import DashboardInspector

# These are thresholds and durations only. The test leaves output and radio enable switches alone.
SCENARIOS=[
    ("/settings/battery","bms","max_soc","[name=max_soc]"),
    ("/settings/mqtt","mqtt","interval_s","#interval_s"),
    ("/inverter","ac-input","minutes","#ac-minutes"),
    ("/inverter","pv-disable","seconds","#pv-seconds"),
]


def run(args):
    phone=DashboardInspector(args.port)
    records=[]
    try:
        before,count=dummy(args.dummy)
        if phone.js("document.querySelector('.installer-unit')?.textContent")!="bz-test-0001":raise ValueError("Expected the labelled spare.")
        if phone.js("document.querySelector('.installer-dashboard [data-status]')?.textContent")!="Live over Bluetooth":raise ValueError("Expected the paired spare.")
        def go(path,via=()):
            if path in via:raise RuntimeError("Dashboard link unavailable: "+path)
            context=phone.dashboard_frame()
            if phone.js("window.dashboardPath",context)==path:return context
            link="document.querySelector('a[href="+json.dumps(path)+"]')"
            if not phone.js(link+"!=null",context):
                candidates=phone.js("[...document.querySelectorAll('a[href]')].map(a=>a.getAttribute('href'))",context)
                step=next((n for n in ("/system","/") if n in candidates and n!=path and n not in via),None)
                if not step:raise RuntimeError("No Dashboard navigation to "+path)
                go(step,via+(path,))
                context=phone.dashboard_frame()
            phone.js(link+".click()",context)
            def current():
                try:
                    context=phone.dashboard_frame()
                    return context if phone.js("window.dashboardPath",context)==path else None
                except RuntimeError:return None
            return eventually(current,bool,30)
        for path,group,key,selector in SCENARIOS:
            if args.group and group not in args.group:continue
            c=go(path)
            field="document.querySelector("+json.dumps(selector)+")"
            if group in ("ac-input","pv-disable"):
                phone.js("window.benchGate=null;fetch("+json.dumps("/api/"+group)+").then(r=>r.json()).then(d=>window.benchGate={phase:d.phase,supported:d.transport.supported,verified:d.transport.verified})",c)
                gate=eventually(lambda:phone.js("window.benchGate",c),bool,18)
                unavailable=not gate["supported"] or (group=="ac-input" and (not gate["verified"] or gate["phase"]!="connected"))
                if unavailable:
                    gated=phone.js("(()=>{const f="+field+";return f.disabled||Boolean(f.closest('[hidden]'))})()",c)
                    if not gated:raise AssertionError("The Dashboard exposed an unavailable "+group+" control.")
                    records.append({"group":group,"guard":gate,"control_unavailable":True})
                    continue
            eventually(lambda:phone.js(field+"?.value",c),lambda v:v not in (None,""),30)
            def fresh():
                phone.js("window.benchSetting=undefined;fetch("+json.dumps("/api/"+group)+").then(r=>r.json()).then(d=>window.benchSetting=d.settings["+json.dumps(key)+"])",c)
                return eventually(lambda:phone.js("window.benchSetting",c),lambda v:type(v) in (float,int),20)
            base=fresh()
            cap=int(phone.js(field+".max",c) or 3600)
            proposed=base+1 if base<cap else base-1
            def update(n):
                phone.js("(()=>{const f="+field+";f.value="+json.dumps(str(n))+";for(const e of ['input','change'])f.dispatchEvent(new Event(e,{bubbles:true}));f.form.requestSubmit();})()",c)
                eventually(fresh,lambda v:v==n,35)
            try:update(proposed)
            finally:
                if fresh()!=base:update(base)
            records.append({"group":group,"field":key,"before":base,"verified":proposed,"restored":fresh()})
        if not args.group or "device/language" in args.group:
            c=go("/system")
            lang="document.querySelector('#language select')"
            base=eventually(lambda:phone.js(lang+"?.value",c),bool,25)
            def language(code):
                c=phone.dashboard_frame()
                phone.js("(()=>{const f="+lang+";f.value="+json.dumps(code)+";f.form.requestSubmit()})()",c)
                def loaded():
                    try:
                        c=phone.dashboard_frame()
                        return phone.js("document.documentElement.lang",c)==code and phone.js(lang+"?.value",c)==code
                    except RuntimeError:return False
                eventually(loaded,bool,45)
            alt="de" if base=="en" else "en"
            try:language(alt)
            finally:language(base)
            records.append({"group":"device/language","before":base,"verified":alt,"restored":base})
        after,end=dummy(args.dummy)
        if after!=before or count!=end:raise AssertionError("Controller preference edits unexpectedly changed the inverter.")
        return records
    finally:phone.close()


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("--port",type=int,default=19223);p.add_argument("--dummy",required=True)
    p.add_argument("--group",action="append",choices=[r[1] for r in SCENARIOS]+["device/language"])
    print(json.dumps(run(p.parse_args()),indent=2))
