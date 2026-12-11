"""Copy DLL dependencies required by Tesseract, including delay imports; retain full fallback only if explicit."""
import sys, shutil, json
from pathlib import Path
import pefile
source=Path(sys.argv[1]);target=Path(sys.argv[2]);target.mkdir(exist_ok=True,parents=True)
available={p.name.lower():p for p in source.glob("*.dll")}
seen=set();todo=[source/"tesseract.exe"]
while todo:
    p=todo.pop()
    if p.name.lower() in seen:continue
    seen.add(p.name.lower())
    pe=pefile.PE(str(p),fast_load=True)
    pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"],pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT"]])
    for entry in list(getattr(pe,"DIRECTORY_ENTRY_IMPORT",[]))+list(getattr(pe,"DIRECTORY_ENTRY_DELAY_IMPORT",[])):
        name=entry.dll.decode("ascii").lower()
        if name in available:todo.append(available[name])
    pe.close();shutil.copy2(p,target/p.name)
removed=sorted(set(available)-seen)
print(json.dumps({"included":sorted(seen),"excluded":removed,"original_dll_bytes":sum(x.stat().st_size for x in available.values()),"selected_dll_bytes":sum(available[x].stat().st_size for x in seen if x in available)},indent=2))
