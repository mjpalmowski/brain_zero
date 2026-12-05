"""Assert named iPhone UI states and drive calibrated system controls over trusted USB."""
import argparse
import asyncio
import re
import subprocess
import sys
import time
from pathlib import Path
from pymobiledevice3.remote.userspace_tunnel import UserspaceRsdTunnel
from pymobiledevice3.services.accessibilityaudit import AccessibilityAudit


async def find(device, pattern, timeout):
    match=re.compile(pattern,re.IGNORECASE)
    deadline=time.monotonic()+timeout
    async with UserspaceRsdTunnel(serial=device) as rsd:
        while time.monotonic()<deadline:
            # A native document picker or SpringBoard alert changes processes.
            # Reattach between passes so stale focus events do not mask it.
            async with AccessibilityAudit(rsd) as audit:
                try:
                    async for item in audit.iter_elements():
                        if match.fullmatch(item.caption or ""):return
                        if time.monotonic()>=deadline:break
                except (KeyError,TimeoutError):
                    pass
            await asyncio.sleep(.2)
    raise TimeoutError("Expected accessibility state did not appear: "+pattern)


async def screen_labels(device):
    # System sheets do not expose frames to the USB accessibility audit. Locate
    # the named label with local OCR after asserting its accessibility role.
    # The frame stays in memory and is never used as a pass/fail assertion.
    from pymobiledevice3.services.dvt.instruments.dvt_provider import DvtProvider
    from pymobiledevice3.services.dvt.instruments.screenshot import Screenshot
    from winrt.windows.graphics.imaging import BitmapDecoder
    from winrt.windows.media.ocr import OcrEngine
    from winrt.windows.storage.streams import DataWriter, InMemoryRandomAccessStream
    async with UserspaceRsdTunnel(serial=device) as rsd:
        async with DvtProvider(rsd) as dvt:
            async with Screenshot(dvt) as screen:
                data=await screen.get_screenshot()
    stream=InMemoryRandomAccessStream()
    writer=DataWriter(stream);writer.write_bytes(data)
    await writer.store_async();writer.detach_stream();stream.seek(0)
    decoder=await BitmapDecoder.create_async(stream)
    bitmap=await decoder.get_software_bitmap_async()
    reader=OcrEngine.try_create_from_user_profile_languages()
    result=await reader.recognize_async(bitmap)
    return bitmap, result.lines


async def control_center(device, title):
    bitmap, lines=await screen_labels(device)
    candidates=[]
    for line in lines:
        words=list(line.words)
        for n in range(len(words)):
            for end in range(n+1,len(words)+1):
                if " ".join(w.text for w in words[n:end]).casefold()!=title.casefold():continue
                if n and words[n-1].text.casefold().replace("’","'")=="don't":continue
                boxes=[w.bounding_rect for w in words[n:end]]
                weight=0 if end-n==len(words) else 1
                x=(boxes[0].x+boxes[-1].x+boxes[-1].width)/2/bitmap.pixel_width
                y=(min(b.y for b in boxes)+max(b.y+b.height for b in boxes))/2/bitmap.pixel_height
                candidates.append((weight,x,y))
    if not candidates:raise RuntimeError("Native control label could not be located.")
    candidates=[i for i in candidates if i[0]==min(c[0] for c in candidates)]
    if len(candidates)!=1:raise RuntimeError("Native control label position is ambiguous.")
    return candidates[0][1:]


def main(args):
    def wait(pattern):asyncio.run(asyncio.wait_for(find(args.device,pattern,args.timeout),args.timeout+5))
    wait(args.before)
    hid=[sys.executable,"-m","pymobiledevice3","developer","core-device","universal-hid-service"]
    connection=["--userspace","--udid",args.device]
    if args.control:args.tap=asyncio.run(control_center(args.device,args.control))
    if args.tap:
        if any(not 0<n<1 for n in args.tap):raise ValueError("HID coordinates must be normalized.")
        subprocess.run(hid+["tap",*connection,*[str(round(n*65535)) for n in args.tap]],check=True,capture_output=True)
    if args.type_file:
        result=subprocess.run(hid+["type",*connection,"--",args.type_file.read_text().strip()],capture_output=True)
        if result.returncode:raise RuntimeError("iPhone declined the private input.")
    if args.after:wait(args.after)
    print("Verified iPhone accessibility state.")


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--device",required=True);p.add_argument("--before",required=True)
    p.add_argument("--control",help="Tap an accessibility-verified native button by its visible label")
    p.add_argument("--tap",type=float,nargs=2);p.add_argument("--after")
    p.add_argument("--type-file",type=Path,help="Private pairing input; never printed")
    p.add_argument("--timeout",type=int,default=25)
    main(p.parse_args())
