#!/usr/bin/env python3
"""Build the DevUI renderer + OpenUI host; pinned sources, isolated native/cross objects."""
import concurrent.futures, hashlib, json, os, pathlib, shlex, shutil, struct, subprocess, sys, tarfile, urllib.request, zlib
ROOT = pathlib.Path(__file__).resolve().parents[2]
os.chdir(ROOT)
DEPS = ROOT / 'build/devui-deps'
DEPS.mkdir(parents=True, exist_ok=True)
PINS = {
 'litehtml': ('https://codeload.github.com/litehtml/litehtml/tar.gz/9bc84b8b8d15a4e50f18b327aa30955048b441c2', 'ff09151e75079bad74cb4f1dc5411e4cbc39452a9e86834df7c56289833dc53f'),
 'freetype': ('https://codeload.github.com/freetype/freetype/tar.gz/refs/tags/VER-2-13-3', 'bc5c898e4756d373e0d991bab053036c5eb2aa7c0d5c67e8662ddc6da40c4103'),
 'unifont': ('https://unifoundry.com/pub/unifont/unifont-17.0.05/font-builds/unifont-17.0.05.otf', '85701ab9b1e251ee16f4df00b13f22eac311d72b7dab427a7d975fe7f5064702'),
 # The text face: smooth outlines at any size. Unifont stays as the fallback for the
 # symbols it lacks (arrows, marks, box drawing) and for scripts outside its subset.
 'notosanssc': ('https://github.com/notofonts/noto-cjk/raw/Sans2.004/Sans/SubsetOTF/SC/NotoSansSC-Regular.otf', 'faa6c9df652116dde789d351359f3d7e5d2285a2b2a1f04a2d7244df706d5ea9'),
}
FONTS = ('unifont', 'notosanssc')
def source(name):
 url, digest = PINS[name]
 p = DEPS / (name + ('.otf' if name in FONTS else '.tar.gz'))
 if not p.exists(): p.write_bytes(urllib.request.urlopen(url, timeout=60).read())
 if hashlib.sha256(p.read_bytes()).hexdigest() != digest: raise RuntimeError(name + ' checksum mismatch')
 if name in FONTS: return p
 with tarfile.open(p) as t:
  top = t.getnames()[0].split('/')[0]
  if not (DEPS / top).exists():
   for m in t.getmembers():
    if not (DEPS / m.name).resolve().is_relative_to(DEPS.resolve()) or m.issym() or m.islnk():
     raise RuntimeError('Unsafe archive member')
   t.extractall(DEPS)
 return DEPS / top
lh, ft, font, text_font = (source(n) for n in PINS)
preview = '--preview' in sys.argv
out = ROOT / ('build/devui-native' if preview else 'build/devui-aarch64')
out.mkdir(parents=True, exist_ok=True)
cc = shlex.split(os.environ.get('CC', 'cc')) if preview else [os.environ.get('ZIG','zig'), 'cc', '-target', 'aarch64-linux-musl']
cxx = shlex.split(os.environ.get('CXX','c++')) if preview else [os.environ.get('ZIG','zig'), 'c++', '-target', 'aarch64-linux-musl']
modules = ['autofit_module_class','tt_driver_class','cff_driver_class','psaux_module_class','psnames_module_class','pshinter_module_class','sfnt_module_class','ft_smooth_renderer_class']
(out/'ftmodule_min.h').write_text('\n'.join('FT_USE_MODULE( %s, %s )' % ('FT_Driver_ClassRec' if m in ('tt_driver_class','cff_driver_class') else 'FT_Renderer_Class' if m=='ft_smooth_renderer_class' else 'FT_Module_Class',m) for m in modules))
# Embed an OFL font so device and preview use identical glyphs, no vendor assets.
# Subset the Unifont fallback to symbols/non-CJK blocks missing from NotoSansSC (~170 KB vs 5.3 MB).
def _otf_tables(buf):
 nt=struct.unpack('>H',buf[4:6])[0]
 return {buf[12+i*16:16+i*16]:struct.unpack('>II',buf[20+i*16:28+i*16]) for i in range(nt)}
