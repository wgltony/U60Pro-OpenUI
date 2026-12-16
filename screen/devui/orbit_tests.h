/* SPDX-License-Identifier: GPL-3.0-or-later */
static void orbit_tests(struct drm_buf *b,const char *dir) {
  char fixture[2048];
  snprintf(fixture,sizeof(fixture),
    "S 7 1 0 0 0 0 0 0 1 %llu\nO 83 320 18372 34.5 12.4 1\n"
    "H\t-65\t-87\t-11\t19\t5G SA\tn41\tAUTO\tB1,B3\tN78,N41\t502\t0\t0\t12\t35\t34200\t2\t1\t1\t4\tU60 Pro\trndis\t0\t64\t1\t1\t90\t90\t70\t4120\t450\tGood\t0\t0\t-\t100\t100\t20\t20\t中国移动\t1\t31\tonline\tlearned\t518598\t100\n"
    "j\t1\tc\t86400\t12800\t2534030705\t45741401702\t-\t-\t09:41\t0\t0\t0\t2\t1700000000\t398\t376\t342\t320\t-\t-\t163400000\t900000000\t-\t3144000000\t2534030705\n"
    "I\t02:11:22:33:44:55\t5\t-47\t1304\t192.0.2.1\tMacBook Air\t540\t38\n"
    "I\t02:11:22:33:44:56\t5\t-52\t622\t192.0.2.2\tiPhone\n"
    "I\t02:11:22:33:44:57\t2\t-71\t431\t192.0.2.3\tKindle\n"
    "I\t02:11:22:33:44:58\t5\t-62\t341\t192.0.2.4\tiPad Pro\n"
    "J 0 6 6 0 6\n.\n",(unsigned long long)time(NULL));
  assert(parse_snapshot(fixture,&data)&&data.live.has&&data.live.down==86400);
  page=MENU;dialog=dirty=0;settings_menu=TAILSCALE_MENU_PAGES;settings_zh=1;
  data.backend.has=1;data.backend.active=BK_CLASH;data.uplink.has=1;data.uplink.state='o';
  data.chart.n=60;data.chart.step=2;
  for(int i=0;i<60;i++) {
    double t=sin(i*.31),r=sin(i*.82);
    data.chart.down[i]=(unsigned)(30000+17000*t+6500*r+450*i+21000*sin(i*.13)*sin(i*.13));
    data.chart.up[i]=(unsigned)(8500+5500*r+2800*t+110*i);
  }
  press_id(b,"ob-home");assert(orbit_active());capture_both(b,dir,"earth-home");
  assert(strstr(html,"86.4")&&strstr(html,"<!--plot:")&&html_used<sizeof(html)-1);
  assert(render_changed(b,1)&&!render_changed(b,0));data.chart.down[20]++;assert(render_changed(b,0));
  orbit_sleep();assert(orbit_glance);capture_both(b,dir,"earth-wake");
  assert(!strstr(html,"act:")&&!strstr(html,"MacBook")&&!strstr(html,"中国移动"));
  assert(render_changed(b,1));ob_fx.key=0;ob_fx_paint(b,50);assert(!ob_fx_due(100)&&ob_fx_due(150));
  assert(!render_changed(b,0));copy_pixels(b);ob_fx_paint(b,550);assert(memcmp(pixels,b->map,sizeof(pixels)));
  data.live.flags=64;assert(!ob_fx_due(800));data.live.flags=0;screen_awake=0;assert(!ob_fx_due(800));screen_awake=1;
  ob_fx_paint(b,6100);assert(!ob_fx_due(6300));
  tap(80,320);orbit_swipe(-150,5,6);orbit_swipe(0,120,120);assert(orbit_glance&&!orbit_sheet&&!orbit_tab);
  orbit_swipe(5,-90,90);assert(!orbit_glance);
  data.live.fallback=76;data.live.extra=12107230;orbit_sleep();capture_both(b,dir,"earth-fallback");
  assert(strstr(html,"Relay lost"));orbit_swipe(0,-90,90);data.live.fallback=-1;
  data.live.budget_gb=100;press_id(b,"ob-usage");assert(orbit_sheet==OB_USAGE);capture_both(b,dir,"earth-usage");press_id(b,"ob-week");assert(data.live.week[6]==2534030705LL);capture_both(b,dir,"earth-week");data.live.budget_gb=0;orbit_drag(-100,7);assert(orbit_tab==0);press_id(b,"ob-back");
  press_id(b,"ob-battery");assert(orbit_sheet==OB_BATTERY);capture_both(b,dir,"earth-battery");press_id(b,"ob-thermal");assert(data.live.thermal[0]==398);capture_both(b,dir,"earth-thermal");press_id(b,"ob-back");
  press_id(b,"ob-health");assert(orbit_sheet==OB_HEALTH);capture_both(b,dir,"earth-health");press_id(b,"ob-back");
  orbit_drag(-50,1);orbit_drag(-100,80);assert(!orbit_tab);orbit_drag(-80,9);assert(orbit_tab==OB_RADIO);
  capture_both(b,dir,"earth-network");assert(ob_cell_ok()&&data.toolbox.channel==518598&&data.toolbox.width_mhz==100&&strstr(html,"100 MHz"));
  press_id(b,"ob-sim");capture_both(b,dir,"earth-sim");assert(strstr(html,"Saved for this SIM"));
  strcpy(data.toolbox.service,"limited");assert(!ob_cell_ok()&&ob_cell_bad()&&!ob_matched());
  strcpy(data.toolbox.service,"offline");strcpy(data.toolbox.apn_state,"unmatched");capture_both(b,dir,"earth-unmatched");
  press_id(b,"ob-apn");assert(!strcmp(test_request,"share apn\n")&&ob_code.kind==4);press_id(b,"ob-back");
  strcpy(data.toolbox.service,"online");strcpy(data.toolbox.apn_state,"learned");
  press_id(b,"ob-compare");press_id(b,"ob-a");
  orbit_sample();assert(!places[0].n);
  for(int i=0;i<4;i++){data.toolbox.sampled+=10;orbit_sample();orbit_sample();}
  assert(measuring<0&&places[0].n==4);press_id(b,"ob-b");
  for(int i=0;i<4;i++){data.toolbox.sampled+=10;data.toolbox.sinr=10;data.toolbox.rsrp=-94-i;orbit_sample();}
  capture_both(b,dir,"earth-compare");assert(strstr(html,"Better SINR at A"));press_id(b,"ob-back");
  press_id(b,"ob-next");assert(orbit_tab==OB_CLIENTS);capture_both(b,dir,"earth-clients");
  assert(data.wsta[0].down==540&&data.wsta[1].down==-1);
  assert(!ob_decode("Q 22 101\n")&&!ob_decode("Q 21 111\n"));
  char qr[448]="Q 21 ";memset(qr+5,'1',441);qr[446]='\n';qr[447]=0;
  assert(ob_decode(qr));orbit_sheet=OB_SHARE;ob_code.kind=2;ob_code.until=100;
  render(b);assert(strstr(html,"<!--share-->")&&!strstr(html,"111111111111111111"));
  ob_code_tick(100);assert(!orbit_sheet&&!ob_code.n&&!ob_code.bits[0]);
  assert(ob_decode(qr));orbit_sheet=OB_SHARE;orbit_sleep();assert(!orbit_sheet&&!ob_code.n&&orbit_glance);
  orbit_swipe(0,-100,100);orbit_privacy=1;ob_open_code(0);assert(!orbit_sheet);orbit_privacy=0;
  press_id(b,"ob-next");capture_both(b,dir,"earth-routes");press_id(b,"ob-next");capture_both(b,dir,"earth-control");
  press_id(b,"ob-look");capture_both(b,dir,"earth-settings");
  stub_job="ERR changed\n";press_id(b,"ob-units");assert(ob_save_failed&&!data.live.flags);
  stub_job="SAVED 1 64\n";press_id(b,"ob-motion");assert(!strcmp(test_request,"appearance 0 motion\n")&&data.live.flags==64);
  stub_job="SAVED 2 65\n";press_id(b,"ob-night");assert(!ob_save_failed&&orbit_night);
  stub_job="OK 1\n";press_id(b,"ob-hide");press_id(b,"ob-back");
  press_id(b,"ob-next");assert(orbit_night&&orbit_privacy&&!orbit_tab);
  data.uplink.state='n';strcpy(data.uplink.ssid,"DoNotShow");render(b);assert(!strstr(html,"DoNotShow")&&!strstr(html,"86.4")&&!strstr(html,"<!--plot:"));
  data.live.source='r';render(b);assert(strstr(html,"86.4"));
  dialog=DLG_POWER;orbit_drag(100,2);assert(!orbit_tab);dialog=0;
  press_id(b,"ob-menu");assert(orbit_classic);press_id(b,"ob-home");assert(orbit_active());
  ob_protected=1;orbit_sleep();assert(ob_gate());capture_both(b,dir,"earth-lock");
  orbit_swipe(-100,0,0);assert(!orbit_tab);press_id_absent(b,"ob-sms");press_id(b,"pin-1");press_id(b,"pin-d");assert(!ob_pin_n);
  stub_job="WAIT\n";for(int i=0;i<6;i++)press_id(b,"pin-0");assert(ob_gate()&&!ob_pin_n&&ob_pin_error==2&&!ob_pin[0]);
  stub_job="OPEN\n";for(int i=0;i<6;i++)press_id(b,"pin-3");assert(!ob_gate()&&!ob_pin_n);stub_job="OK 1\n";ob_protected=0;
  char prefs[]="S 7 1 0 0 0 0 0 0 1 1700000000\nj\t1\tc\t0\t0\t0\t96000000000\t-\t-\t00:05\t3\t6\t100\nJ 0 6 6 0 6\n.\n";
  assert(parse_snapshot(prefs,&data));orbit_preferences();assert(orbit_privacy&&orbit_compact&&!orbit_night&&ob_percent()==96);
  orbit_privacy=0;orbit_preferences();assert(!orbit_privacy);
  puts("PASS Earth dashboard, chart cache, relay mismatch, privacy, gestures, A/B and classic navigation");
}
