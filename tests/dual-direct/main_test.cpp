#include "Arduino.h"
#include "main.h"
#include "dual_direct_policy.h"
#include <iostream>
namespace WebServerProvider{void setupWebServer(){httpCalls++;}}
namespace Mdns{void startMDNS(){mdnsCalls++;}}
namespace Manager{void scheduleApplyConfig(){} void scheduleReboot(uint32_t){} void cancelScheduledReboot(){} void processEvents(){managerCalls++;}}
namespace UdpReceiver{void handleDDP(WiFiUDP& u){assert(u.bound);receivedCalls++;} void handleRealTime(WiFiUDP&u){assert(u.bound);receivedCalls++;} void handleRAW(WiFiUDP&u){assert(u.bound);receivedCalls++;}}
namespace Config{bool loadConfig(){return true;} unsigned int getSeriaPortSpeed(){return 1500000;} bool getWifiCredentials(const char*&s,const char*&p){s="test";p="test";return creds;}}
namespace SerialPort{void init(unsigned int){} uint32_t getFreeSerialPortStack(){return 0;}}
namespace Leds{void applyLedConfig(){}}
namespace WifiRecovery{void registerEventHandler(){stockRecoveryCalls++;}void processWiFiRecovery(){stockRecoveryCalls++;}}
void setup(); void loop();
int main(int argc,char**argv) {
 assert(argc==2);std::string scenario=argv[1];
 DualDirect::Retry t;assert(t.due(UINT32_MAX-10,20));assert(!t.due(5,20));assert(t.due(10,20));t.reset();assert(t.due(10,20));
 const IPAddress direct(10,254,254,2);
 assert(DualDirect::overlaps(0x0afeff02u,0xfffffffcu,0x0afeff80u,0xffffff00u));
 assert(!DualDirect::overlaps(0x0afeff02u,0xfffffffcu,0xc0a81401u,0xffffff00u));
 assert(DualDirect::overlaps(0x0afeff02u,0xfffffffcu,0xc0a81401u,0));
 assert(DualDirect::overlaps(0x0afeff02u,0xfffffffcu,0xc0a81401u,0xff00ff00u));
 if(scenario=="stock") {
  setup();loop();assert(ETH.starts==1&&ETH.configs==0&&beginCalls==0&&binds.size()==3&&httpCalls==1&&mdnsCalls==1);for(auto&b:binds)assert(b.first==IPAddress());
 } else if(scenario=="dual") {
  setup();loop();assert(ETH.configs==1&&ETH.priority==10&&beginCalls==1&&binds.size()==3&&httpCalls==1&&mdnsCalls==1);for(auto&b:binds)assert(b.first==direct);
  wifiUp=true;loop();const int n=receivedCalls;ethLink=false;loop();assert(udpStops==3&&receivedCalls==n&&beginCalls==1&&reconnectCalls==0);
  ethLink=true;loop();assert(binds.size()==6&&receivedCalls==n+3&&beginCalls==1);
  wifiUp=false;clock_ms=14999;loop();assert(reconnectCalls==0);clock_ms=15000;loop();assert(reconnectCalls==1&&ETH.configs==1&&ETH.starts==1);clock_ms=15001;loop();assert(reconnectCalls==1&&managerCalls>0&&stockRecoveryCalls==0&&apCalls==0);
 } else if(scenario=="late") {
  ethInitOK=false;setup();assert(beginCalls==1&&binds.empty());wifiUp=true;loop();assert(mdnsCalls==1);
  ethInitOK=true;configFails=1;clock_ms=10000;loop();assert(ETH.configs==1&&binds.empty());assert(!ETH.started()&&ETH.ends==1);clock_ms=19999;loop();assert(ETH.configs==1);clock_ms=20000;bindFails=1;loop();assert(ETH.configs==2&&binds.size()==3&&WiFi.STA.dns[0]==IPAddress(1,1,1,1)&&receivedCalls==0&&udpStops==3);clock_ms=21000;loop();assert(binds.size()==6&&receivedCalls==3&&beginCalls==1); ETH.gw=IPAddress(1,2,3,4);loop();assert(!ETH.started()&&ETH.ends==2&&udpStops==6);
 } else if(scenario=="no-creds") {
  creds=false;setup();loop();assert(binds.size()==3&&beginCalls==0&&apCalls==0&&httpCalls==1);
 } else if(scenario=="overlap") {
  setup();loop();assert(binds.size()==3);
  wifiUp=true;WiFi.ip=IPAddress(10,254,254,8);loop();
  assert(!ETH.started()&&udpStops==3&&binds.size()==3);
  clock_ms=10000;loop();assert(!ETH.started()&&ETH.starts==1);
  WiFi.ip=IPAddress(192,168,20,10);loop();
  assert(ETH.started()&&binds.size()==6&&binds.back().first==direct);
 } else if(scenario=="teardown-failed" || scenario=="teardown-partial") {
  setup();loop();assert(binds.size()==3&&receivedCalls==3);
  teardownMode=scenario=="teardown-failed"?1:2;
  wifiUp=true;WiFi.ip=IPAddress(10,254,254,8);loop();
  assert(udpStops==3&&stopsBeforeEnd==3&&ETH.ends==1&&receivedCalls==3&&ETH.netif()!=nullptr);
  assert(ETH.started()==(teardownMode==1));
  clock_ms=10000;loop();assert(ETH.ends==1&&binds.size()==3);
  WiFi.ip=IPAddress(192,168,20,10);clock_ms=20000;loop();
  assert(ETH.ends==1&&ETH.starts==1&&binds.size()==3&&receivedCalls==3);
 } else assert(false);
 std::cout<<scenario<<" passed\n";
}