def _otf_cmap(buf):
 off,_=_otf_tables(buf)[b'cmap']
 nsub=struct.unpack('>H',buf[off+2:off+4])[0]
 m={}
 for i in range(nsub):
  so=off+struct.unpack('>I',buf[off+8+i*8:off+12+i*8])[0]
  fmt=struct.unpack('>H',buf[so:so+2])[0]
  if fmt==12:
   for g in range(struct.unpack('>I',buf[so+12:so+16])[0]):
    s,e,gid=struct.unpack('>III',buf[so+16+g*12:so+28+g*12])
    for cp in range(s,e+1):m[cp]=gid+(cp-s)
  elif fmt==4 and not m:
   s2=struct.unpack('>H',buf[so+6:so+8])[0];ns=s2//2
   ec=struct.unpack(f'>{ns}H',buf[so+14:so+14+s2]);sc=struct.unpack(f'>{ns}H',buf[so+16+s2:so+16+2*s2])
   id_d=struct.unpack(f'>{ns}h',buf[so+16+2*s2:so+16+3*s2]);id_r=struct.unpack(f'>{ns}H',buf[so+16+3*s2:so+16+4*s2])
   for j in range(ns):
    if sc[j]==0xFFFF:continue
    for cp in range(sc[j],ec[j]+1):
     if id_r[j]==0:m[cp]=(cp+id_d[j])&0xFFFF
     else:
      p=so+16+3*s2+j*2+id_r[j]+(cp-sc[j])*2;g=struct.unpack('>H',buf[p:p+2])[0]
      if g:m[cp]=(g+id_d[j])&0xFFFF
 return m
def _cff_idx(buf,pos):
 c=struct.unpack('>H',buf[pos:pos+2])[0]
 if not c:return [],pos+2
 osz=buf[pos+2];p=pos+3;offs=[]
 for _ in range(c+1):offs.append(int.from_bytes(buf[p:p+osz],'big'));p+=osz
 base=p-1;return [buf[base+offs[i]:base+offs[i+1]] for i in range(c)],base+offs[-1]
def _cff_pack_idx(items):
 if not items:return b'\x00\x00'
 total=1+sum(len(x) for x in items);osz=1 if total<256 else 2 if total<65536 else 4
 out=bytearray(struct.pack('>HB',len(items),osz));cur=1
 for x in items:out.extend(cur.to_bytes(osz,'big'));cur+=len(x)
 out.extend(cur.to_bytes(osz,'big'))
 for x in items:out.extend(x)
 return bytes(out)
