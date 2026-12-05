"""Capture read-only Dashboard models from a signed-in local controller for UI replay."""
import argparse
import getpass
import ipaddress
import json
from pathlib import Path
from urllib.parse import urlparse
import requests

READS=("state?view=overview","warning-history","ess","inverter","charger","assist","system","device",
       "device/timezones","mqtt","bms","pv-disable","ac-input","firmware","firmware/release","diagnostics")

def capture(args):
    url=urlparse(args.origin)
    if url.scheme not in ("http","https") or not url.hostname or url.username or url.password or url.path not in ("","/"):
        raise ValueError("Use the controller's local origin.")
    if not url.hostname.endswith(".local") and not ipaddress.ip_address(url.hostname).is_private:
        raise ValueError("The target must be a local controller.")
    base=args.origin.rstrip("/")
    session=requests.Session()
    session.trust_env=False
    session.headers["Origin"]=base
    def get(name):
        return session.get(base+"/api/"+name,timeout=12,allow_redirects=False)
    if get("system").status_code==401:
        password=args.owner.read_text().strip() if args.owner else getpass.getpass("Controller owner password: ")
        response=session.post(base+"/login",data={"password":password},timeout=15,allow_redirects=False)
        response.raise_for_status()
    result={}
    for name in READS:
        reply=get(name)
        if name=="bms" and reply.status_code==404:continue
        reply.raise_for_status()
        result[name]=reply.json()
    # A replay only needs the shape of protected fields and the testing state.
    result["firmware"]["token"]="0"*32
    for k in ("ssid","host","ip"):
        if result["device"]["wifi"].get(k):result["device"]["wifi"][k]="bench"
    for k in ("user","host"):
        if result["mqtt"]["settings"].get(k):result["mqtt"]["settings"][k]="bench"
    with args.output.open("x",encoding="utf8") as f:json.dump(result,f)
    print(f"Captured {len(result)} read-only models.")

if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--origin",required=True)
    parser.add_argument("--owner",type=Path,help="Private owner-password file")
    parser.add_argument("--output",type=Path,required=True,help="New private fixture file")
    capture(parser.parse_args())
