"""Compare the executable Wi-Fi and mobile Dashboard views against the same controller readings."""
import argparse
import gzip
import json
import re
from pathlib import Path
from urllib.parse import parse_qs, urlparse

from elftools.elf.elffile import ELFFile
from playwright.sync_api import sync_playwright, expect

TABS = {"/": "overview", "/ess": "ess", "/inverter": "inverter", "/charger": "charger",
        "/system": "system", "/user-admin": "user-admin", "/settings/mqtt": "mqtt",
        "/settings/battery": "battery", "/firmware": "firmware", "/diagnostics": "diagnostics"}
STANDALONE={"mqtt","battery","firmware","diagnostics"}
CONTROLS = """root=>Array.from(root.querySelectorAll('input,select,button,textarea,output')).map(e=>({
  id:e.id,name:e.name,type:e.type||e.tagName,value:['password','file'].includes(e.type)?'':e.value,
  options:e.tagName==='SELECT'?[...e.options].map(o=>o.value):null,
  disabled:e.matches(':disabled'),label:(e.labels?.[0]?.textContent || (e.tagName==='BUTTON'?e.textContent:'') || '').trim()
}))"""


def run(args):
    with args.elf.open("rb") as stream:
        elf=ELFFile(stream)
        symbols={s.name:s for s in elf.get_section_by_name(".symtab").iter_symbols()}
        def read(name):
            symbol=symbols["_ZL"+str(len(name))+name]
            section=elf.get_section(symbol["st_shndx"])
            start=symbol["st_value"]-section["sh_addr"]
            return section.data()[start:start+symbol["st_size"]]
        pages={p:gzip.decompress(read("CONSOLE_GZIP")) for p in TABS}
        pages["/settings/battery"]=read("BATTERY_HTML").rstrip(b"\0")
        pages["/settings/mqtt"]=read("MQTT_HTML").rstrip(b"\0")
        for name in ("firmware","diagnostics"):
            pages["/"+name]=read(name.upper()+"_HTML").rstrip(b"\0")
    snapshots=json.loads(args.readings.read_text(encoding="utf8"))
    if args.grid_fixture:
        # The MK3 bench lacks confirmed grid/PV readback. Replay the documented
        # supported state locally to exercise these real form submissions too.
        snapshots["ess"]["inverter_access"]=2
        inverter=snapshots["inverter"]
        for key,phase in (("ac_input","connected"),("pv_disable","enabled")):
            state=inverter[key]
            state.update(phase=phase,requested=False,can_enable=True)
            state["transport"].update(verified=True,supported=True)
        inverter["ac_input"].update(grid_connected=True,ignored=False)
        inverter["pv_disable"]["disabled"]=False
    models=json.loads((args.mobile/"models.json").read_text())
    inventory={}
    wifi_writes=[]
    checked_posts=[]
    checked_fields={}
    source=(args.mobile.parents[1]/"src/dashboard-panel.mjs").read_text(encoding="utf8")
    sandbox=re.search(r"setAttribute\('sandbox','([^']+)'\)",source)[1]
    def serve(route):
        url=urlparse(route.request.url)
        if url.path=="/harness":
            return route.fulfill(content_type="text/html",body=f'<iframe title="Dashboard" sandbox="{sandbox}"></iframe>')
        if url.path.startswith("/api/"):
            key=url.path[5:]+("?"+url.query if url.query else "")
            if route.request.method!="GET":
                if key in ("charger","ess","bms","mqtt","ac-input/settings","pv-disable/settings") and route.request.method=="POST":
                    wifi_writes.append(parse_qs(route.request.post_data or "",keep_blank_values=True))
                    return route.fulfill(json={"ok":True,"message":"Test fixture"})
                return route.fulfill(status=409,json={"error":"Read-only reference"})
            return route.fulfill(json=snapshots.get(key,{"error":"Missing fixture"}),status=200 if key in snapshots else 404)
        if url.path.startswith("/dashboard/") and route.request.resource_type in ("script","stylesheet","image"):
            return route.abort("blockedbyclient")
        if url.path in pages:return route.fulfill(content_type="text/html",body=pages[url.path])
        resource=(args.mobile/url.path.removeprefix("/dashboard/").lstrip("/")).resolve()
        if resource.is_relative_to(args.mobile.resolve()) and resource.is_file():return route.fulfill(path=resource)
        route.fulfill(status=404,body="Unknown local resource")
    with sync_playwright() as pw:
        browser=pw.chromium.launch(channel=args.browser,headless=True)
        ctx=browser.new_context(viewport={"width":428,"height":926})
        ctx.route("**/*",serve)
        for path,name in TABS.items():
            actual=ctx.new_page()
            reference=ctx.new_page()
            reference.goto("http://dashboard.test"+path)
            actual.goto("http://dashboard.test/harness")
            # This is explicitly a UI replay. The USB acceptance scenario exercises GATT.
            actual.evaluate("""({models,snapshots})=>{
              window.edits=[];window.confirmed=false;window.prompts=0;
              addEventListener('message', e=>{
                if(e.source!==document.querySelector('iframe').contentWindow || e.data.kind!=='bz-dashboard')return;
                const {ticket,id,edit,action,values}=e.data;
                if(action==='confirm'){
                  window.prompts++;
                  e.source.postMessage({kind:'bz-dashboard-reply',ticket,accepted:window.confirmed},'*');return;
                }
                let key=Object.keys(models).find(n=>models[n].id===id);
                if(edit){
                  window.edits.push({key,fields:Object.fromEntries(values.map(([id,v])=>[models[key].fields[id-1],v]))});
                  e.source.postMessage({kind:'bz-dashboard-reply',ticket,status:200,data:{ok:true,message:'Test fixture'}},'*');return;
                }
                if(key==='overview')key='state?view=overview';
                e.source.postMessage({kind:'bz-dashboard-reply',ticket,status:!edit&&key in snapshots?200:409,
                  data:!edit?snapshots[key]||{error:'Missing fixture'}:{error:'Read-only replay'}},'*');
              });
            }""",{"models":models,"snapshots":snapshots})
            doc=name if name in STANDALONE else "console"
            actual.locator("iframe").evaluate("(e,url)=>e.src=url","/dashboard/"+doc+".html?page="+path)
            frame=actual.frame_locator("iframe")
            selector="body" if name in STANDALONE else "#"+name+"-view"
            expect(frame.locator(selector)).to_be_visible(timeout=12000)
            expect(reference.locator(selector)).to_be_visible()
            if name not in STANDALONE:
                expect(reference.locator(selector)).to_have_attribute("data-ready","true",timeout=15000)
                expect(frame.locator(selector)).to_have_attribute("data-ready","true",timeout=15000)
            if name in ("firmware","diagnostics"):
                ready="#last-update" if name=="diagnostics" else "#capacity"
                for view in (reference,frame):expect(view.locator(ready)).to_have_text(re.compile(r".+"),timeout=15000)
            expected=reference.locator(selector).evaluate(CONTROLS)
            # Dynamic form readiness can complete after the page becomes visible.
            frame.locator(selector).evaluate("e=>e.offsetHeight")
            found=frame.locator(selector).evaluate(CONTROLS)
            if found!=expected:
                diff=[(a,b) for a,b in zip(expected,found) if a!=b][:2]
                raise AssertionError(f"{path} controls differ: {len(expected)} Wi-Fi, {len(found)} mobile; {diff}")
            if name=="charger":
                voltage=frame.locator("#float_voltage")
                proposed=f"{float(voltage.input_value())-.01:.2f}"
                voltage.fill(proposed)
                frame.locator("#charger-save").click()
                actual.wait_for_function("window.prompts===1")
                assert actual.evaluate("window.edits.length")==0
                actual.evaluate("window.confirmed=true")
                frame.locator("#charger-save").click()
                actual.wait_for_function("window.edits.length===1")
                reference.on("dialog",lambda d:d.accept())
                reference.locator("#float_voltage").fill(proposed)
                with reference.expect_request(lambda r:r.method=="POST" and r.url.endswith("/api/charger")):
                    reference.locator("#charger-save").click()
                reference.wait_for_timeout(50)
                edit=actual.evaluate("window.edits[0]")
                assert edit["key"]=="charger" and {k:[v] for k,v in edit["fields"].items()}==wifi_writes[-1]
                checked_posts.append("charger: cancelled and confirmed, all four original-value and voltage fields matched")
            if name in ("mqtt","battery") or (name=="ess" and args.grid_fixture):
                key,form_id,field={"mqtt":("mqtt","f","interval_s"),"battery":("bms","battery","max_soc"),"ess":("ess","f","s5_soc")}[name]
                def submit_setting(view):
                    view.locator("#"+form_id).evaluate("""(form,key)=>{
                      const field=form.elements[key];
                      field.value=Number(field.value)<Number(field.max||100)?Number(field.value)+1:Number(field.value)-1;
                      field.dispatchEvent(new Event('input',{bubbles:true}));
                      field.dispatchEvent(new Event('change',{bubbles:true}));
                      form.requestSubmit();
                    }""",field)
                submit_setting(frame)
                actual.wait_for_function("k=>window.edits.at(-1)?.key===k",arg=key)
                with reference.expect_request(lambda req:req.method=="POST" and req.url.endswith("/api/"+key)):
                    submit_setting(reference)
                edit=actual.evaluate("window.edits.at(-1)")
                assert {k:[v] for k,v in edit["fields"].items()}==wifi_writes[-1],key
                if key=="ess":
                    assert sum(bool(re.match(r"s[1-5]_",k)) for k in edit["fields"])==35
                checked_posts.append(key+": complete web and Bluetooth form submissions matched")
            if name=="inverter" and args.grid_fixture:
                for key,field,form_id in (("ac-input/settings","ac-minutes","ac-settings"),("pv-disable/settings","pv-seconds","pv-settings")):
                    proposed=str(int(frame.locator("#"+field).input_value())+1)
                    def submit(view):
                        inp=view.locator("#"+field)
                        inp.evaluate("""(e,n)=>{e.value=n;e.dispatchEvent(new Event('input',{bubbles:true}));}""",proposed)
                        view.locator("#"+form_id).evaluate("f=>f.requestSubmit()")
                    submit(frame)
                    actual.wait_for_function("k=>window.edits.at(-1)?.key===k",arg=key)
                    with reference.expect_request(lambda req:req.method=="POST" and req.url.endswith("/api/"+key)):
                        submit(reference)
                    edit=actual.evaluate("window.edits.at(-1)")
                    assert {k:[v] for k,v in edit["fields"].items()}==wifi_writes[-1],key
                    checked_posts.append(key+": Wi-Fi values and controller revision matched the Bluetooth form")
            if name=="system":
                # Replay each field through the shipped JS bridge. Commands end in the fixture.
                for key,model in models.items():
                    if not model["edit"]:continue
                    fields={k:f"bench-{i}" for i,k in enumerate(model["fields"],1)}
                    wire=frame.locator("body").evaluate("""async(e,{key,fields})=>{
                      const body=new URLSearchParams(fields);
                      const headers={};
                      if(body.has('proof')){headers['X-Brain-Zero-OTA']=body.get('proof');body.delete('proof');}
                      return (await fetch('/api/'+key,{method:'POST',headers,body})).status;
                    }""",{"key":key,"fields":fields})
                    edit=actual.evaluate("window.edits.at(-1)")
                    assert wire==200 and edit=={"key":key,"fields":fields},key
                    checked_fields[key]=len(fields)
            inventory[path]=len(found)
            actual.close();reference.close()
        german=json.loads((args.mobile/"ui/language-de.json").read_text(encoding="utf8"))
        translated=ctx.new_page()
        translated.goto("http://dashboard.test/harness")
        translated.evaluate("""dictionary=>addEventListener('message',e=>{
          if(e.source!==document.querySelector('iframe').contentWindow || e.data?.action!=='locale')return;
          e.source.postMessage({kind:'bz-dashboard-reply',ticket:e.data.ticket,data:dictionary},'*');
        })""",german)
        translated.locator("iframe").evaluate("(e)=>e.src='/dashboard/console.html?page=%2Fcharger&lang=de'")
        localized=translated.frame_locator("iframe")
        expect(localized.locator("html")).to_have_attribute("lang","de",timeout=10000)
        english="Read from inverter"
        keys=localized.locator("#charger-read")
        expect(keys).not_to_have_text(english)
        assert keys.inner_text().strip()
        translated.close()
        browser.close()
    return {"checked_locale":"de","compiled_views":inventory,"settings_groups":len(models),"fields_exercised":checked_fields,"form_submission":checked_posts,"scope":"UI replay with captured controller readings"}


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--elf",type=Path,required=True)
    parser.add_argument("--mobile",type=Path,required=True,help="Built mobile www/dashboard")
    parser.add_argument("--readings",type=Path,required=True,help="Private fixture of read-only controller snapshots")
    parser.add_argument("--grid-fixture",action="store_true",help="Use local supported grid and PV readback fixtures")
    parser.add_argument("--browser",default="msedge")
    print(json.dumps(run(parser.parse_args()),indent=2))
