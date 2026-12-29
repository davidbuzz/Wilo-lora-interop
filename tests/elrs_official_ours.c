/* SPDX-License-Identifier: GPL-3.0-or-later
 * This project's packet code for elrs_official_test.cpp. */
#include "elrs_codec.h"
#include "elrs_link.h"
#include "elrs_send.h"
#include "elrs_out.h"
void ours_order(const uint8_t *uid,uint8_t *order){elrs_order(uid,order);}
/* got: the 16 channels before the packet, then after it */
bool ours_receive(const uint8_t *uid,const uint8_t *p,uint32_t count,bool wide,unsigned ratio,uint16_t *got){
    elrs_rc_t r;elrs_rc_start(&r);memcpy(r.channel,got,sizeof(r.channel));
    (void)elrs_rc_packet(&r,p,count,wide,ratio,1);memcpy(got,r.channel,sizeof(r.channel));
    return elrs_checksum(p,8,(uint16_t)(uid[2]<<8|uid[3])^ELRS_VERSION,wide?count%ELRS_PER_HOP+1u:0u);
}
bool ours_send(const uint8_t *uid,uint32_t count,const uint16_t *stick,bool armed,uint8_t *p){
    elrs_send_t s;elrs_send_start(&s,uid,4);memcpy(s.stick,stick,sizeof(s.stick));s.armed=armed;return elrs_send_packet(&s,count,p);
}
void ours_answer(const uint8_t *uid,unsigned rssi,unsigned quality,int snr,bool match,bool confirm,uint8_t *p){
    const elrs_stats_t s={rssi,quality,snr,match,confirm};elrs_reply_packet(uid,&s,p);
}
static elrs_msp_t msp;
void ours_msp_start(void){elrs_msp_start(&msp);}
/* complete: all has arrived; data: its first 15 bytes */
bool ours_msp(unsigned index,const uint8_t *piece,bool *complete,uint8_t *data){
    uint8_t p[8]={1,index};memcpy(p+2,piece,5);*complete=elrs_msp_packet(&msp,p);memcpy(data,msp.data,15);return msp.confirm;
}
