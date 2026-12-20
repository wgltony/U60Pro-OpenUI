/* SPDX-License-Identifier: GPL-3.0-or-later */
static void orbit_tests(struct drm_buf *b,const char *dir) {
  char fixture[2560];
  snprintf(fixture,sizeof(fixture),
    "S 7 1 0 0 0 0 0 0 1 %llu\nO 83 320 18372 34.5 12.4 1\n"
    "K\t12\t1\t1\t1\trule\t3600\t43008\t3\t1\tv1.19.13\t-\n"
    "T\t9\t42\t0\tStopped\t0\t-\t%llu\n"
    "H\t-65\t-87\t-11\t19\t5G SA\tn41\tAUTO\tB1,B3\tN78,N41\t502\t0\t0\t12\t35\t34200\t2\t1\t1\t4\tU60 Pro\trndis\t0\t64\t1\t1\t90\t90\t70\t4120\t450\tGood\t0\t0\t-\t100\t100\t20\t20\t中国移动\t1\t31\tonline\tlearned\t518598\t100\tonline\tready\n"
    "j\t1\tc\t86400\t12800\t2534030705\t45741401702\t-\t-\t09:41\t0\t0\t0\t2\t1700000000\t398\t376\t342\t320\t-\t-\t163400000\t900000000\t-\t3144000000\t2534030705\t1\t0\tactive\t328\t7\t0\n"
    "v\t1\t1\t0\t1\t5400\t1\t45\t7\t30\tcommute\t1245\t38\t12\n"
    "I\t02:11:22:33:44:55\t5\t-47\t1304\t192.0.2.1\tMacBook Air\t154000\t12800\n"
    "I\t02:11:22:33:44:56\t5\t-52\t622\t192.0.2.2\tiPhone\n"
    "I\t02:11:22:33:44:57\t2\t-71\t431\t192.0.2.3\tKindle\n"
    "I\t02:11:22:33:44:58\t5\t-62\t341\t192.0.2.4\tiPad Pro\n"
    "J 0 6 6 0 6\n.\n",(unsigned long long)time(NULL),(unsigned long long)time(NULL));
  assert(parse_snapshot(fixture,&data)&&data.live.has&&data.live.down==86400&&data.live.scheduled==1);
  assert(data.extras.has&&data.extras.otg==1&&data.extras.nfc==0&&data.extras.guest_on==1&&data.extras.batt_rem_mins==45&&data.extras.speed_x10==1245);
  page=MENU;dialog=dirty=0;settings_menu=TAILSCALE_MENU_PAGES;settings_zh=1;settings_revision=10;settings_brightness=128;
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
  /* Every tab is reachable with one tap in both locales; the full-width
   * strip starts below the last card, including the stock UI target. */
  for(int zh=0;zh<=1;zh++) {
    settings_zh=zh;
    for(int i=OB_COUNT-1;i>=0;i--) {
      press_id(b,ob_tabs[i]);assert(orbit_tab==i&&!orbit_sheet&&!quitting);
      render(b);assert(html_used<sizeof(html)-1);
      for(int x=0;x<W;x++) {
        int tab=0;while(tab+1<OB_COUNT&&x>=ob_tab_left(tab+1))tab++;
        char target[48];snprintf(target,sizeof(target),"act:%s",ob_tabs[tab]);
        assert(!strcmp(html_view_click(x,432),target)&&!strcmp(html_view_click(x,479),target));
      }
    }
  }
  render(b);assert(!strcmp(html_view_click(120,431),"act:ob-battery"));
  orbit_sleep();assert(orbit_glance);capture_both(b,dir,"earth-wake");
  assert(!strstr(html,"act:")&&!strstr(html,"MacBook")&&!strstr(html,"中国移动"));
  if(getenv("OPENUI_PREVIEW_MOTION")) {
    int prev=settings_zh;settings_zh=1;render(b);ob_fx.key=0;
    for(int frame=0;frame<32;frame++) {
      char dest[512];snprintf(dest,sizeof(dest),"%s/wake-%02d.ppm",dir,frame);
      copy_pixels(b);ob_fx_paint(b,1+80*frame);dump(b,dest);
    }
    settings_zh=prev;render(b);
  }
  assert(render_changed(b,1));ob_fx.key=0;ob_fx_paint(b,50);assert(!ob_fx_due(100)&&ob_fx_due(150));
  assert(!render_changed(b,0));copy_pixels(b);ob_fx_paint(b,550);assert(memcmp(pixels,b->map,sizeof(pixels)));
  data.live.flags=64;assert(!ob_fx_due(800));data.live.flags=0;screen_awake=0;assert(!ob_fx_due(800));screen_awake=1;
  ob_fx_paint(b,6100);assert(!ob_fx_due(6300));
  copy_pixels(b);ob_drift(b,3.f);assert(memcmp(pixels,b->map,sizeof(pixels)));
  ob_wall_valid[1]=1;copy_pixels(b);ob_drift(b,3.f);assert(!memcmp(pixels,b->map,sizeof(pixels)));ob_wall_valid[1]=0;
  data.battery=19;data.charging=0;assert(ob_reduce_motion());data.battery=83;data.charging=1;
  strcpy(data.extras.profile,"eco");assert(ob_reduce_motion());strcpy(data.extras.profile,"commute");
  data.temperature=431;assert(ob_reduce_motion());data.temperature=320;assert(!ob_reduce_motion());
  tap(80,320);orbit_swipe(-150,5,6);orbit_swipe(0,120,120);assert(orbit_glance&&!orbit_sheet&&!orbit_tab);
  /* Tapping the bottom Wake Glance capsule opens the dashboard. */
  tap(160,448);assert(!orbit_glance);
  orbit_sleep();assert(orbit_glance);orbit_swipe(5,-90,90);assert(!orbit_glance);
  data.live.fallback=76;data.live.extra=12107230;orbit_sleep();capture_both(b,dir,"earth-fallback");
  assert(strstr(html,"Relay lost"));orbit_swipe(0,-90,90);data.live.fallback=-1;
  data.live.budget_gb=100;press_id(b,"ob-usage");assert(orbit_sheet==OB_USAGE);capture_both(b,dir,"earth-usage");press_id(b,"ob-week");assert(data.live.week[6]==2534030705LL);capture_both(b,dir,"earth-week");data.live.budget_gb=0;
  /* Left-swipe inside a subsheet does not flip tabs; right-swipe closes the subsheet. */
  orbit_drag(-100,7);assert(orbit_tab==0&&orbit_sheet==OB_WEEK);
  orbit_drag(100,7);assert(orbit_tab==0&&orbit_sheet==0);
  press_id(b,"ob-battery");assert(orbit_sheet==OB_BATTERY);capture_both(b,dir,"earth-battery");assert(strstr(html,"Good")&&strstr(html,"45m"));
  settings_zh=1;render(b);assert(strstr(html,"良好")&&strstr(html,"高温停充保护"));
  press_id(b,"ob-thermal-prot");assert(!strcmp(test_request,"tool thermal 0\n"));reset_job();
  press_id(b,"ob-topup");assert(!strcmp(test_request,"tool topup 1\n"));reset_job();
  press_id(b,"ob-thermal");assert(data.live.thermal[0]==398);capture_both(b,dir,"earth-thermal");press_id(b,"ob-back");
  press_id(b,"ob-health");assert(orbit_sheet==OB_HEALTH);capture_both(b,dir,"earth-health");press_id(b,"ob-back");
  orbit_drag(-50,1);orbit_drag(-100,80);assert(!orbit_tab);orbit_drag(-80,9);assert(orbit_tab==OB_DIAL);
  capture_both(b,dir,"earth-dial");
  assert(strstr(html,"86.4")&&strstr(html,"12.8")&&strstr(html,"100 MHz")&&!ob_bar_show_rates);
  struct speed_chart saved_chart=data.chart;
  data.chart.down[29]=999000;data.chart.down[30]=364000;data.live.down=159000;data.live.up=14000;
  assert(ob_dial_read(0).peak==364000&&ob_dial_read(0).n==30);
  capture_both(b,dir,"earth-dial-peak");
  struct ob_style loaded;
  assert(ob_unpack_style("HUD1210\n",8,&loaded)&&loaded.palette==2&&loaded.home==OB_DIAL&&!loaded.plain);
  assert(!ob_unpack_style("HUD1210",7,&loaded)&&!ob_unpack_style("HUD1310\n",8,&loaded));
  press_id(b,"ob-desk");assert(ob_is_desk()&&!ob_fx_key());
  capture_both(b,dir,"earth-desk");assert(strstr(html,"45.74")&&!strstr(html,"MacBook"));
  tap(160,200);orbit_swipe(120,2,2);assert(ob_is_desk());
  tap(294,350);assert(ob_desk_flip);capture_both(b,dir,"earth-desk-flip");
  tap(25,49);assert(!ob_is_desk()&&orbit_tab==OB_DIAL);
  press_id(b,"ob-desk");render(b);tap(25,129);assert(!ob_desk_flip);
  data.live.flags=32;capture_both(b,dir,"earth-desk-bytes");assert(strstr(html,"MB/s"));data.live.flags=0;
  data.uplink.state='n';render(b);assert(!strstr(html,"Mbps")&&!strstr(html,"364000"));data.uplink.state='o';
  render(b);tap(294,430);assert(!ob_is_desk()&&orbit_tab==OB_DIAL);
  ob_fx.key=0;assert(render_changed(b,1));ob_fx_paint(b,0);
  data.live.down=6500;data.live.up=98700;assert(render_changed(b,0));ob_fx_paint(b,7000);
  assert(ob_fx_due(7050)&&ob_display_level(0,7000)>ob_display_level(0,7200)&&ob_display_level(0,7200)>ob_display_level(0,7400));
  for(int frame=0;frame<=8;frame++) {
    char dest[512];snprintf(dest,sizeof(dest),"%s/sweep-%d.ppm",dir,frame);
    copy_pixels(b);ob_fx_paint(b,7000+50*frame);dump(b,dest);
  }
  assert(!ob_fx_due(7450));data.live.down=159000;data.live.up=14000;
  data.uplink.state='n';data.live.source='r';render(b);ob_fx_paint(b,8000);assert(!ob_sweep.end);
  data.uplink.state='o';data.live.source='c';
  press_id(b,"ob-tab-control");press_id(b,"ob-look");press_id(b,"ob-style");
  press_id(b,"ob-start-dial");press_id(b,"ob-tone1");assert(ob_style.home==OB_DIAL&&ob_style.palette==1);
  capture_both(b,dir,"earth-style");press_id(b,"ob-desk");capture_both(b,dir,"earth-desk-purple");
  render(b);tap(294,430);assert(orbit_sheet==OB_STYLE);
  press_id(b,"ob-desk");orbit_sleep();assert(!orbit_sheet&&orbit_glance&&orbit_tab==OB_DIAL);
  orbit_swipe(0,-120,120);capture_both(b,dir,"earth-purple");
  press_id(b,"ob-tab-control");press_id(b,"ob-look");press_id(b,"ob-style");
  press_id(b,"ob-start-home");press_id(b,"ob-tone2");press_id(b,"ob-digits");
  press_id(b,"ob-back");assert(orbit_sheet==OB_LOOK);press_id(b,"ob-back");press_id(b,"ob-tab-dial");
  assert(ob_style.home==OB_HOME&&ob_style.plain);capture_both(b,dir,"earth-jade-plain");
  ob_style.plain=0;capture_both(b,dir,"earth-jade");ob_style.palette=0;
  orbit_night=1;capture_both(b,dir,"earth-black");orbit_night=0;
  assert(render_changed(b,1)&&!render_changed(b,0));
  data.chart.down[29]++;assert(!render_changed(b,0));data.chart.down[31]++;assert(render_changed(b,0));
  data.live.flags=32;data.live.down=0;data.live.up=800;data.chart.n=0;
  render(b);assert(strstr(html,"KB/s")&&strstr(html,"100.0")&&ob_dial_read(0).peak==0);
  data.live.flags=0;data.chart=saved_chart;data.live.down=86400;data.live.up=12800;
  data.uplink.state='n';strcpy(data.uplink.ssid,"DoNotShow");
  render(b);assert(!strstr(html,"DoNotShow")&&!strstr(html,"86.4")&&!ob_dial_read(1).n&&ob_dial_read(0).peak<0);
  data.live.source='r';data.uplink.has_signal=1;data.uplink.signal=-58;
  capture_both(b,dir,"earth-dial-relay");assert(strstr(html,"Wi-Fi relay")&&strstr(html,"86.4")&&strstr(html,"-58")&&!strstr(html,"DoNotShow"));
  data.uplink.has_signal=0;data.uplink.state='o';data.live.source='c';
  data.toolbox.sim=0;capture_both(b,dir,"earth-dial-nosim");assert(!ob_dial_read(0).n&&!strstr(html,"86.4")&&!strstr(html,"518598"));data.toolbox.sim=1;
  unsigned long long stamp=data.stamp;data.stamp=0;render(b);
  assert(!ob_dial_read(0).n&&!strstr(html,"86.4")&&!strstr(html,"518598")&&!strstr(html,"2.53"));data.stamp=stamp;
  orbit_night=1;data.live.down=1234567;data.live.up=308;capture_both(b,dir,"earth-dial-night");
  assert(!ob_fx_key()&&strstr(html,"Gbps")&&strstr(html,"308 Kbps"));
  orbit_night=0;data.live.down=86400;data.live.up=12800;
  assert(ob_dial_level(0)==0&&ob_dial_level(800)<ob_dial_level(1600)&&ob_dial_level(3000000)==1);
  press_id(b,"ob-usage");press_id(b,"ob-back");assert(orbit_tab==OB_DIAL&&!orbit_sheet);
  press_id(b,"ob-health");press_id(b,"ob-back");orbit_drag(80,9);assert(orbit_tab==OB_HOME);
  press_id(b,"ob-tab-dial");assert(orbit_tab==OB_DIAL);orbit_drag(-80,9);assert(orbit_tab==OB_RADIO);
  capture_both(b,dir,"earth-network");assert(ob_cell_ok()&&data.toolbox.channel==518598&&data.toolbox.width_mhz==100&&strstr(html,"100 MHz"));
  assert(!strcmp(data.toolbox.mobile_link,"online")&&!strcmp(data.toolbox.sim_status,"ready"));
  struct toolbox_info old_h=data.toolbox;
  data.toolbox.sim=0;strcpy(data.toolbox.service,"absent");strcpy(data.toolbox.mobile_link,"disabled");
  strcpy(data.toolbox.sim_status,"absent");strcpy(data.toolbox.apn_state,"waiting");
  data.uplink.state='n';data.uplink.has_signal=1;data.uplink.signal=-57;data.live.source='r';
  capture_both(b,dir,"earth-nocard");assert(!strstr(html,"518598")&&strstr(html,"SIM not detected")&&ob_data_off());
  press_id(b,"ob-sim-status");capture_both(b,dir,"earth-check");assert(strstr(html,"Off")&&!strstr(html,"中国移动"));
  press_id(b,"ob-back");press_id(b,"ob-speed");press_id_absent(b,"ob-reconnect");press_id(b,"ob-back");
  orbit_sleep();capture_both(b,dir,"earth-wifi-wake");assert(strstr(html,"-57")&&!strstr(html,"-87"));orbit_swipe(0,-100,100);
  data.toolbox=old_h;data.uplink.state='o';data.uplink.has_signal=0;data.live.source='c';press_id(b,"ob-tab-radio");
  /* Quick cellular tools: 5 MB speed test + reconnect. */
  press_id(b,"ob-speed");assert(orbit_sheet==OB_SPEED);capture_both(b,dir,"earth-speed");assert(strstr(html,"124.5"));
  press_id(b,"ob-run-speed");assert(!strcmp(test_request,"tool speedtest\n"));reset_job();
  press_id(b,"ob-reconnect");assert(!strcmp(test_request,"tool reconnect\n"));reset_job();
  press_id(b,"ob-back");
  press_id(b,"ob-sim");capture_both(b,dir,"earth-sim");assert(strstr(html,"Saved for this SIM"));
  strcpy(data.toolbox.service,"limited");assert(!ob_cell_ok()&&ob_cell_bad()&&!ob_matched());
  strcpy(data.toolbox.service,"offline");strcpy(data.toolbox.apn_state,"unmatched");capture_both(b,dir,"earth-unmatched");
  press_id(b,"ob-apn");assert(!strcmp(test_request,"share apn\n")&&ob_code.kind==4);press_id(b,"ob-back");
  strcpy(data.toolbox.service,"online");strcpy(data.toolbox.apn_state,"learned");
  /* Placement A/B: cancel mid-sample, then complete with RSRP tie-breaker & SINR comparison. */
  press_id(b,"ob-compare");press_id(b,"ob-a");assert(measuring==0);
  press_id(b,"ob-cancel");assert(measuring<0);
  press_id(b,"ob-a");orbit_sample();assert(!places[0].n);
  for(int i=0;i<4;i++){data.toolbox.sampled+=10;orbit_sample();orbit_sample();}
  assert(measuring<0&&places[0].n==4);press_id(b,"ob-b");
  for(int i=0;i<4;i++){data.toolbox.sampled+=10;data.toolbox.sinr=19;data.toolbox.rsrp=-102;orbit_sample();}
  render(b);assert(strstr(html,"A 处信号更强"));
  press_id(b,"ob-b");
  for(int i=0;i<4;i++){data.toolbox.sampled+=10;data.toolbox.sinr=10;data.toolbox.rsrp=-94-i;orbit_sample();}
  capture_both(b,dir,"earth-compare");assert(strstr(html,"Better SINR at A"));press_id(b,"ob-back");
  press_id(b,"ob-tab-devices");assert(orbit_tab==OB_CLIENTS);capture_both(b,dir,"earth-clients");
  assert(strstr(html,"154M")&&strstr(html,"+1 more")&&strstr(html,"-47 dBm"));
  data.toolbox.wifi_5g_on=0;press_id_absent(b,"ob-5g");
  press_id(b,"ob-hotspot");assert(orbit_sheet==OB_HOTSPOT);capture_both(b,dir,"earth-hotspot");
  press_id_absent(b,"ob-5g");press_id(b,"ob-2g");assert(!strcmp(test_request,"share 2g\n"));press_id(b,"ob-back");
  data.toolbox.wifi_5g_on=1;
  struct wifi_sta client=data.wsta[0];
  strcpy(data.wsta[0].name,"Laptop with a very very long name <test> & more");
  data.wsta[0].signal=-83;data.wsta[0].up=1534000;
  capture_both(b,dir,"earth-client-long");assert(!strstr(html,"<test>")&&strstr(html,"-83 dBm"));
  orbit_privacy=1;render(b);assert(!strstr(html,"Laptop")&&!strstr(html,"iPhone")&&!strstr(html,"ob-2g")&&!strstr(html,"U60 Pro"));
  orbit_privacy=0;data.wsta[0]=client;
  press_id(b,"ob-wifi-list");assert(page==WIFI_PAGE&&wifi_view==1);press_id(b,"back");press_id(b,"back");assert(page==MENU&&orbit_tab==OB_CLIENTS);
  assert(!ob_decode("Q 22 101\n")&&!ob_decode("Q 21 111\n"));
  char qr[448]="Q 21 ";memset(qr+5,'1',441);qr[446]='\n';qr[447]=0;
  assert(ob_decode(qr));orbit_sheet=OB_SHARE;ob_code.kind=2;ob_code.until=monotonic_ms()+20000;
  render(b);assert(strstr(html,"<!--share-->")&&!strstr(html,"111111111111111111"));
  ob_code_tick(ob_code.until);assert(!orbit_sheet&&!ob_code.n&&!ob_code.bits[0]);
  assert(ob_decode(qr));orbit_sheet=OB_SHARE;orbit_sleep();assert(!orbit_sheet&&!ob_code.n&&orbit_glance);
  orbit_swipe(0,-100,100);orbit_privacy=1;ob_open_code(0);assert(!orbit_sheet);orbit_privacy=0;
  press_id(b,"ob-tab-routes");capture_both(b,dir,"earth-routes");
  assert(data.live.blocked_dns==328&&strstr(html,"328"));
  press_id(b,"ob-shield");assert(!strcmp(test_request,"share shield\n")&&ob_code.kind==6);
  /* The local controls work even if the QR request failed. */
  assert(data.live.shield_rev==7&&!ob_code.n);
  press_id(b,"ob-dns-off");expect_request("tool shield 7 off\n");
  press_id_absent(b,"ob-dns-off");reset_job();
  /* Optional public, synthetic QR for screenshot generation. */
  const char *sample=getenv("OPENUI_DEMO_SHIELD_QR");if(sample)assert(ob_decode(sample));
  capture_both(b,dir,"earth-shield");
  press_id(b,"ob-dns-pause");expect_request("tool shield 7 pause\n");reset_job();
  strcpy(data.live.shield,"paused");data.live.shield_pause=272;
  capture_both(b,dir,"earth-shield-paused");assert(strstr(html,"4:32"));
  press_id_absent(b,"ob-dns-pause");press_id(b,"ob-dns-resume");expect_request("tool shield 7 resume\n");reset_job();
  strcpy(data.live.shield,"off");data.live.shield_pause=0;data.live.shield_rev=0;
  capture_both(b,dir,"earth-shield-off");
  press_id_absent(b,"ob-dns-pause");press_id(b,"ob-dns-on");expect_request("tool shield 0 on\n");reset_job();
  data.live.shield_rev=-1;press_id_absent(b,"ob-dns-on");
  data.live.shield_rev=7;strcpy(data.live.shield,"active");press_id(b,"ob-back");
  orbit_action("ob-dns-off");assert(!pending&&!ob_code.n);
  /* Clash quick mode bar directly on Earth Routes page. */
  press_id(b,"ob-cmode-global");assert(!strcmp(test_request,"cmode 12 global\n"));reset_job();
  press_id(b,"ob-tab-control");capture_both(b,dir,"earth-control");
  press_id(b,"ob-shield");assert(ob_code.kind==6);press_id(b,"ob-back");
  press_id(b,"ob-speed");assert(orbit_sheet==OB_SPEED);press_id(b,"ob-back");
  /* Scene profiles + OTG/NFC/Guest hardware sheet & Guest QR. */
  press_id(b,"ob-scenes");assert(orbit_sheet==OB_SCENES);capture_both(b,dir,"earth-scenes");
  press_id(b,"ob-prof-eco");assert(!strcmp(test_request,"tool profile eco\n"));reset_job();
  press_id(b,"ob-otg");assert(!strcmp(test_request,"tool otg 0\n"));reset_job();
  press_id(b,"ob-nfc");assert(!strcmp(test_request,"tool nfc 1\n"));reset_job();
  press_id(b,"ob-guest");assert(!strcmp(test_request,"tool guest 0\n"));reset_job();
  press_id(b,"ob-guest-qr");assert(!strcmp(test_request,"share guest\n")&&ob_code.kind==5);press_id(b,"ob-back");
  /* Opt-in SMS OTP preview sheet + mark read + wipe on exit. */
  data.live.flags|=128;stub_job="M\t42\t1\t482910\t10086\tYour code is 482910\n.\n";
  press_id(b,"ob-sms");assert(orbit_sheet==OB_SMS_PEEK&&ob_sms_buf.n==1&&!strcmp(ob_sms_buf.rows[0].otp,"482910"));
  capture_both(b,dir,"earth-sms");
  stub_job="OK\n";press_id(b,"ob-sms-rd0");assert(!strcmp(test_request,"sms_read 42\n")&&!ob_sms_buf.rows[0].unread);
  press_id(b,"ob-back");assert(!ob_sms_buf.n&&!ob_sms_buf.rows[0].otp[0]);
  stub_job="M\t42\t1\t482910\t10086\tYour code is 482910\n.\n";press_id(b,"ob-sms");ob_code_tick(ob_sms_buf.until);
  assert(!orbit_sheet&&!ob_sms_buf.n);orbit_privacy=1;press_id(b,"ob-sms");assert(!strcmp(test_request,"share sms\n")&&!ob_sms_buf.n);press_id(b,"ob-back");orbit_privacy=0;
  data.live.flags&=~128;stub_job="OK 1\n";
  press_id(b,"ob-look");capture_both(b,dir,"earth-settings");
  /* Direct brightness adjustment on the device screen. */
  stub_job="BRIGHT 11 204\n";press_id(b,"ob-br2");assert(!strcmp(test_request,"brightness 10 204\n")&&settings_revision==11&&settings_brightness==204&&!ob_save_failed);
  stub_job="ERR changed\n";press_id(b,"ob-units");assert(ob_save_failed&&!data.live.flags);
  stub_job="SAVED 1 64\n";press_id(b,"ob-motion");assert(!strcmp(test_request,"appearance 0 motion\n")&&data.live.flags==64);
  stub_job="SAVED 2 65\n";press_id(b,"ob-night");assert(!ob_save_failed&&orbit_night);
  stub_job="OK 1\n";press_id(b,"ob-hide");press_id(b,"ob-back");
  /* Enter classic menu from Control Center's "All tools ›", then return to Earth home. */
  press_id(b,"ob-menu");assert(orbit_classic);press_id(b,"ob-home");assert(orbit_active()&&!orbit_tab);
  /* Restore Earth wallpaper before PIN lock capture; Wake Glance stays visible under PIN! */
  orbit_night=0;orbit_privacy=0;ob_private_local=0;
  ob_protected=1;orbit_sleep();assert(orbit_glance&&!ob_gate());
  orbit_swipe(0,-90,90);assert(!orbit_glance&&ob_gate());
  /* Swipe down from PIN returns to read-only Wake Glance; swipe up opens PIN again. */
  orbit_swipe(0,90,90);assert(orbit_glance&&!ob_gate());
  tap(160,448);assert(!orbit_glance&&ob_gate());
  capture_both(b,dir,"earth-lock");
  orbit_swipe(-100,0,0);assert(!orbit_tab);press_id_absent(b,"ob-sms");press_id(b,"pin-1");press_id(b,"pin-d");assert(!ob_pin_n);
  stub_job="WAIT 25\n";for(int i=0;i<6;i++)press_id(b,"pin-0");assert(ob_gate()&&!ob_pin_n&&ob_pin_error==2&&!ob_pin[0]&&ob_pin_wait_left(monotonic_ms())>0);
  /* Wait expires, then OPEN unlocks. */
  ob_pin_wait_until=0;ob_pin_flash_until=0;
  stub_job="OPEN\n";for(int i=0;i<6;i++)press_id(b,"pin-3");assert(!ob_gate()&&!ob_pin_n);stub_job="OK 1\n";ob_protected=0;
  data.uplink.state='n';strcpy(data.uplink.ssid,"DoNotShow");orbit_privacy=1;render(b);assert(!strstr(html,"DoNotShow")&&!strstr(html,"86.4")&&!strstr(html,"<!--plot:"));
  data.live.source='r';render(b);assert(strstr(html,"86.4"));orbit_privacy=0;
  dialog=DLG_POWER;orbit_drag(100,2);assert(!orbit_tab);dialog=0;
  char prefs[]="S 7 1 0 0 0 0 0 0 1 1700000000\nj\t1\tc\t0\t0\t0\t96000000000\t-\t-\t00:05\t3\t6\t100\nJ 0 6 6 0 6\n.\n";
  assert(parse_snapshot(prefs,&data));orbit_preferences();assert(orbit_privacy&&orbit_compact&&!orbit_night&&ob_percent()==96);
  orbit_privacy=0;orbit_preferences();assert(!orbit_privacy);
  puts("PASS Earth dashboard, chart cache, relay mismatch, privacy, gestures, A/B, brightness, PIN+glance and classic navigation");
}
