#pragma once
/* Human terminal. Raw mode sends the typed bytes as one plain LoRa frame, which
 * an SX1280 can receive. Framed mode is LORA32's own addressed protocol. */
static void terminal_status(void){
    char out[320];unsigned khz=frequency_mhz*1000u+LORA_CARRIER_OFFSET/1000u;
    snprintf(out,sizeof(out),"CHAT mode=%s carrier=%u.%03u MHz sf=7 bw=%" PRIu32 ".%" PRIu32 " kHz cr=4/5 preamble=%u sync=0x%02x iq=%s crc=on repeats=%u gain=%u backoff=%u node=%u receiving=%u\n",
             lora_raw?"raw":"framed",khz/1000,khz%1000,lora_phy.bw->bw/1000,lora_phy.bw->bw%1000/100,LORA_PREAMBLE,lora_phy.sync,
             lora_phy.invert?"inverted":"standard",lora_repeats,gain_code,tx_backoff,modem_node,modem_ring_running());reply(out);
}
static void terminal_help(void){
    reply("Type CHAT to start. In CHAT, type a message and press Enter to send it.\n"
          "  /raw            plain LoRa frames, 2..255 bytes, for SX1280 and ESP32 (default)\n"
          "  /framed         LORA32 frames with sender ID, up to 256 bytes\n"
          "  /bw 812|1625|1250   bandwidth in kHz. 812 and 1625 are SX1280 settings\n"
          "  /chan 1..13     carrier = 2409.5 + 5*chan MHz\n"
          "  /sync 12        sync word in hex\n"
          "  /iq 0|1         1 = inverted IQ\n"
          "  /repeat 1..8    copies of each frame\n"
          "  /gain 0..82    receive gain index\n"
          "  /backoff 0..80  reduce transmit power, quarter-dB steps\n"
          "  /node 1..254  /status  /send <text>  /exit   (// sends a leading /)\n");
}
static void terminal_text(char *out,unsigned used,const uint8_t *text,unsigned length);
static void terminal_emit_raw(const uint8_t *text,unsigned length,const lora7_header_t *h,const lora_rx_info_t *info){
    char out[MODEM_TEXT_MAX*4+120];
    if(h->crc)boot_listen_heard();
    float p=info->quality/1000.0f;if(p>0.999f)p=0.999f;
    if(p<0.001f)p=0.001f;
    int snr=(int)lrintf(100.0f*log10f(p/(1.0f-p)));
    unsigned used=snprintf(out,sizeof(out),"RX bytes=%u cr=4/%u crc=%s snr=%s%d.%d dB cfo=%d Hz ",length,4u+h->cr,h->crc?"ok":"none",
        snr<0?"-":"",abs(snr)/10,abs(snr)%10,(int)info->cfo);
    terminal_text(out,used,text,length);
}
static void terminal_emit(unsigned source,const uint8_t *text,unsigned length){
    char out[MODEM_TEXT_MAX*4+40];
    unsigned used=snprintf(out,sizeof(out),"RX %u bytes=%u ",source,length);
    terminal_text(out,used,text,length);
}
static void terminal_text(char *out,unsigned used,const uint8_t *text,unsigned length){
    const char hex[]="0123456789abcdef";
    for(unsigned j=0;j<length;j++){
        unsigned ch=text[j];
        if(ch=='\\'){out[used++]='\\';out[used++]='\\';}
        else if(ch=='\n' || ch=='\r' || ch=='\t'){
            out[used++]='\\';out[used++]=ch=='\n'?'n':ch=='\r'?'r':'t';
        }else if(ch<32 || ch==127){
            out[used++]='\\';out[used++]='x';out[used++]=hex[ch>>4];out[used++]=hex[ch&15];
        }else out[used++]=(char)ch;
    }
    out[used++]='\n';out[used]=0;reply(out);
}
static bool terminal_enter(unsigned node){
    if(!modem_ready){reply("ERR modem_init\n");return false;}
    if(!modem_idle())return false;
    if(!node){
        uint8_t mac[6];
        if(esp_read_mac(mac,ESP_MAC_WIFI_STA)!=ESP_OK){reply("ERR chat_identity\n");return false;}
        node=1+esp_rom_crc32_le(0,mac,sizeof(mac))%254;
    }
    rx_ready=false;gain_mode=GAIN_MANUAL;prepare_rx();
    modem_node=node;modem_peer=255;modem_mix=1;modem_conjugate=1;
    modem_lora=true;lora_reliable=true;lora_ack_drop=0;
    lora_assembly.valid=lora_last.valid=lora_ack.valid=lora_ack_last.valid=lora_wait.active=false;
    terminal_active=true;burst_serial_text_mode(true);
    if(!modem_listen()){
        terminal_active=false;burst_serial_text_mode(false);reply("ERR chat_start\n");return false;
    }
    terminal_status();reply("Ready. Enter sends a broadcast; /help shows commands.\n");return true;
}
static bool terminal_command(char *line){
    unsigned node;char extra;uint64_t nonce;
    /* A fresh GUI/API SYNC switches back to machine replies without changing
     * RF settings. Its existing MODEMOFF/config/MODEMON startup then owns RX. */
    if(terminal_active && sscanf(line,"SYNC %" SCNu64 " %c",&nonce,&extra)==1){
        terminal_active=false;burst_serial_text_mode(false);return false;
    }
    if(!terminal_active){
        if(!strncmp(line,"CHAT",4)){
            static bool started;
            if(!started){started=true;lora_raw=true;frequency_mhz=2437;gain_code=65;}
        }
        if(!strcmp(line,"CHAT")){terminal_enter(0);return true;}
        if(sscanf(line,"CHAT %u %c",&node,&extra)==1 && node>=1 && node<=254){terminal_enter(node);return true;}
        if(!strncmp(line,"CHAT",4)){terminal_help();return true;}
        return false;
    }
    if(!strcmp(line,"/help")){terminal_help();return true;}
    if(!strcmp(line,"/status")){terminal_status();modem_stats();char out[300];modem_health_read(out,sizeof(out));reply(out);return true;}
    if(!strcmp(line,"/exit")){
        terminal_active=false;burst_serial_text_mode(false);
        if(modem_idle()){modem_poll();reply("OK chat_exit\n");}return true;
    }
    if(sscanf(line,"/node %u %c",&node,&extra)==1 && node>=1 && node<=254){terminal_enter(node);return true;}
    unsigned value;
    if(!strcmp(line,"/raw") || !strcmp(line,"/framed")){lora_raw=line[1]=='r';terminal_status();return true;}
    unsigned khz=lora_phy.bw->bw/1000,channel=(frequency_mhz-2407)/5,sync=lora_phy.sync,invert=lora_phy.invert,repeats=lora_repeats;
    unsigned gain=gain_code,backoff=tx_backoff;
    bool setting=true;
    if(sscanf(line,"/bw %u %c",&value,&extra)==1)khz=value;
    else if(sscanf(line,"/chan %u %c",&value,&extra)==1)channel=value;
    else if(sscanf(line,"/sync %x %c",&value,&extra)==1)sync=value;
    else if(sscanf(line,"/iq %u %c",&value,&extra)==1)invert=value;
    else if(sscanf(line,"/repeat %u %c",&value,&extra)==1)repeats=value;
    else if(sscanf(line,"/gain %u %c",&value,&extra)==1 && value<=82)gain=value;
    else if(sscanf(line,"/backoff %u %c",&value,&extra)==1 && value<=80)backoff=value;
    else setting=false;
    if(setting){
        if(!modem_idle())return true;
        gain_code=gain;tx_backoff=backoff;
        if(!lora_settings(khz,channel,sync,invert,repeats))reply("ERR value out of range, see /help\n");
        if(!modem_listen())reply("ERR modem_resume\n");
        terminal_status();return true;
    }
    bool explicit_send=!strncmp(line,"/send ",6);
    if(line[0]=='/' && line[1]!='/' && !explicit_send){reply("ERR chat_command_use_/help\n");return true;}
    const char *text=explicit_send?line+6:line[0]=='/'?line+1:line;unsigned length=strlen(text);
    if(!length || length>MODEM_TEXT_MAX){reply("ERR chat_text_1_to_256_bytes\n");return true;}
    if(lora_raw){
        if(length<2 || length>255){reply("ERR raw frames carry 2 to 255 bytes\n");return true;}
        if(!modem_idle())return true;
        if(modem_lora_transmit((const uint8_t *)text,length,1,false)){
            char out[60];snprintf(out,sizeof(out),"TX bytes=%u\n",length);reply(out);
        }else reply("ERR transmit_failed\n");
    }else (void)modem_send_lora((const uint8_t *)text,length,255);
    if(!modem_ring_running() && !modem_listen())reply("ERR modem_resume\n");
    return true;
}