def _cff_int(v):return b'\x1d'+struct.pack('>i',v)
def _subset_unifont(uni_bytes, noto_bytes):
 try:
  noto_cps=set(_otf_cmap(noto_bytes));uni_map=_otf_cmap(uni_bytes)
  # Keep BMP symbols/arrows/technical/box/geometric/dingbats + non-CJK scripts missing from NotoSansSC.
  keep_cps=sorted(cp for cp in uni_map if cp not in noto_cps and (0x00A0<=cp<=0x052F or 0x2000<=cp<=0x2BFF or 0xE000<=cp<=0xF8FF and False))
  kept_gids=[0];cp_to_new={}
  for cp in keep_cps:
   og=uni_map[cp]
   if og:cp_to_new[cp]=len(kept_gids);kept_gids.append(og)
  n=len(kept_gids)
  tabs=_otf_tables(uni_bytes);cff=uni_bytes[tabs[b'CFF '][0]:tabs[b'CFF '][0]+tabs[b'CFF '][1]]
  hdr=cff[:cff[2]];names,p=_cff_idx(cff,cff[2]);_,p=_cff_idx(cff,p);strs,p=_cff_idx(cff,p);gsub,p=_cff_idx(cff,p)
  if gsub or len(names)!=1:return uni_bytes
  # Parse original Top DICT offsets for FDArray and CharStrings
  td,_=_cff_idx(cff,cff[2]+len(_cff_pack_idx(names)));td=td[0];i=0;st=[];opmap={}
  while i<len(td):
   b=td[i]
   if b<=21:op=(12,td[i+1]) if b==12 else b;i+=2 if b==12 else 1;opmap[op]=st[:];st.clear()
   elif b==28:st.append(struct.unpack('>h',td[i+1:i+3])[0]);i+=3
   elif b==29:st.append(struct.unpack('>i',td[i+1:i+5])[0]);i+=5
   elif b==30:
    i+=1
    while (td[i]&0xF)!=0xF and (td[i]>>4)!=0xF:i+=1
    i+=1;st.append(0)
   elif 32<=b<=246:st.append(b-139);i+=1
   elif 247<=b<=250:st.append((b-247)*256+td[i+1]+108);i+=2
   else:st.append(-(b-251)*256-td[i+1]-108);i+=2
  if (12,30) not in opmap or 17 not in opmap or (12,36) not in opmap:return uni_bytes
  ros=opmap[(12,30)];cs,_=_cff_idx(cff,opmap[17][0]);fds,_=_cff_idx(cff,opmap[(12,36)][0])
  if len(fds)!=1:return uni_bytes
  # Locate Private DICT inside FD 0
  fd0=fds[0];i=0;st=[];fdop={}
  while i<len(fd0):
   b=fd0[i]
   if b<=21:op=(12,fd0[i+1]) if b==12 else b;i+=2 if b==12 else 1;fdop[op]=st[:];st.clear()
   elif b==28:st.append(struct.unpack('>h',fd0[i+1:i+3])[0]);i+=3
   elif b==29:st.append(struct.unpack('>i',fd0[i+1:i+5])[0]);i+=5
   elif b==30:
    i+=1
    while (fd0[i]&0xF)!=0xF and (fd0[i]>>4)!=0xF:i+=1
    i+=1;st.append(0)
   elif 32<=b<=246:st.append(b-139);i+=1
   elif 247<=b<=250:st.append((b-247)*256+fd0[i+1]+108);i+=2
   else:st.append(-(b-251)*256-fd0[i+1]-108);i+=2
  psz,poff=fdop[18];priv=cff[poff:poff+psz]
  # Keep FD 0 prefix up to Private operator, rewrite Private offset dynamically
  fd_prefix=fd0[:fd0.rfind(b'\x12')-10] if False else None
  # Reconstruct FD 0 verbatim except replacing Private (size, offset)
  def _build_fd(p_off):
   # Original Unifont FD0 has FontMatrix + Private; copy everything before Private op
   parts=[];j=0;stk=[]
   while j<len(fd0):
    s0=j;b=fd0[j]
    if b<=21:
     op=(12,fd0[j+1]) if b==12 else b;j+=2 if b==12 else 1
     if op==18:parts.append(_cff_int(psz)+_cff_int(p_off)+b'\x12')
     else:parts.append(b''.join(stk)+fd0[s0:j])
     stk.clear()
    elif b==28:stk.append(fd0[j:j+3]);j+=3
    elif b==29:stk.append(fd0[j:j+5]);j+=5
    elif b==30:
     j+=1
     while (fd0[j]&0xF)!=0xF and (fd0[j]>>4)!=0xF:j+=1
     j+=1;stk.append(fd0[s0:j])
    elif 32<=b<=246:stk.append(fd0[j:j+1]);j+=1
    else:stk.append(fd0[j:j+2]);j+=2
   return _cff_pack_idx([b''.join(parts)])
  charset=b'\x02'+struct.pack('>HH',1,n-2)
  fdselect=b'\x03'+struct.pack('>HHBH',1,0,0,n)
  cs_idx=_cff_pack_idx([cs[g] for g in kept_gids])
  name_idx=_cff_pack_idx(names);str_idx=_cff_pack_idx(strs);gsub_idx=b'\x00\x00'
  # Fixed-size Top DICT using 5-byte ints so offsets never shift size!
  def _build_top(ch_off,fs_off,fda_off,cs_off):
   d=b''.join(_cff_int(x) for x in ros)+b'\x0c\x1e'+_cff_int(n)+b'\x0c\x22'+_cff_int(ch_off)+b'\x0f'+_cff_int(fs_off)+b'\x0c\x25'+_cff_int(fda_off)+b'\x0c\x24'+_cff_int(cs_off)+b'\x11'
   return _cff_pack_idx([d])
  top_len=len(_build_top(0,0,0,0))
  fda_len=len(_build_fd(0))
  ch_off=len(hdr)+len(name_idx)+top_len+len(str_idx)+len(gsub_idx)
  fs_off=ch_off+len(charset)
  fda_off=fs_off+len(fdselect)
  priv_off=fda_off+fda_len
  cs_off=priv_off+len(priv)
  new_cff=hdr+name_idx+_build_top(ch_off,fs_off,fda_off,cs_off)+str_idx+gsub_idx+charset+fdselect+_build_fd(priv_off)+priv+cs_idx
  # Build cmap format 12 (Windows Unicode full) + format 4 (BMP)
  groups=[]
  for cp in keep_cps:
   ng=cp_to_new[cp]
   if groups and cp==groups[-1][1]+1 and ng==groups[-1][2]+(cp-groups[-1][0]):groups[-1]=(groups[-1][0],cp,groups[-1][2])
   else:groups.append((cp,cp,ng))
  fmt12=struct.pack('>HHIII',12,0,16+12*len(groups),0,len(groups))+b''.join(struct.pack('>III',s,e,g) for s,e,g in groups)
  new_cmap=struct.pack('>HH',0,1)+struct.pack('>HHI',3,10,12)+fmt12
  # Rebuild hmtx, hhea, maxp
  hmtx_off,_=tabs[b'hmtx']
  new_hmtx=b''.join(uni_bytes[hmtx_off+g*4:hmtx_off+g*4+4] for g in kept_gids)
  hhea=bytearray(uni_bytes[tabs[b'hhea'][0]:tabs[b'hhea'][0]+tabs[b'hhea'][1]])
  struct.pack_into('>H',hhea,34,n)
  maxp=bytearray(uni_bytes[tabs[b'maxp'][0]:tabs[b'maxp'][0]+tabs[b'maxp'][1]])
  struct.pack_into('>H',maxp,4,n)
  head=bytearray(uni_bytes[tabs[b'head'][0]:tabs[b'head'][0]+tabs[b'head'][1]])
  struct.pack_into('>I',head,8,0)
  out_tabs={}
  for tag,(to,tl) in tabs.items():
   if tag in (b'GSUB',b'GPOS'):continue
   out_tabs[tag]=uni_bytes[to:to+tl]
  out_tabs.update({b'CFF ':new_cff,b'cmap':new_cmap,b'hmtx':new_hmtx,b'hhea':bytes(hhea),b'maxp':bytes(maxp),b'head':bytes(head)})
  tags=sorted(out_tabs);nt=len(tags);sr=1
  while sr*2<=nt:sr*=2
  es=sr.bit_length()-1
  dir_hdr=struct.pack('>4sHHHH',b'OTTO',nt,sr*16,es,nt*16-sr*16)
  off=12+nt*16;recs=bytearray();body=bytearray();head_off=0
  def _csum(b):
   pad=b+b'\x00'*((-len(b))&3)
   return sum(struct.unpack(f'>{len(pad)//4}I',pad))&0xFFFFFFFF
  for t in tags:
   tb=out_tabs[t];pad=tb+b'\x00'*((-len(tb))&3)
   if t==b'head':head_off=off
   recs.extend(struct.pack('>4sIII',t,_csum(tb),off,len(tb)))
   body.extend(pad);off+=len(pad)
  full=bytearray(dir_hdr+recs+body)
  struct.pack_into('>I',full,head_off+8,(0xB1B0AFBA-_csum(bytes(full)))&0xFFFFFFFF)
  return bytes(full)
 except Exception as e:
  print('Warning: fallback font subset skipped:',e,flush=True)
  return uni_bytes
