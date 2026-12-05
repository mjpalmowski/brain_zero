"""Exercise the AC and PV Dashboard against a physical BLE controller and independently observed VE.Bus dummy."""
import argparse
import hashlib
import json
import time
from contextlib import ExitStack
from pathlib import Path

import requests
from requests.auth import HTTPDigestAuth

from ios_webview import DashboardInspector


def wait(label, read, match, seconds=45):
    deadline = time.monotonic() + seconds
    while True:
        last = read()
        if match(last):
            return last
        if time.monotonic() >= deadline:
            raise TimeoutError(f"{label}: last observation {last!r}")
        time.sleep(.35)


class Dashboard:
    def __init__(self, args, stack):
        if args.phone == "iphone":
            inspector = DashboardInspector(args.port)
            stack.callback(inspector.close)
            self.root = inspector.js
            self.frame = inspector.dashboard_frame
            self.evaluate = inspector.js
        else:
            from playwright.sync_api import sync_playwright
            pw = stack.enter_context(sync_playwright())
            browser = pw.chromium.connect_over_cdp(f"http://127.0.0.1:{args.port}")
            pages = [p for ctx in browser.contexts for p in ctx.pages if p.locator(".installer-dashboard[open]").count()]
            if len(pages) != 1:
                raise RuntimeError("Open the labelled spare's Dashboard on the Android phone.")
            page = pages[0]
            self.root = page.evaluate
            self.frame = lambda: page.locator('iframe[title=Dashboard]').element_handle().content_frame()
            self.evaluate = lambda expr, ctx: ctx.evaluate(expr)
        if self.root("document.querySelector('.installer-unit')?.textContent.trim()") != "bz-test-0001":
            raise RuntimeError("Expected the labelled spare controller.")
        if self.root("document.querySelector('.installer-dashboard [data-status]')?.textContent") != "Live over Bluetooth":
            raise RuntimeError("Connect the spare over Bluetooth.")
        self.ctx = self.frame()

    def js(self, expr):
        return self.evaluate(expr, self.ctx)

    def go(self, path):
        self.ctx = self.frame()
        if self.js("window.dashboardPath") == path:
            return
        self.js(f"""document.querySelector('a[href="{path}"]').click()""")
        def current():
            try:
                self.ctx = self.frame()
                return self.js("window.dashboardPath")
            except RuntimeError:
                return None  # the iPhone replaces the packaged iframe during navigation
        wait("Dashboard navigation", current, lambda value: value == path)

    def read(self, group):
        # Split this operation so USB Web Inspector and Chromium use the same fresh BLE model read.
        for attempt in range(3):
            try:
                self.ctx = self.frame()
                self.js("void (window.benchRead=null, fetch(" + json.dumps("/api/" + group) +
                        ").then(r=>r.json()).then(v=>window.benchRead=v))")
                return wait(group, lambda: self.js("window.benchRead"), lambda value: value is not None, 20)
            except RuntimeError:
                if attempt == 2:
                    raise
                time.sleep(.3)  # navigation can retire a WebKit execution context during a read

    def usable(self, selector):
        return self.js("""(()=>{const e=document.querySelector(""" + json.dumps(selector) + """);
          if(!e || e.matches(':disabled') || e.closest('[hidden]'))return false;
          for(let p=e.parentElement;p;p=p.parentElement)if(p.tagName==='DETAILS')p.open=true;
          return Boolean(e.getClientRects().length)})()""")

    def click(self, selector):
        wait(selector, lambda: self.usable(selector), bool)
        self.js("document.querySelector(" + json.dumps(selector) + ").click()")

    def confirm(self, prefix):
        expr = "document.querySelector('#dashboard-confirm-title')?.parentElement"
        wait("Expected confirmation", lambda: self.root(expr + "?.querySelector('p')?.textContent || ''"),
             lambda text: text.startswith(prefix), 10)
        self.root(expr + ".querySelector('[value=continue]').click()")

    def edit(self, selector, value):
        wait(selector, lambda: self.usable(selector), bool)
        self.js("(()=>{const e=document.querySelector(" + json.dumps(selector) + ");e.value=" +
                json.dumps(str(value)) + ";for(const t of ['input','change'])e.dispatchEvent(new Event(t,{bubbles:true}))})()")

    def ess(self, access, run):
        self.go("/ess")
        state = self.read("ess")
        def mode(value):
            self.edit("#inverter-access", value)
            self.click("#save-access")
            return wait("Inverter access", lambda: self.read("ess"), lambda d: d["inverter_access"] == value)
        if state["inverter_access"] != 2 and (run or bool(state["settings"]["run"]) != run):
            state = mode(2)
        if bool(state["settings"]["run"]) != run:
            wait("Start ESS form", lambda: self.usable("#run") and
                 self.js("document.querySelector('#run').checked") == bool(state["settings"]["run"]), bool)
            self.click("#run")
            self.click("#f button[type=submit]")
            wait("ESS preference", lambda: self.read("ess")["settings"]["run"], lambda value: bool(value) == run)
        if self.read("ess")["inverter_access"] != access:
            mode(access)


