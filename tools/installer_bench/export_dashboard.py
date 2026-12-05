"""Package the signed build's Dashboard views for the phone. Run after PlatformIO."""
import argparse
import gzip
import json
import re
from pathlib import Path
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED

from elftools.elf.elffile import ELFFile


def export(firmware, output):
    with firmware.open("rb") as f:
        elf = ELFFile(f)
        symbols = {s.name: s for s in elf.get_section_by_name(".symtab").iter_symbols()}

        def asset(name):
            s = symbols["_ZL" + str(len(name)) + name]
            section = elf.get_section(s["st_shndx"])
            offset = s["st_value"] - section["sh_addr"]
            data = section.data()[offset:offset + s["st_size"]]
            return gzip.decompress(data) if data.startswith(b"\x1f\x8b") else data.removesuffix(b"\0")

        files = {}
        for name, path in {"CONSOLE_GZIP":"console.html", "MQTT_HTML":"mqtt.html",
                           "BATTERY_HTML":"battery.html","FIRMWARE_HTML":"firmware.html","DIAGNOSTICS_HTML":"diagnostics.html"}.items():
            html = asset(name).decode()
            # Distribute the actual compiled views. Only their packaged URL and
            # local resource locations change. Form validation stays in these views.
            html = html.replace("form-action 'self'", "form-action 'none'")
            # Owner approval belongs to the signed-in Wi-Fi Dashboard.
            html = html.replace("<script src='/ui/nearby.js'></script>", "")
            html = html.replace("location.pathname", "window.dashboardPath")
            html = html.replace("<title>", '<script src="./models.js"></script><script src="./bridge.js"></script><title>', 1)
            html = html.replace('href="/brand/', 'href="./brand/').replace("href='/brand/", "href='./brand/")
            html = html.replace("src='/brand/", "src='./brand/").replace("srcset='/brand/", "srcset='./brand/")
            html = html.replace('src="/ui/', 'src="./ui/').replace("src='/ui/", "src='./ui/")
            html = html.replace('href="/ui/', 'href="./ui/').replace("href='/ui/", "href='./ui/")
            assert 'src="./bridge.js"' in html, name
            html = html.replace("src='./ui/language.js' defer", "src='./ui/locale.js'")
            files[path] = html.encode()

        for key, path in {"BRAND_CSS":"brand/brand.css","BRAND_LOGO":"brand/brain-zero.svg",
                          "BRAND_LOGO_DARK":"brand/brain-zero-dark.svg","BRAND_ICON":"brand/brain-zero-icon.svg",
                          "UI_LANGUAGE_en":"ui/language.js","DEVICE_FORMS_JS":"ui/device-forms.js",
                          "DEVICE_CSS":"ui/settings.css","OPERATING_CSS":"ui/operating.css",
                          "OPERATING_JS":"ui/operating.js"}.items():
            files[path] = asset(key)
        for symbol in symbols:
            match = re.fullmatch(r"_ZL\d+UI_LANGUAGE_([A-Za-z_]+)", symbol)
            if match and match[1] != "en":
                files["ui/language-" + match[1].replace("_","-") + ".js"] = asset("UI_LANGUAGE_" + match[1])
        locales={p[len("ui/language-"):-3]:p[3:] for p in files if p.startswith("ui/language-")}
        files["ui/locale.js"]=("""(()=>{
          const files=%s;
          const lang=new URLSearchParams(location.search).get('lang');
          const name=Object.hasOwn(files,lang)?files[lang]:'language.js';
          document.write('<script defer src="./ui/'+name+'"></'+'script>');
        })();"""%json.dumps(locales)).encode()
        model_file=Path(__file__).resolve().parents[2]/"firmware/vebus_listener/src/installer_models.inc"
        rows=re.findall(r'MODEL\((\d+), "([^"]+)", (\w+), (\w+), "([^"]*)"\)',model_file.read_text())
        files["models.json"]=json.dumps({name:{"id":int(i),"read":r!="nullptr","edit":w!="nullptr","fields":fields.split()} for i,name,r,w,fields in rows},separators=(",",":")).encode()
        files["models.js"]=b"window.dashboardModels="+files["models.json"]+b";"
        output.parent.mkdir(parents=True,exist_ok=True)
        with ZipFile(output,"w") as z:
            for name,data in sorted(files.items()):
                z.writestr(ZipInfo(name),data,compress_type=ZIP_DEFLATED,compresslevel=9)
    print(f"Packaged {len(files)} Dashboard resources and {len(rows)} settings groups.")


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("firmware",type=Path)
    parser.add_argument("output",type=Path)
    args=parser.parse_args()
    export(args.firmware,args.output)
