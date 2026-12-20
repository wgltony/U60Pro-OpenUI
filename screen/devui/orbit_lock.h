/* SPDX-License-Identifier: GPL-3.0-or-later
 * This gates DevUI only. The physical power menu and stock recovery stay usable. */
static int ob_protected,ob_locked,ob_pin_error,ob_pin_n;
static char ob_pin[7],ob_pin_last_key;
static long long ob_pin_wait_until,ob_pin_flash_until,ob_pin_key_until;
/* Read-only wake glance remains visible while locked; swiping up opens the PIN gate. */
static int ob_gate(void) {return ob_locked&&!orbit_glance&&dialog<DLG_POWER;}
static int ob_pin_wait_left(long long now) {
  if(ob_pin_wait_until<=now)return 0;
  return (int)((ob_pin_wait_until-now+999)/1000);
}
static int ob_lock_due(long long now) {
  if(!ob_gate())return 0;
  if(ob_pin_flash_until&&now>=ob_pin_flash_until)return 1;
  if(ob_pin_key_until&&now>=ob_pin_key_until)return 1;
  if(ob_pin_wait_until>0)return 1;
  return 0;
}
static void ob_pin_reset(void) {
  relay_wipe(ob_pin,sizeof(ob_pin));ob_pin_error=ob_pin_n=0;
  ob_pin_last_key=0;ob_pin_flash_until=0;ob_pin_key_until=0;
}
static void ob_set_lock(int on) {
  ob_pin_reset();ob_pin_wait_until=0;ob_close_code();ob_locked=on;need_draw=1;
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
  if(changed||(!seen&&ob_locked!=ob_protected)) {
    ob_set_lock(ob_protected);
    if(ob_protected)orbit_glance=0;
  }
}
#endif
static void ob_lock_screen(void) {
  long long now=monotonic_ms();
  int wait_s=ob_pin_wait_left(now);
  if(!wait_s&&ob_pin_wait_until){ob_pin_wait_until=0;if(ob_pin_error==2)ob_pin_error=0;}
  int flashing=ob_pin_flash_until>now;
  if(!flashing)ob_pin_flash_until=0;
  char active_key=ob_pin_key_until>now?ob_pin_last_key:0;
  if(!active_key){ob_pin_last_key=0;ob_pin_key_until=0;}
  char sub[96];
  if(!orbit_skip_glance&&orbit_active()) {
    ob_panel(10,16,84,32,"quiet");
    ob_text(12,22,80,13,"center soft",L("‹  Glance","‹  速览"));
    ob_hit(4,8,96,48,"pin-g");
  }
  ob_text(8,29,304,16,"center soft",data.live.clock[0]?data.live.clock:"U60 Pro");
  ob_text(8,59,304,22,"center head",L("Unlock DevUI","输入屏幕密码"));
  for(int i=0;i<6;i++) {
    const char *c=flashing?"#ff7a78":i<ob_pin_n?"#82efce":"#535f77";
    ob_round(84+i*28,110,12,12,6,c);
  }
  if(wait_s>0)snprintf(sub,sizeof(sub),L("Wait %ds and retry","请等待 %d 秒后重试"),wait_s);
  else if(ob_pin_error==2)snprintf(sub,sizeof(sub),"%s",L("Wait 30s and retry","请等待 30 秒后重试"));
  else if(ob_pin_error)snprintf(sub,sizeof(sub),"%s",L("Unlock failed","未能解锁，请重试"));
  else snprintf(sub,sizeof(sub),"%s",L("Reset in the web dashboard","可在网页端 DevUI 中重置"));
  ob_text(8,137,304,13,flashing?"center coral":(ob_pin_error||wait_s>0)?"center amber":"center soft",sub);
  add("<!--pin:%d:%d:%d:%c-->",ob_pin_n,wait_s,flashing,active_key?active_key:'-');
  const char *keys[]={"1","2","3","4","5","6","7","8","9",L("Clear","清空"),"0",L("Delete","退格")};
  for(int i=0;i<12;i++) {
    int x=15+i%3*98,y=177+i/3*70;
    char ch="123456789c0d"[i];
    char id[12];snprintf(id,sizeof(id),"pin-%c",ch);
    int disabled=wait_s>0&&ch>='0'&&ch<='9';
    ob_panel(x,y,92,63,flashing?"err":active_key==ch?"lit":disabled?"quiet":"");
    int small=i==9||i==11;
    ob_text(x,y+(small?20:15),92,small?16:26,disabled?"center dim":small?"center medium":"center head",keys[i]);
    if(!disabled)ob_hit(x,y,92,63,id);
  }
}
static void ob_pin_tap(const char *a) {
  if(strncmp(a,"pin-",4)||!a[4]||a[5])return;
  char key=a[4];
  if(key=='g'){if(!orbit_skip_glance&&orbit_active()){ob_pin_reset();orbit_glance=1;need_draw=1;}return;}
  long long now=monotonic_ms();
  if(ob_pin_wait_left(now)>0&&key>='0'&&key<='9'){need_draw=1;return;}
  ob_pin_error=0;ob_pin_flash_until=0;
  ob_pin_last_key=key;ob_pin_key_until=now+140;
  if(key=='c'){ob_pin_reset();need_draw=1;return;}
  else if(key=='d'){if(ob_pin_n)ob_pin[--ob_pin_n]=0;}
  else if(key>='0'&&key<='9'&&ob_pin_n<6)ob_pin[ob_pin_n++]=key;
  if(ob_pin_n==6) {
    char req[24],reply[40]={0};snprintf(req,sizeof(req),"unlock %s\n",ob_pin);
    int ok=!exchange(req,reply,sizeof(reply));relay_wipe(req,sizeof(req));ob_pin_reset();
    if(ok&&!strcmp(reply,"OPEN\n"))ob_set_lock(0);
    else if(ok&&!strncmp(reply,"WAIT",4)) {
      int secs=30;
      if(sscanf(reply,"WAIT %d",&secs)!=1||secs<1||secs>300)secs=30;
      ob_pin_error=2;ob_pin_wait_until=monotonic_ms()+(long long)secs*1000;ob_pin_flash_until=monotonic_ms()+380;
    } else {
      ob_pin_error=1;ob_pin_flash_until=monotonic_ms()+380;
    }
  }
  need_draw=1;
}
