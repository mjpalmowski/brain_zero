"""Exercise the first phone's native confirmation and open the spare's pairing window."""
import argparse
import re
import subprocess
import time
from xml.etree import ElementTree

from playwright.sync_api import sync_playwright, expect


def invite(serial, port):
    def adb(*args):
        return subprocess.check_output(["adb", "-s", serial, *args], timeout=10, stderr=subprocess.DEVNULL)

    def tree():
        adb("shell", "uiautomator", "dump", "/data/local/tmp/bz-invite.xml")
        return ElementTree.fromstring(adb("shell", "cat", "/data/local/tmp/bz-invite.xml"))

    def tap(node):
        x1,y1,x2,y2 = map(int, re.findall(r"\d+", node.attrib["bounds"]))
        adb("shell", "input", "tap", str((x1+x2)//2), str((y1+y2)//2))

    with sync_playwright() as pw:
        page = pw.chromium.connect_over_cdp(f"http://127.0.0.1:{port}").contexts[0].pages[0]
        dashboard = page.locator(".installer-dashboard[open]")
        expect(dashboard.locator(".installer-unit")).to_have_text("bz-test-0001")
        expect(dashboard.locator("[data-status]")).to_have_text("Live over Bluetooth")
        dashboard.locator("[data-options]").evaluate("e=>{e.open=true}")
        dashboard.locator("[data-add]").scroll_into_view_if_needed()
    # Let the native WebView own the alert. A CDP dialog handler can mask the
    # very Android confirmation that the installer will see.
    tap(next(n for n in tree().iter("node") if n.get("text") == "Add a second phone"))
    alert = tree()
    message = next(n.get("text") for n in alert.iter("node") if n.get("resource-id")=="android:id/message")
    if message != "Pair another phone? You’ll have 3 minutes. This phone stays paired.":
        raise AssertionError(f"Unexpected confirmation: {message!r}")
    tap(next(n for n in alert.iter("node") if n.get("resource-id")=="android:id/button1"))
    time.sleep(.4)
    if any(n.get("resource-id")=="android:id/message" for n in tree().iter("node")):
        raise AssertionError("A native confirmation remained after accepting.")
    print(message, flush=True)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--serial", required=True)
    p.add_argument("--port", type=int, required=True)
    args = p.parse_args()
    invite(args.serial, args.port)
