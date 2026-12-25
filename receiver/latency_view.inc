// SPDX-License-Identifier: MIT
#include "latency.h"
static void latency_view(void) {
  static const char *const labels[] = {"MS", "LAST", "MEDIAN", "P95", "P99", "MAX",
                                       "SAMPLES", "BLE EST", "MEDIAN", "ERROR"};
  unsigned remaining = lat_remaining();
  for (int row = 0; row < 10; row++) stats_label(row, labels[row]);
  char action[14] = "START 60S";
  if (remaining) snprintk(action,sizeof(action),"STOP %dS",(int)remaining);
  stats_text(6,PANEL_W-12,TALL ? 112 : 220,action,remaining ? AMBER : MINT);
  for (int i = 0; i < 2; i++) {
    int end = PANEL_W - 12 - (1-i)*(TALL ? 81 : 150), width = TALL ? 76 : 142;
    struct lat_summary a,b;
    uint16_t error;
    lat_read(i,&a,&error);
    lat_read(LAT_LEFT+i,&b,&error);
    stats_text(0,end,width,i ? "USB" : "RX",MINT);
    stats_text(7,end,width,i ? "RIGHT" : "LEFT",AMBER);
    if (!i) stats_number(6,TALL ? 143 : 210,TALL ? 40 : 80,a.count,DIM);
    uint16_t v[] = {a.last,a.median,a.p95,a.p99,a.worst,b.median,error};
    for (int j=0; j<7; j++) {
      char buf[12] = "-";
      if (j < 5 ? a.count : b.count)
        snprintk(buf,sizeof(buf),"%d.%d",v[j]/10,v[j]%10);
      stats_text(j<5 ? j+1 : j+3,end,width,buf,j==6 ? AMBER : INK);
    }
  }
}
