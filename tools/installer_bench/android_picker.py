"""The bench Android document picker. Select by its system accessibility labels."""
import re
import shutil
import socket
import struct
import subprocess
import time
from pathlib import Path
from xml.etree import ElementTree


class Picker:
    def __init__(self,serial):
        self.serial=serial

    def adb(self,*args):
        return subprocess.check_output(["adb","-s",self.serial,*args],timeout=15,stderr=subprocess.DEVNULL)

    def nodes(self):
        self.adb("shell","uiautomator","dump","/data/local/tmp/bz-documents.xml")
        return ElementTree.fromstring(self.adb("shell","cat","/data/local/tmp/bz-documents.xml")).iter("node")

    def find(self,names,timeout=20):
        end=time.monotonic()+timeout
        while time.monotonic()<end:
            for node in self.nodes():
                a=node.attrib
                if any(a.get(k,"").casefold() in names for k in ("text","resource-id","content-desc")):
                    return a
        raise TimeoutError("Document picker control unavailable: "+", ".join(names))

    def press(self,node,touch=False):
        left,top,right,bottom=map(int,re.findall(r"\d+",node["bounds"]))
        x,y=(left+right)//2,(top+bottom)//2
        if not touch:
            self.adb("shell","input","tap",str(x),str(y))
            return
        # DocumentsUI distinguishes finger taps on file rows from mouse clicks.
        binary=shutil.which("scrcpy")
        if not binary:raise RuntimeError("Install scrcpy 4.0 to inject USB finger taps.")
        if "scrcpy 4.0" not in subprocess.check_output([binary,"--version"],text=True):raise RuntimeError("Expected scrcpy 4.0.")
        server=Path(binary).resolve().with_name("scrcpy-server")
        if not server.is_file():raise FileNotFoundError(server)
        jar="/data/local/tmp/bz-picker-server.jar"
        self.adb("push",str(server),jar)
        port=self.adb("forward","tcp:0","localabstract:scrcpy_0b200002").decode().strip()
        process=subprocess.Popen(["adb","-s",self.serial,"shell","CLASSPATH="+jar,"app_process","/","com.genymobile.scrcpy.Server",
             "4.0","scid=0b200002","video=false","audio=false","control=true","tunnel_forward=true",
             "send_dummy_byte=false","send_device_meta=false","cleanup=false"],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        width,height=map(int,re.findall(rb"(\d+)x(\d+)",self.adb("shell","wm","size"))[-1])
        try:
            # Wait for the Android endpoint to start listening before forwarding touch.
            for _ in range(50):
                if b"scrcpy_0b200002" in self.adb("shell","cat","/proc/net/unix"):break
                time.sleep(.1)
            with socket.create_connection(("127.0.0.1",int(port)),timeout=4) as sock:
                for action,pressure in ((0,65535),(1,0)):
                    sock.sendall(struct.pack(">BBQiiHHHII",2,action,0xfffffffffffffffe,x,y,width,height,pressure,0,0))
                    time.sleep(.13)
        finally:
            process.terminate()
            self.adb("forward","--remove","tcp:"+port)

    def downloads(self):
        self.press(self.find({"show roots","show navigation drawer"},timeout=180))
        self.press(self.find({"downloads"}))

    def save(self,name):
        self.downloads()
        field=self.find({"android:id/title","com.google.android.documentsui:id/file_name","com.android.documentsui:id/file_name"})
        # Look up the editable field by its class to avoid matching a folder title.
        if field.get("class")!="android.widget.EditText":
            field=next(n.attrib for n in self.nodes() if n.attrib.get("class")=="android.widget.EditText")
        self.press(field)
        if "documentsui" not in field.get("package","").lower():
            raise RuntimeError("Expected the Android system document picker.")
        self.adb("shell","input","keyevent","KEYCODE_MOVE_END")
        self.adb("shell","input","keyevent",*["KEYCODE_DEL"]*(len(field.get("text",""))+1))
        self.adb("shell","input","text",name)
        self.press(self.find({"save","com.android.documentsui:id/action_menu_save","com.google.android.documentsui:id/action_menu_save"}))

    def open(self,name):
        self.downloads()
        self.press(self.find({name.casefold()}),touch=True)
