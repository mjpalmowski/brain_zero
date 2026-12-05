"""USB Dashboard acceptance. Run on the paired bench app with the dummy inverter attached."""
import argparse
import json
from urllib.parse import urlparse

from playwright.sync_api import sync_playwright, expect


from dummy import dummy,eventually


def run(args):
    if not urlparse(args.cdp).hostname in ("localhost","127.0.0.1","::1"):
        raise ValueError("Use a local USB forwarding endpoint.")
    image,writes=dummy(args.dummy)
    with sync_playwright() as pw:
        browser=pw.chromium.connect_over_cdp(args.cdp)
        pages=[p for ctx in browser.contexts for p in ctx.pages if p.locator(".installer-dashboard[open]").count()]
        if len(pages)!=1:raise RuntimeError("Open the paired spare's Dashboard on the phone.")
        page=pages[0];page.set_default_timeout(30000)
        expect(page.locator(".installer-unit")).to_have_text(args.unit,ignore_case=True)
        if args.unit.lower()!="bz-test-0001":raise ValueError("Only the labelled bench controller may be changed.")
        expect(page.locator("[data-status]")).to_have_text("Live over Bluetooth")
        view=page.frame_locator("iframe[title=Dashboard]")
        # Explicitly accept only this scenario's charger confirmation.
        def confirm(d):
            if "Save these charger settings in the inverter?" in d.message: d.accept()
            else: d.dismiss()
        page.on("dialog",confirm)
        view.get_by_role("link",name="Charger",exact=True).click()
        form=view.locator("#charger-view")
        expect(form).to_have_attribute("data-ready","true")
        voltage=form.locator("#float_voltage")
        def fresh_voltage(value):
            form.locator("#charger-read").click()
            expect(form.locator("#charger-feedback")).to_contain_text("Charger settings read from the inverter",timeout=45000)
            expect(form.locator("#read-float_voltage")).to_contain_text(f"{value:.2f}")
            expect(voltage).to_have_value(f"{value:.2f}")
            expect(voltage).to_be_enabled()
        fresh_voltage(image["float_v"])
        original=float(voltage.input_value())
        if original!=image["float_v"]:raise AssertionError("Displayed voltage differs from the dummy.")
        changed=round(original-.01,2)
        if changed< float(voltage.get_attribute("min") or 0):raise ValueError("No room to lower the float voltage.")
        def set_voltage(value):
            voltage.fill(f"{value:.2f}")
            form.locator("#charger-save").click()
            confirmation=page.locator("#dashboard-confirm-title").locator("..")
            expect(confirmation).to_contain_text("Save these charger settings in the inverter?")
            confirmation.get_by_role("button",name="Continue").click()
            eventually(lambda:dummy(args.dummy),lambda x:x[0]["float_v"]==value)
            expect(form.locator("#charger-feedback")).to_contain_text("confirmed by inverter readback",timeout=45000)
            fresh_voltage(value)
        try:
            set_voltage(changed)
        finally:
            if dummy(args.dummy)[0]["float_v"]!=original:set_voltage(original)
        after,final=dummy(args.dummy)
        if after!=image or final!=writes+2:raise AssertionError("Dummy image or write count differs after restoration.")
        return {"unit":args.unit,"setting":"float_voltage","before":original,"verified":changed,
                "restored":original,"dummy_setting_writes":[writes,final]}


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cdp",required=True,help="Local Android WebView or iOS Web Inspector CDP URL")
    parser.add_argument("--unit",required=True)
    parser.add_argument("--dummy",required=True,help="Dummy inverter log origin")
    print(json.dumps(run(parser.parse_args()),indent=2))
