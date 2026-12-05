"""Verify a commissioned spare's Dashboard QR against its original printed setup QR."""
import argparse
import base64
import hmac
from pathlib import Path

import cv2
import numpy as np
from playwright.sync_api import sync_playwright, expect


def decode(image):
    value, points, _ = cv2.QRCodeDetector().detectAndDecode(image)
    if points is None or not value.startswith("WIFI:T:WPA;"):
        raise ValueError("Expected a readable Wi-Fi setup QR")
    return value


def verify(args):
    printed = decode(cv2.imread(str(args.label)))
    with sync_playwright() as playwright:
        browser = playwright.chromium.launch(channel="msedge")
        page = browser.new_page()
        page.goto(args.controller + "/installer")
        page.get_by_role("textbox", name="Password").fill(args.password_file.read_text().strip())
        page.get_by_role("button", name="Sign in").click()
        expect(page.locator("#pair")).to_be_visible()
        unit = page.evaluate("async()=> (await (await fetch('/api/system')).json()).controller")
        if unit != args.unit:
            raise ValueError("Wrong bench controller")
        page.get_by_role("button", name="Show setup QR").click()
        expect(page.locator("#setup-qr")).to_be_visible()
        pixels = page.locator("#setup-qr").evaluate("c => c.toDataURL('image/png').split(',')[1]")
        image = cv2.imdecode(np.frombuffer(base64.b64decode(pixels), np.uint8), cv2.IMREAD_GRAYSCALE)
        if not hmac.compare_digest(decode(image), printed):
            raise ValueError("Printed and Dashboard setup QRs differ")
        browser.close()
    print("The printed label and the live web Dashboard decode to identical setup credentials.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--controller", required=True)
    parser.add_argument("--unit", required=True)
    parser.add_argument("--password-file", required=True, type=Path)
    parser.add_argument("--label", required=True, type=Path)
    verify(parser.parse_args())
