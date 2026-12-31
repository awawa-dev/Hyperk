#pragma once
#include <stdint.h>
#include <cassert>
#include <string>
#include <vector>
#include <array>
#include <map>
using String=std::string;
struct IPAddress { std::array<uint8_t,4> n{}; IPAddress(int a=0,int b=0,int c=0,int d=0):n{uint8_t(a),uint8_t(b),uint8_t(c),uint8_t(d)}{} bool operator==(const IPAddress&q)const{return n==q.n;} bool operator!=(const IPAddress&q)const{return n!=q.n;} uint8_t operator[](size_t i)const{return n[i];} String toString()const{return "";} };
inline uint32_t clock_ms=0; inline uint32_t millis(){return clock_ms;} inline void delay(unsigned ms){clock_ms+=ms;}
constexpr int WIFI_AP=1,WIFI_STA=2,WL_CONNECTED=3;
inline bool creds=true,wifiUp=false,ethLink=true; inline int modeCalls=0,beginCalls=0,reconnectCalls=0,mdnsCalls=0,httpCalls=0,managerCalls=0,stockRecoveryCalls=0,apCalls=0;
inline bool ethInitOK=true;inline int configFails=0;
inline int udpStops=0, teardownMode=0, stopsBeforeEnd=-1;
struct MockSTA { std::array<IPAddress,3> dns{IPAddress(1,1,1,1),IPAddress(8,8,8,8),IPAddress()}; IPAddress dnsIP(int n){return dns[n];} bool dnsIP(int n,IPAddress ip){dns[n]=ip;return true;} };
struct MockWiFi { MockSTA STA; IPAddress ip{192,168,20,10}; IPAddress mask{255,255,255,0}; int status(){return wifiUp?WL_CONNECTED:0;} void mode(int m){modeCalls++; if(m==WIFI_AP)apCalls++;} void softAP(const char*){} IPAddress softAPIP(){return {};} int softAPgetStationNum(){return 0;} bool setAutoReconnect(bool){return true;} void begin(const char*,const char*){beginCalls++;} bool reconnect(){reconnectCalls++; return true;} IPAddress localIP(){return ip;} IPAddress subnetMask(){return mask;} };
inline MockWiFi WiFi;
struct MockETH{ IPAddress ip,mask,gw;bool active=false, netifPresent=false;int starts=0,ends=0,configs=0,priority=50; bool begin(){starts++;if(!ethInitOK)return false;active=true;netifPresent=true;ip=IPAddress(192,168,20,11);gw=IPAddress(192,168,20,1);return true;} void end(){ends++;stopsBeforeEnd=udpStops;if(teardownMode==1)return;active=false;if(teardownMode==2)return;netifPresent=false;ip=mask=gw=IPAddress();}bool started(){return active;}void* netif(){return netifPresent?this:nullptr;} bool linkUp(){return ethLink;} IPAddress localIP(){return ip;} IPAddress subnetMask(){return mask;} IPAddress gatewayIP(){return gw;} int getRoutePrio(){return priority;} bool config(IPAddress x, IPAddress g,IPAddress m){configs++;assert(g==IPAddress());assert(m==IPAddress(255,255,255,252));if(configFails){configFails--;return false;} ip=x;gw=g;mask=m;WiFi.STA.dns={};return true;} int setRoutePrio(int p){priority=p;return p;} };
inline MockETH ETH;
struct MockFS{ bool begin(bool=false){return true;} void format(){} };inline MockFS LittleFS;
inline int Update=0;
enum class DNSReplyCode { NoError };
struct DNSServer{void setErrorReplyCode(DNSReplyCode){} void start(uint16_t,const char*,IPAddress){} void processNextRequest(){} };
inline std::vector<std::pair<IPAddress,int>> binds;inline int receivedCalls=0;inline int bindFails=0;
struct WiFiUDP{bool bound=false; bool begin(IPAddress ip,int port){binds.push_back({ip,port});if(bindFails){bindFails--;return false;}bound=true;return true;} bool begin(int port){return begin(IPAddress(),port);}void stop(){udpStops++;bound=false;}};
