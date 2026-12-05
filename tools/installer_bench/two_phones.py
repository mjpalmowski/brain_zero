"""Verify that the two enrolled physical phones hand the spare Dashboard to each other."""
import argparse
import json
import time
from contextlib import ExitStack

from playwright.sync_api import sync_playwright
from ios_webview import DashboardInspector


class Phone:
    def __init__(self, name, js):
        self.name = name
        self.js = js

    def status(self):
        return self.js("""(() => {
          const el=document.querySelector('.installer-dashboard[open] [data-status]');
          return el?.getClientRects().length && getComputedStyle(el).visibility==='visible' ? el.textContent : '';
        })()""")

    def wait(self, predicate, timeout=35):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            status = self.status()
            if predicate(status):
                return status
            time.sleep(.2)
        raise TimeoutError(f"{self.name} Dashboard reported {self.status()!r}")

    def open(self):
        self.js("""(() => {
          const saved=JSON.parse(localStorage.getItem('brain-zero-installer-phones-v1') || '[]');
          if(!saved.some(d=>d.name==='bz-test-0001'))throw Error('Enroll the labelled spare first.');
          const d=document.querySelector('.installer-dashboard[open]');
          if(d){
            if(d.querySelector('.installer-unit').textContent!=='bz-test-0001')throw Error('Wrong controller');
            const reconnect=d.querySelector('[data-connect]');
            if(!reconnect.hidden && !reconnect.disabled)reconnect.click();
            return;
          }
          document.querySelector('#s3-dashboard-menu').click();
          const entries=[...document.querySelectorAll('dialog[open] button')].filter(b=>
            b.textContent.includes('bz-test-0001') && b.textContent.includes('Bluetooth'));
          if(entries.length!==1)throw Error('Expected one saved spare.');
          entries[0].click();
        })()""")

    def close(self):
        self.js("""(() => {
          const d=document.querySelector('.installer-dashboard[open]');
          if(!d)return;
          if(d.querySelector('.installer-unit').textContent!=='bz-test-0001')throw Error('Wrong controller');
          d.querySelector('[data-close]').click();
        })()""")


def handoff(holder, waiter):
    live = lambda text: text == "Live over Bluetooth"
    holder.open()
    holder.wait(live)
    waiter.open()
    busy = waiter.wait(lambda text: text.startswith("Another phone is using this controller"))
    if not live(holder.status()):
        raise RuntimeError("The waiting phone displaced the active Dashboard.")
    holder.close()
    released = time.monotonic()
    waiter.wait(live)
    print(json.dumps({"released_by": holder.name, "connected": waiter.name, "busy_message": busy,
                      "automatic_handoff_s": round(time.monotonic()-released, 1)}), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--android-port", type=int, required=True)
    parser.add_argument("--iphone-port", type=int, default=19223)
    parser.add_argument("--first-holder", choices=("iphone","android"), default="iphone")
    parser.add_argument("--one-way", action="store_true")
    args = parser.parse_args()
    with ExitStack() as stack:
        inspector = DashboardInspector(args.iphone_port)
        stack.callback(inspector.close)
        pw = stack.enter_context(sync_playwright())
        browser = pw.chromium.connect_over_cdp(f"http://127.0.0.1:{args.android_port}")
        pages = [p for c in browser.contexts for p in c.pages if p.locator("#s3-dashboard-menu").count()]
        if len(pages) != 1:
            raise RuntimeError("Launch the Android bench app.")
        android, iphone = Phone("android", pages[0].evaluate), Phone("iphone", inspector.js)
        holder, waiter = (iphone, android) if args.first_holder == "iphone" else (android, iphone)
        handoff(holder, waiter)
        if not args.one_way:
            handoff(waiter, holder)