AC = "ac-input"
PV = "pv-disable"
FIELDS = {AC: {"reconnect_soc": "#ac-soc", "reconnect_v": "#ac-voltage", "minutes": "#ac-minutes"},
          PV: {"seconds": "#pv-seconds"}}


class Fixture:
    def __init__(self, args):
        self.url = args.dummy.rstrip("/")
        self.auth = HTTPDigestAuth("bench", args.dummy_password.read_text().strip())
        self.log()

    def log(self):
        response = requests.get(self.url + "/api/log", timeout=6, allow_redirects=False)
        response.raise_for_status()
        data = response.json()
        summary = data["items"][0]["summary"]
        if data["image"]["serial"] != "HQ00000DUMY" or summary["mode"] != "mk3-bench":
            raise RuntimeError("Expected the physical MK3 dummy.")
        return data["operating"], summary, data["image"]

    def set_input(self, key, value):
        if key not in ("soc", "battery"):
            raise ValueError(key)
        self.log()
        reply = requests.post(self.url + "/api/values", data={key: value}, auth=self.auth, timeout=8, allow_redirects=False)
        reply.raise_for_status()
        assert reply.json()["ok"]
        field = "soc" if key == "soc" else "battery_v"
        wait("Dummy " + key, lambda: self.log()[1][field], lambda v: v == value)

    def image_hash(self):
        response = requests.get(self.url + "/api/settings.rvsc", params={"t": 0}, auth=self.auth,
                                timeout=10, allow_redirects=False)
        response.raise_for_status()
        if "application/octet-stream" not in response.headers.get("Content-Type", "") or not response.content:
            raise RuntimeError("The fixture did not return a settings image.")
        return hashlib.sha256(response.content).hexdigest()


