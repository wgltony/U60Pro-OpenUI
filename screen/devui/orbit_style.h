/* SPDX-License-Identifier: GPL-3.0-or-later
 * Display-only settings. Keep the agent's revisioned Earth settings (including
 * privacy, midnight and reduced motion) untouched, even on older agents. */
struct ob_style { int palette,home,plain; };
static struct ob_style ob_style;
struct ob_palette {
  unsigned down,up,base,base_up;
  const char *accent,*secondary,*shade,*border,*selected;
};
static const struct ob_palette ob_palettes[]={
  {0x47dfff,0xffc173,0x216bff,0xf47743,"#86dcff","#ffca85","#0b2a54","#477cca","#207cfd"},
  {0xbf98ff,0xff98d0,0x694bff,0xca4eab,"#c9acff","#ffabd9","#291d47","#795cb1","#6841b4"},
  {0x52ffd0,0x78caff,0x099580,0x2876db,"#77ffcf","#87ccff","#0a3432","#258677","#086455"}
};
static const struct ob_palette *ob_palette(void) {return &ob_palettes[ob_style.palette];}
#define OB_RGB(c) ((int)((c)>>16)),((int)(((c)>>8)&255)),((int)((c)&255))
static void ob_style_css(void) {
  const struct ob_palette *p=ob_palette();
  add(".orbit-text.ice,.orbit-text.azure{color:%s}.orbit-text.lilac{color:%s}"
      ".glass.scope,.glass.dial{border-color:%s}.glass.lit,.glass.sky{background:%s;border-color:%s}",
      p->accent,p->secondary,p->border,p->shade,p->border);
  if(orbit_night)add(".glass,.glass.compact,.glass.scope,.glass.dial,.glass.quiet,.pill{background:#000000;border-color:#273443}");
}
static int ob_unpack_style(const char *s,size_t n,struct ob_style *out) {
  if(n!=8||memcmp(s,"HUD1",4)||s[4]<'0'||s[4]>'2'||s[5]<'0'||s[5]>'1'||s[6]<'0'||s[6]>'1'||s[7]!='\n')return 0;
  *out=(struct ob_style){s[4]-'0',s[5]=='1'?OB_DIAL:OB_HOME,s[6]-'0'};
  return 1;
}
#ifndef SCREEN_PREVIEW
static int ob_style_dir(void) {
  int fd=open("/data/local/tmp/openui-devui",O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC|O_RDONLY);
  if(fd<0)return -1;
  struct stat st;
  if(fstat(fd,&st)||st.st_uid!=0||(st.st_mode&0022)){close(fd);return -1;}
  return fd;
}
static void ob_load_style(void) {
  int dir=ob_style_dir();if(dir<0)return;
  int fd=openat(dir,"hud.v1",O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);close(dir);
  if(fd<0)return;
  char raw[8];struct stat st;
  if(!fstat(fd,&st)&&S_ISREG(st.st_mode)&&!st.st_uid&&st.st_size==8&&read(fd,raw,sizeof(raw))==8)
    ob_unpack_style(raw,sizeof(raw),&ob_style);
  close(fd);
}
static int ob_store_style(struct ob_style next) {
  int dir=ob_style_dir();if(dir<0)return 0;
  char raw[8]={'H','U','D','1','0'+next.palette,'0'+(next.home==OB_DIAL),'0'+next.plain,'\n'};
  char tmp[48];snprintf(tmp,sizeof(tmp),".hud-%ld.tmp",(long)getpid());
  int fd=openat(dir,tmp,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600),ok=0;
  if(fd>=0) {
    ok=write(fd,raw,sizeof(raw))==sizeof(raw)&&!fsync(fd);
    if(close(fd)||!ok||renameat(dir,tmp,dir,"hud.v1")){unlinkat(dir,tmp,0);ok=0;}
    else (void)fsync(dir);
  }
  close(dir);return ok;
}
#else
static int ob_store_style(struct ob_style next) {
  char raw[9];snprintf(raw,sizeof(raw),"HUD1%d%d%d\n",next.palette,next.home==OB_DIAL,next.plain);
  struct ob_style check;return ob_unpack_style(raw,strlen(raw),&check);
}
#endif
