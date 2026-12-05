"""Exercise the app and Bluetooth Dashboard top navigation on a paired bench phone."""
import argparse
import json
import time
from contextlib import ExitStack

from playwright.sync_api import sync_playwright

from ios_webview import DashboardInspector


def wait_for(probe, description, seconds=15):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if probe():
            return
        time.sleep(0.2)
    raise TimeoutError(description)


def check(js, saved_name):
    def visible(selector):
        return js(f"!!document.querySelector({json.dumps(selector)})?.getClientRects().length")

    def click(selector):
        result = js(f"""(() => {{
            const button = document.querySelector({json.dumps(selector)});
            if (!button?.getClientRects().length || button.disabled) return false;
            button.click();
            return true;
        }})()""")
        if not result:
            raise AssertionError(f"Unavailable control: {selector}")

    if visible("dialog[open]"):
        raise RuntimeError("Close the current dialog before starting the navigation test.")
    click("#mobile-top-setup")
    wait_for(lambda: visible("#onboarding-dialog[open] #onboarding-scan"), "Setup did not open")
    click("#onboarding-close")
    click("#mobile-top-dashboard")
    wait_for(lambda: visible("#s3-dashboard-dialog[open]"), "Controller picker did not open")
    chosen = js(f"""(() => {{
        const matches = Array.from(document.querySelectorAll('#device-list button'))
            .filter(b => b.textContent === {json.dumps(saved_name + ' · Bluetooth')});
        if (matches.length !== 1) return false;
        matches[0].click();
        return true;
    }})()""")
    if not chosen:
        raise AssertionError("Expected one saved Bluetooth controller with the supplied name.")
    wait_for(lambda: js("document.querySelector('.installer-dashboard [data-status]')?.textContent") ==
             "Live over Bluetooth", "The phone did not reconnect to the spare", 45)
    wait_for(lambda: visible(".installer-dashboard iframe"), "Packaged Dashboard did not load")
    click(".installer-topnav [data-files-link]")
    if not js("""(() => {
        const d = document.querySelector('.installer-dashboard');
        const bar = d.querySelector('.installer-topnav').getBoundingClientRect();
        const file = d.querySelector('[data-download]').getBoundingClientRect();
        return bar.top >= -1 && bar.bottom <= file.top + 2 && file.bottom <= innerHeight + 2;
    })()"""):
        raise AssertionError("The file controls or pinned navigation are out of view.")
    click(".installer-topnav [data-home]")
    wait_for(lambda: js("""(() => {
        const d = document.querySelector('.installer-dashboard');
        const frame = d?.querySelector('iframe');
        return !!frame && d.scrollTop < 2 && new URL(frame.src).searchParams.get('page') === '/';
    })()"""), "Overview did not open at the top")
    click(".installer-topnav [data-switch]")
    wait_for(lambda: visible("#s3-dashboard-dialog[open]"), "Switching did not reopen Controllers")
    if visible(".installer-dashboard[open]"):
        raise AssertionError("The previous Dashboard is still open.")
    click("#s3-dashboard-cancel")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--phone", choices=["android", "iphone"], required=True)
    parser.add_argument("--port", type=int, required=True, help="Forwarded WebView inspector port")
    parser.add_argument("--name", required=True, help="Exact saved name of the paired spare")
    args = parser.parse_args()
    with ExitStack() as stack:
        if args.phone == "iphone":
            inspector = DashboardInspector(args.port)
            stack.callback(inspector.close)
            js = inspector.js
        else:
            playwright = stack.enter_context(sync_playwright())
            browser = playwright.chromium.connect_over_cdp(f"http://127.0.0.1:{args.port}")
            pages = [p for context in browser.contexts for p in context.pages
                     if p.evaluate("!!document.querySelector('#mobile-top-setup')")]
            if len(pages) != 1:
                raise RuntimeError("Expected one inspectable brain_zero app on this port.")
            js = pages[0].evaluate
        check(js, args.name)
    print(f"{args.phone}: setup, live Dashboard, settings files, overview and controller switch passed.")


if __name__ == "__main__":
    main()
