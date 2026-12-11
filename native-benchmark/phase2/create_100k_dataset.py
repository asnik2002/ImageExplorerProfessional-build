from __future__ import annotations
import argparse, json, os, random, shutil, time
from pathlib import Path
from PIL import Image, ImageDraw

def main():
    ap=argparse.ArgumentParser(); ap.add_argument('--root',required=True); ap.add_argument('--count',type=int,default=100000); ap.add_argument('--unique',type=int,default=10000)
    args=ap.parse_args(); root=Path(args.root); root.mkdir(parents=True,exist_ok=True)
    source=root/'_unique'; source.mkdir(exist_ok=True)
    started=time.perf_counter(); rng=random.Random(20261211)
    for i in range(args.unique):
        base=(i*37%256,i*71%256,i*113%256)
        im=Image.new('RGB',(256,256),base); d=ImageDraw.Draw(im)
        for j in range(10):
            x=(i*19+j*31)%256; y=(i*43+j*17)%256; r=4+(i+j*7)%38
            color=((i+j*13)%256,(i*3+j*29)%256,(i*7+j*47)%256)
            d.ellipse((x,y,x+r,y+r),fill=color)
            d.line((0,(i+j*23)%256,255,(i*5+j*11)%256),fill=(255-color[0],255-color[1],255-color[2]),width=2)
        im.save(source/f'src_{i:05d}.jpg',format='JPEG',quality=86,optimize=False,progressive=False)
    paths=[]; hardlinks=0; copies=0
    for i in range(args.count):
        src=source/f'src_{i%args.unique:05d}.jpg'; dst=root/f'img_{i:06d}.jpg'
        try: os.link(src,dst); hardlinks+=1
        except OSError: shutil.copyfile(src,dst); copies+=1
        paths.append(str(dst.resolve()))
    list_path=root/'files.txt'; list_path.write_text('\n'.join(paths)+'\n',encoding='utf-8')
    report={'files':len(paths),'unique_sources':args.unique,'source_bytes':sum(p.stat().st_size for p in source.glob('*.jpg')),'hardlinks':hardlinks,'copies':copies,'list_file':str(list_path.resolve()),'elapsed_ms':round((time.perf_counter()-started)*1000,2)}
    (root/'dataset-manifest.json').write_text(json.dumps(report,indent=2),encoding='utf-8'); print(json.dumps(report,indent=2))
if __name__=='__main__': main()