font_header = out / 'devui_font.h'
font_key = hashlib.sha256(b'subset-v1'+font.read_bytes()+text_font.read_bytes()).hexdigest()
if not font_header.exists() or font_key not in font_header.read_text()[:120]:
 sub_fallback = _subset_unifont(font.read_bytes(), text_font.read_bytes())
 print(f'Embedded fonts: NotoSansSC={len(text_font.read_bytes())//1024} KB, Unifont-fallback={len(sub_fallback)//1024} KB (was {len(font.read_bytes())//1024} KB)',flush=True)
 font_header.write_text('/* '+font_key+' */\n'+''.join('static const unsigned char '+name+'[] = {\n'+','.join(map(str,raw))+'\n};\n' for name,raw in (('devui_font',text_font.read_bytes()),('devui_fallback_font',sub_fallback))))
# HTML/CSS is compiled into the component so deployment/rollback stays one-file atomic.
ui_header=out/'devui_assets.h'
ui_header.write_text('\n'.join('static const char '+p.stem.replace('-','_')+'_asset[] = '+json.dumps(p.read_text())+';' for p in sorted((ROOT/'screen/devui/ui').glob('*'))))
# Two crops of one RGB565 master (NASA PIA18033, see NOTICE). Unpack on the
# host, not per frame, and include it in the same incremental asset key.
earth = zlib.decompress((ROOT/'screen/devui/earth.rgb565.z').read_bytes())
colors = struct.unpack('<225280H', earth)
with ui_header.open('a') as assets:
 assets.write('\nstatic const uint16_t earth_pixels[] = {\n')
 for x in range(0,len(colors),320): assets.write(','.join(map(str,colors[x:x+320]))+',\n')
 assets.write('};\n')
