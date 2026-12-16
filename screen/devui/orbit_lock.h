/* SPDX-License-Identifier: GPL-3.0-or-later
 * This gates DevUI only. The physical power menu and stock recovery stay usable. */
static int ob_protected,ob_locked,ob_pin_error,ob_pin_n;
static char ob_pin[7];
static int ob_gate(void) {return ob_locked&&dialog<DLG_POWER;}
static void ob_pin_reset(void) {
  relay_wipe(ob_pin,sizeof(ob_pin));ob_pin_error=ob_pin_n=0;
}
static void ob_set_lock(int on) {
  ob_pin_reset();ob_close_code();ob_locked=on;need_draw=1;
}
#ifndef SCREEN_PREVIEW
static void ob_lock_check(void) {
  static ino_t seen;
  struct stat st;
  int changed=0;
  if(!lstat("/data/local/tmp/openui-devui/panel.lock",&st)) {
    changed=seen!=st.st_ino;seen=st.st_ino;
    ob_protected=!S_ISREG(st.st_mode)||st.st_size!=0;
  } else {
    ob_protected=errno!=ENOENT;changed=seen!=0;seen=0;
  }
  if(changed||(!seen&&ob_locked!=ob_protected))ob_set_lock(ob_protected);
}
#endif
static void ob_lock_screen(void) {
  ob_text(8,29,304,16,"center soft",data.live.clock[0]?data.live.clock:"U60 Pro");
  ob_text(8,59,304,22,"center head",L("Unlock DevUI","输入屏幕密码"));
  for(int i=0;i<6;i++)ob_round(84+i*28,110,12,12,6,i<ob_pin_n?"#82efce":"#535f77");
  ob_text(8,137,304,13,ob_pin_error?"center amber":"center soft",ob_pin_error==2?L("Wait 30s and retry","请等待 30 秒后重试"):ob_pin_error?L("Unlock failed","未能解锁，请重试"):L("Reset in the web dashboard","可在网页端 DevUI 中重置"));
  const char *keys[]={"1","2","3","4","5","6","7","8","9",L("Clear","清空"),"0",L("Delete","退格")};
  for(int i=0;i<12;i++) {
    int x=15+i%3*98,y=177+i/3*70;
    char id[12];snprintf(id,sizeof(id),"pin-%c","123456789c0d"[i]);
    ob_panel(x,y,92,63,"");
    int small=i==9||i==11;
    ob_text(x,y+(small?20:15),92,small?16:26,"center head",keys[i]);ob_hit(x,y,92,63,id);
  }
}
static void ob_pin_tap(const char *a) {
  if(strncmp(a,"pin-",4)||!a[4]||a[5])return;
  char key=a[4];ob_pin_error=0;
  if(key=='c')ob_pin_reset();
  else if(key=='d'){if(ob_pin_n)ob_pin[--ob_pin_n]=0;}
  else if(key>='0'&&key<='9'&&ob_pin_n<6)ob_pin[ob_pin_n++]=key;
  if(ob_pin_n==6) {
    char req[24],reply[40]={0};snprintf(req,sizeof(req),"unlock %s\n",ob_pin);
    int ok=!exchange(req,reply,sizeof(reply));relay_wipe(req,sizeof(req));ob_pin_reset();
    if(ok&&!strcmp(reply,"OPEN\n"))ob_set_lock(0);
    else ob_pin_error=ok&&!strcmp(reply,"WAIT\n")?2:1;
  }
  need_draw=1;
}