def qualify(d, rig, args):
    d.go("/inverter")
    ess = d.read("ess")
    original = {g: d.read(g)["settings"] for g in (AC, PV)}
    operating, inputs, image = rig.log()
    baseline = {"settings": original, "access": ess["inverter_access"], "ess": ess["settings"],
                "soc": inputs["soc"], "battery": inputs["battery_v"], "image_sha256": rig.image_hash()}
    if args.restore:
        baseline = json.loads(args.restore.read_text())
        original = baseline["settings"]
    else:
        if not operating["mains"] or not operating["grid_connected"] or operating["ess_flags"] & 8:
            raise RuntimeError("Begin with the dummy accepting mains and PV unrestricted.")
        # A private recovery record survives USB loss or process interruption.
        with args.baseline.open("x") as f:
            json.dump(baseline, f)

    def record(event, **data):
        row = {"event": event, **data}
        print(json.dumps(row), flush=True)

    def settings(group, values):
        if d.read(group)["settings"] == values:
            return
        for key, value in values.items():
            d.edit(FIELDS[group][key], value)
        d.click("#ac-save" if group == AC else "#pv-save")
        wait(group + " settings", lambda: d.read(group)["settings"], lambda v: v == values)
        record("settings read back", group=group, values=values)

    def output(ac, pv, label, timeout=45):
        state = wait(label, lambda: rig.log()[0],
                     lambda s: s["mains"] and s["grid_connected"] == (not ac) and
                     s["main_state"] == (4 if ac else 9) and bool(s["ac_status"] & 16) == ac and
                     bool(s["ess_flags"] & 8) == pv, timeout)
        record(label, **state)
        return state

    def island():
        wait("Dashboard ready for AC session", lambda: d.read(AC), lambda v: v["can_enable"] and v["transport"]["verified"])
        d.click("#ac-ignore")
        d.confirm("Your loads will run on battery power")
        return output(True, False, "islanded")

    def restrict():
        wait("Dashboard ready for PV session", lambda: d.read(PV), lambda v: v["can_enable"] and v["transport"]["verified"])
        d.click("#pv-disable")
        d.confirm("Raise the AC output frequency")
        try:
            return output(True, True, "PV restricted", 7)
        except TimeoutError:
            record("PV request diagnostic", model=d.read(PV), feedback=d.js("document.querySelector('#pv-feedback').textContent"))
            raise

    def cleanup():
        d.go("/inverter")
        for key in ("soc","battery"):
            current = rig.log()[1]["soc" if key == "soc" else "battery_v"]
            if current != baseline[key]:
                rig.set_input(key, baseline[key])
        if d.read(PV)["requested"]:
            d.click("#pv-restore")
        if d.read(PV)["settings"] != original[PV]:
            if not d.read(AC)["requested"]:
                island()
            settings(PV, original[PV])
        if d.read(AC)["requested"]:
            d.click("#ac-reconnect")
        output(False, False, "grid and PV restored")
        settings(AC, original[AC])

    try:
        if args.restore:
            if any(d.read(g)["settings"] != original[g] for g in (AC, PV)):
                d.ess(2, True)
        else:
            d.ess(2, True)
            d.go("/inverter")
            ready = wait("AC enable", lambda: d.read(AC), lambda v:v["can_enable"], 90)
            # Both trip points are above their original values and below the live measurements.
            ac = {"minutes": 2 if original[AC]["minutes"] != 2 else 3,
                  "reconnect_soc": int(max(original[AC]["reconnect_soc"],ready["effective_soc_floor"]) + 3),
                  "reconnect_v": round(original[AC]["reconnect_v"] + .3, 1)}
            if ac["reconnect_soc"] + 2 >= baseline["soc"] or ac["reconnect_v"] >= baseline["battery"]:
                raise RuntimeError("Insufficient battery headroom for independent trip-point tests.")
            seconds = 15 if original[PV]["seconds"] != 15 else 20
            settings(AC, ac)
            start = time.monotonic()
            island()
            settings(PV, {"seconds": seconds})
            isolated = rig.log()[0]
            limited = restrict()
            assert limited["ess_flags"] == isolated["ess_flags"] | 8
            wait("Dashboard PV readback", lambda: d.js("document.querySelector('#pv-status').textContent"),
                 lambda text: text.startswith("PV restriction confirmed"), seconds)
            d.click("#pv-restore")
            manual = output(True, False, "manual PV restore")
            assert manual["ess_flags"] == isolated["ess_flags"]
            restrict()
            pv_start = time.monotonic()
            automatic = output(True, False, "timed PV restore", seconds+12)
            elapsed = time.monotonic()-pv_start
            assert seconds-3 <= elapsed <= seconds+8 and automatic["ess_flags"] == isolated["ess_flags"]
            record("PV timeout", elapsed_s=round(elapsed,1))
            settings(PV, original[PV])
            output(False, False, "timed grid return", 60*ac["minutes"]+15)
            elapsed = time.monotonic()-start
            assert 60*ac["minutes"]-3 <= elapsed <= 60*ac["minutes"]+12
            record("AC timeout", elapsed_s=round(elapsed,1))
            for key, field in (("soc","reconnect_soc"), ("battery","reconnect_v")):
                island()
                rig.set_input(key, ac[field])
                output(False, False, f"grid returned at {key} threshold")
                reason = "Battery SOC reached reconnect floor" if key == "soc" else "Low battery voltage"
                trip = wait("Dashboard trip reason", lambda: d.read(AC), lambda v: v["reason"].startswith(reason))
                assert trip["settings"] == ac
                record("trip input", input=key, value=ac[field], reason=trip["reason"])
                rig.set_input(key, baseline[key])
            island()
            d.click("#ac-reconnect")
            output(False, False, "manual grid return")
    finally:
        try:
            cleanup()
        finally:
            d.ess(baseline["access"], bool(baseline["ess"]["run"]))
    final = d.read("ess")
    assert final["settings"] == baseline["ess"] and final["inverter_access"] == baseline["access"]
    for group in (AC,PV):
        assert d.read(group)["settings"] == original[group]
    last, summary, end_image = rig.log()
    assert end_image == image and summary["setting_writes"] == inputs["setting_writes"]
    assert rig.image_hash() == baseline["image_sha256"]
    assert last["grid_connected"] and last["ess_flags"] & 8 == 0
    assert summary["soc"] == baseline["soc"] and summary["battery_v"] == baseline["battery"]
    if not args.restore:
        assert last["ac_changes"] - operating["ac_changes"] == 8
        assert last["pv_changes"] - operating["pv_changes"] == 4
    record("restoration verified", settings=original, inverter_access=final["inverter_access"],
           ess_run=final["settings"]["run"], inverter_setting_writes=summary["setting_writes"],
           image_sha256=baseline["image_sha256"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--phone", choices=("android","iphone"), required=True)
    parser.add_argument("--port", required=True, type=int)
    parser.add_argument("--dummy", required=True)
    parser.add_argument("--dummy-password", required=True, type=Path)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--baseline", type=Path, help="New private recovery file")
    group.add_argument("--restore", type=Path, help="Restore from an interrupted run")
    args = parser.parse_args()
    with ExitStack() as stack:
        qualify(Dashboard(args, stack), Fixture(args), args)