incs=['-I'+str(out),'-I'+str(ft/'include'),'-I'+str(lh/'include'),'-I'+str(lh/'include/litehtml'),'-I'+str(lh/'src/gumbo/include'),'-I'+str(lh/'src/gumbo/include/gumbo'),'-Iscreen/devui/vendor']
# Relative __FILE__ (assert messages): the same binary from any checkout directory.
common=['-O2','-ffunction-sections','-fdata-sections','-ffile-prefix-map='+str(ROOT)+'/=']+incs
jobs=[]
for p in sorted((lh/'src').glob('*.cpp')):jobs.append((p,cxx,['-std=c++17'], 'lh_'))
for p in sorted((lh/'src/gumbo').glob('*.c')):jobs.append((p,cc,[], 'gumbo_'))
ftsrc='base/ftbase base/ftsystem base/ftinit base/ftdebug base/ftbbox base/ftbitmap base/ftglyph base/ftmm cache/ftcache autofit/autofit truetype/truetype cff/cff psaux/psaux psnames/psnames pshinter/pshinter sfnt/sfnt smooth/smooth gzip/ftgzip'.split()
for s in ftsrc:jobs.append((ft/'src'/(s+'.c'),cc,['-DFT2_BUILD_LIBRARY','-DFT_CONFIG_MODULES_H="ftmodule_min.h"'], 'ft_'))
jobs.append((ROOT/'screen/devui/vendor/html_view.cpp',cxx,['-std=c++17'],'app_'))
# Warnings as errors on our host; upstream rendering/dependencies keep their own warnings.
# Zig release optimization defines NDEBUG: keep on-device --self-test assertions active.
jobs.append((ROOT/'screen/panel.c',cc,['-UNDEBUG','-std=c11','-Wall','-Wextra','-Werror','-Wno-unused-function']+(['-DSCREEN_PREVIEW'] if preview else []),'app_'))
def compile_one(job):
 p, compiler, flags, prefix=job
 obj=out/(prefix+p.stem+'.o'); stamp=obj.with_suffix('.sha256')
 command=compiler+common+flags+['-c',str(p),'-o',str(obj)]
 dep=b''
 if prefix=='app_':
  dep=b''.join(x.read_bytes() for x in sorted((ROOT/'screen').rglob('*.h')))+ui_header.read_bytes()
 key=hashlib.sha256(p.read_bytes()+json.dumps(command).encode()+dep).hexdigest()
 if not obj.exists() or not stamp.exists() or stamp.read_text()!=key:
  r=subprocess.run(command,stdout=subprocess.PIPE,stderr=subprocess.STDOUT)
  if r.returncode: raise RuntimeError(str(p)+'\n'+r.stdout.decode(errors='replace')[:8000])
  stamp.write_text(key)
 return str(obj)
print('Building DevUI '+('native preview' if preview else 'aarch64')+' ('+str(len(jobs))+' units)',flush=True)
with concurrent.futures.ThreadPoolExecutor(max_workers=int(os.environ.get('BUILD_JOBS','4'))) as pool:
 objs=list(pool.map(compile_one,jobs))
output=ROOT/('build/screen/preview' if preview else 'build/screen/openui-screen')
output.parent.mkdir(parents=True,exist_ok=True)
subprocess.run(cxx+objs+(['-Wl,-dead_strip'] if preview and sys.platform=='darwin' else ['-Wl,--gc-sections'])+([] if preview else ['-static','-s'])+['-pthread','-lm','-o',str(output)],check=True)
print('Built '+str(output),flush=True)
if preview:subprocess.run([str(output),str(output.parent)],check=True)
