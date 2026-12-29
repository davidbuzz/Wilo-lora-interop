// SPDX-License-Identifier: GPL-3.0-or-later
// Our packets against ExpressLRS's own code (OTA.cpp, FHSS and StubbornReceiver, unchanged). See elrs_official_test.py.
#include <cstdio>
#include <cstdlib>
#include "targets.h"
#include "common.h"
#include "CRSF.h"
#include "OTA.h"
#include "random.h"
#include "FHSS.h"
#include "stubborn_receiver.h"
uint8_t UID[6];
static expresslrs_mod_settings_s mod;
expresslrs_mod_settings_s *ExpressLRS_currAirRate_Modparams=&mod;
elrsLinkStatistics_t CRSF::LinkStatistics;
firmware_options_t firmwareOptions;
void CRSF::updateUplinkPower(uint8_t power){LinkStatistics.uplink_TX_Power=power;}
extern uint8_t FHSSsequence[];
extern "C" {
#include "ours.h"
}
static unsigned failed;
static void check(const char *what,unsigned bad,unsigned of){printf("%-62s %u of %u agree%s\n",what,of-bad,of,bad?"  FAIL":"");failed+=bad!=0;}
int main(){
    srand(10);mod.FHSShopInterval=4;
    const unsigned N=20000;unsigned bad=0;
    for(unsigned n=0;n<500;n++){
        for(auto &u:UID)u=rand();
        uint8_t mine[240];
        uint32_t seed=((uint32_t)UID[2]<<24)|((uint32_t)UID[3]<<16)|((uint32_t)UID[4]<<8)|(UID[5]^OTA_VERSION_ID);
        FHSSrandomiseFHSSsequence(seed);
        ours_order(UID+2,mine);bad+=memcmp(FHSSsequence,mine,240)!=0;
    }
    check("hop order",bad,500);
    for(int wide=0;wide<2;wide++){
        // their transmitter to our receiver
        unsigned crc=0,ch=0;
        for(unsigned n=0;n<N;n++){
            for(auto &u:UID)u=rand();
            OtaUpdateCrcInitFromUid();OtaUpdateSerializers(wide?smWideOr8ch:smHybridOr16ch,8);OtaSwitchModeCurrent=wide?smWideOr8ch:smHybridOr16ch;
            const unsigned ratio=rand()%8;const uint8_t denom=ratio?256>>ratio:1;OtaNonce=rand();
            uint32_t in[16],out[16];for(unsigned k=0;k<16;k++)in[k]=out[k]=CRSF_CHANNEL_VALUE_MIN+rand()%(CRSF_CHANNEL_VALUE_MAX-CRSF_CHANNEL_VALUE_MIN+1);
            CRSF::LinkStatistics.uplink_TX_Power=1+rand()%8;
            WORD_ALIGNED_ATTR OTA_Packet_s p={};OtaPackChannelData(&p,in,rand()&1,denom);OtaGeneratePacketCrc(&p);
            uint16_t got[16];for(unsigned k=0;k<16;k++)got[k]=out[k];
            if(!ours_receive(UID+2,(uint8_t*)&p,OtaNonce,wide,ratio,got))crc++;
            OtaUnpackChannelData(&p,out,denom);
            for(unsigned k=0;k<16;k++)if(got[k]!=out[k]){ch++;break;}
        }
        check(wide?"their stick packets, our checksum, Wide":"their stick packets, our checksum, Hybrid",crc,N);
        check(wide?"their stick packets, our 16 channels, Wide":"their stick packets, our 16 channels, Hybrid",ch,N);
    }
    // our transmitter to their receiver
    unsigned crc=0,ch=0,sync=0,syncs=0,sent=0;
    for(unsigned n=0;n<N;n++){
        for(auto &u:UID)u=rand();
        OtaUpdateCrcInitFromUid();OtaUpdateSerializers(smWideOr8ch,8);OtaSwitchModeCurrent=smWideOr8ch;
        uint32_t count=n%3?rand():(rand()%1000*80u*4u+1u);uint16_t stick[4];for(auto &s:stick)s=rand()%1024;
        bool armed=rand()&1;WORD_ALIGNED_ATTR OTA_Packet_s p={};OtaNonce=count;
        if(!ours_send(UID+2,count,stick,armed,(uint8_t*)&p))continue;
        sent++;crc+=!OtaValidatePacketCrc(&p);
        if(p.std.type==PACKET_TYPE_SYNC){
            syncs++;const OTA_Sync_s &s=p.std.sync;
            sync+=s.fhssIndex!=count/4%240 || s.nonce!=(uint8_t)count || s.switchEncMode!=smWideOr8ch || s.newTlmRatio!=TLM_RATIO_1_16-TLM_RATIO_NO_TLM || s.rateIndex!=7 || s.UID3!=UID[3] || s.UID4!=UID[4] || s.UID5!=UID[5];
        }else{
            uint32_t out[16]={};OtaUnpackChannelData(&p,out,16);bool wrong=p.std.type!=PACKET_TYPE_RCDATA || out[4]!=(armed?CRSF_CHANNEL_VALUE_2000:CRSF_CHANNEL_VALUE_1000);
            for(unsigned k=0;k<4;k++)wrong|=out[k]!=UINT10_to_CRSF(stick[k]);
            ch+=wrong;
        }
    }
    check("our packets, their checksum",crc,sent);check("our stick packets, their channels",ch,sent-syncs);check("our SYNC packets, their fields",sync,syncs);
    // the answer
    bad=0;
    for(unsigned n=0;n<N;n++){
        for(auto &u:UID)u=rand();
        OtaUpdateCrcInitFromUid();
        OTA_LinkStats_s s={};s.uplink_RSSI_1=s.uplink_RSSI_2=rand();s.lq=rand()%101;s.SNR=rand();s.modelMatch=rand();s.mspConfirm=rand();
        WORD_ALIGNED_ATTR OTA_Packet_s p={};p.std.type=PACKET_TYPE_TLM;p.std.tlm_dl.type=ELRS_TELEMETRY_TYPE_LINK;p.std.tlm_dl.ul_link_stats.stats=s;OtaGeneratePacketCrc(&p);
        uint8_t mine[8];ours_answer(UID+2,s.uplink_RSSI_1,s.lq,s.SNR,s.modelMatch,s.mspConfirm,mine);bad+=memcmp(mine,&p,8)!=0;
    }
    check("our answer, byte for byte",bad,N);
    // confirmation of data from the radio
    StubbornReceiver r;uint8_t buffer[65],data[5]={};r.setMaxPackageIndex(ELRS_MSP_MAX_PACKAGES);r.SetDataToReceive(buffer,sizeof buffer);ours_msp_start();
    bad=0;unsigned at=1,wrong=0,wholes=0;
    for(unsigned n=0;n<N;n++){
        unsigned index=rand()%4?at:rand()%16;at=index==0?1:rand()%6?index%14+1:0;
        for(auto &d:data)d=rand();
        r.ReceiveData(index,data,5);const bool whole=r.HasFinishedData();if(whole)r.Unlock();
        bool complete;uint8_t mine[15];bad+=r.GetCurrentConfirm()!=ours_msp(index,data,&complete,mine);
        wrong+=whole!=complete || (whole && memcmp(mine,buffer,10));wholes+=whole; /* two pieces at least */
    }
    check("confirmation of the radio's data",bad,N);check("the radio's data, first 10 bytes",wrong,wholes);
    puts(failed?"FAILED":"all agree");return failed!=0;
}
