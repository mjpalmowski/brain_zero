"""Independently verify and read the VE.Bus bench dummy."""
import time
import requests


def dummy(url):
    response=requests.get(url.rstrip("/")+"/api/log",timeout=5,allow_redirects=False)
    response.raise_for_status()
    data=response.json()
    if data["image"]["serial"]!="HQ00000DUMY" or data["items"][0]["summary"]["mode"]!="mk3-bench":
        raise RuntimeError("This is not the dummy inverter.")
    return data["image"],data["items"][0]["summary"]["setting_writes"]


def eventually(read, match, timeout=75):
    end=time.monotonic()+timeout
    while time.monotonic()<end:
        value=read()
        if match(value):return value
        time.sleep(.35)
    raise TimeoutError("Timed out waiting for independent readback.")
