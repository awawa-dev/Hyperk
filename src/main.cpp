/* main.cpp
*
*  MIT License
*
*  Copyright (c) 2026 awawa-dev
*
*  Project homesite: https://github.com/awawa-dev/Hyperk
*
*  Permission is hereby granted, free of charge, to any person obtaining a copy
*  of this software and associated documentation files (the "Software"), to deal
*  in the Software without restriction, including without limitation the rights
*  to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
*  copies of the Software, and to permit persons to whom the Software is
*  furnished to do so, subject to the following conditions:
*
*  The above copyright notice and this permission notice shall be included in all
*  copies or substantial portions of the Software.

*  THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
*  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
*  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
*  AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
*  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
*  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
*  SOFTWARE.
*/

#include <Arduino.h>

#if defined(ARDUINO_ARCH_ESP8266)
    #include <ESP8266WiFi.h>
    #include <ESP8266mDNS.h>
    #include <Updater.h>
#elif defined(ARDUINO_ARCH_ESP32)
    #include <WiFi.h>
    #include <ESPmDNS.h>
    #ifdef WEBSERVER_USE_ETHERNET
        #include <ETH.h>
    #endif
    #include <Update.h>
    #include <atomic>
#elif defined(ARDUINO_ARCH_RP2040) || defined(ARDUINO_ARCH_RP2350)
    #include <WiFi.h>
    #include <LEAmDNS.h>
    #include <Updater.h>
#endif

#ifdef USE_ASYNC_WEBSERWER
    #include <ESPAsyncWebServer.h>
#elif defined(USE_SYNC_WEBSERWER)
    #include <WebServer.h>
#else
    #include <esp_http_server.h>
#endif

#include <LittleFS.h>
#include <WiFiUdp.h>
#include <DNSServer.h>
#include "main.h"
#include "web_resources_OSS.h"

#if defined(HYPERK_DUAL_DIRECT)
    #if !defined(ARDUINO_ARCH_ESP32) || !defined(WEBSERVER_USE_ETHERNET) || !defined(GLEDOPTO_GL_C_616WL)
        #error "Dual direct profile is validated only for esp32-GLEDOPTO_GL_C_616WL"
    #endif
    #include "dual_direct_policy.h"
#endif

namespace {
    DNSServer dnsServer;
    WiFiUDP udpDDP, udpRealTime, udpRAW;

    bool inAPMode = false;
    bool hasEthernet = false;
    bool scheduledApRestart = false;

#if defined(HYPERK_DUAL_DIRECT)
    // A dedicated /30 peer subnet. Never attach this port to a LAN with
    // overlapping addressing. The peer is .1 and the controller is .2.
    #ifndef HYPERK_DIRECT_A
        #define HYPERK_DIRECT_A 10
    #endif
    #ifndef HYPERK_DIRECT_B
        #define HYPERK_DIRECT_B 254
    #endif
    #ifndef HYPERK_DIRECT_C
        #define HYPERK_DIRECT_C 254
    #endif
    static_assert(HYPERK_DIRECT_A == 10 || HYPERK_DIRECT_A == 172 || HYPERK_DIRECT_A == 192,
                  "Use a private IPv4 prefix");
    static_assert((HYPERK_DIRECT_A == 10 || (HYPERK_DIRECT_A == 172 && HYPERK_DIRECT_B >= 16 && HYPERK_DIRECT_B <= 31) ||
                   (HYPERK_DIRECT_A == 192 && HYPERK_DIRECT_B == 168)) &&
                  HYPERK_DIRECT_B >= 0 && HYPERK_DIRECT_B <= 255 && HYPERK_DIRECT_C >= 0 && HYPERK_DIRECT_C <= 255,
                  "Direct prefix must be RFC1918 and octets valid");
    const IPAddress directIP(HYPERK_DIRECT_A, HYPERK_DIRECT_B, HYPERK_DIRECT_C, 2);
    const IPAddress directMask(255, 255, 255, 252);
    const IPAddress noAddress(0, 0, 0, 0);
    bool ethStarted = false, ethConfigured = false, staConfigured = false;
    bool streamBound = false, ethTeardownFailed = false;
    bool mdnsStarted = false;
    DualDirect::Retry ethStartRetry, staRetry, udpRetry;

    uint32_t ipv4(const IPAddress& ip) {
        return (uint32_t(ip[0]) << 24) | (uint32_t(ip[1]) << 16) |
               (uint32_t(ip[2]) << 8) | uint32_t(ip[3]);
    }

    void stopDirectStream() {
        if (streamBound) {
            udpDDP.stop();
            udpRealTime.stop();
            udpRAW.stop();
        }
        streamBound = false;
        udpRetry.reset();
    }

    void stopDirectEthernet() {
        // Stop accepting stream data before entering the framework teardown.
        stopDirectStream();
        hasEthernet = false;
        ethConfigured = false;
        ETH.end();
        ethStarted = ETH.started();
        // ETH.end() returns void and may return early. Do not repeatedly
        // restart or tear down a partially stopped interface.
        ethTeardownFailed = ethStarted || ETH.netif() != nullptr;
        if (ethTeardownFailed) {
            Log::SERIAL_LOG("Direct Ethernet teardown incomplete; stream disabled until restart");
        }
    }

    void maintainDirectNetwork() {
        const uint32_t now = millis();
        const IPAddress wifiIP = WiFi.localIP();
        const bool wifiReady = staConfigured && WiFi.status() == WL_CONNECTED && wifiIP != noAddress;
        const bool overlap = wifiReady && DualDirect::overlaps(ipv4(directIP), ipv4(directMask),
                                  ipv4(wifiIP), ipv4(WiFi.subnetMask()));
        // Preserve Wi-Fi management if a DHCP address or mask overlaps.
        if (overlap && ethConfigured) {
            stopDirectEthernet();
        }
        if (ethConfigured && (ETH.localIP() != directIP ||
                              ETH.subnetMask() != directMask ||
                              ETH.gatewayIP() != noAddress ||
                              ETH.getRoutePrio() != 10)) {
            // A changed address/default gateway is not the direct link.
            stopDirectEthernet();
        }
        if (!overlap && !ethTeardownFailed && !ethConfigured && ethStartRetry.due(now, 10000)) {
            // No DHCP server belongs on the dedicated cable. Arduino
            // ETH.begin starts the driver; configure immediately, and
            // stop it on any failed static/route readback.
            if (ethStarted) {
                stopDirectEthernet();
            }
            if (!ethStarted && !ethTeardownFailed) {
                ethStarted = ETH.begin();
                if (ethStarted) {
                    ETH.setRoutePrio(10);
                    const bool wifiAlreadyConnected = WiFi.status() == WL_CONNECTED;
                    const IPAddress wifiDNS1 = wifiAlreadyConnected ? WiFi.STA.dnsIP(0) : noAddress;
                    const IPAddress wifiDNS2 = wifiAlreadyConnected ? WiFi.STA.dnsIP(1) : noAddress;
                    const IPAddress wifiDNS3 = wifiAlreadyConnected ? WiFi.STA.dnsIP(2) : noAddress;
                    ethConfigured = ETH.config(directIP, noAddress, directMask) &&
                                    ETH.localIP() == directIP &&
                                    ETH.subnetMask() == directMask &&
                                    ETH.gatewayIP() == noAddress &&
                                    ETH.getRoutePrio() == 10;
                    // ESP/lwIP may use a common DNS list. Preserve Wi-Fi's
                    // DHCP results when late ETH setup clears that list.
                    if (wifiAlreadyConnected) {
                        WiFi.STA.dnsIP(0, wifiDNS1);
                        WiFi.STA.dnsIP(1, wifiDNS2);
                        WiFi.STA.dnsIP(2, wifiDNS3);
                    }
                    if (ethConfigured) {
                        Log::SERIAL_LOG("Direct Ethernet static IP: ", directIP.toString());
                    } else {
                        stopDirectEthernet();
                    }
                } else if (ETH.started() || ETH.netif() != nullptr) {
                    stopDirectEthernet();
                }
            }
        }
        const bool ethReady = ethConfigured && ETH.linkUp();
        if (!ethReady && hasEthernet) {
            // Discard stale queued stream packets on loss of the direct link.
            stopDirectStream();
        }
        hasEthernet = ethReady;
        if (staConfigured && WiFi.status() != WL_CONNECTED && staRetry.due(now, 15000)) {
            WiFi.reconnect();
        }
        // Don't stop ETH or mutate Wi-Fi when the other link drops.
        // Bind streams only after the ETH address is usable; HTTP unchanged.
        if (hasEthernet && !streamBound && udpRetry.due(now, 1000)) {
            const bool ddpBound = udpDDP.begin(directIP, 4048);
            const bool realtimeBound = udpRealTime.begin(directIP, 21324);
            const bool rawBound = udpRAW.begin(directIP, 5568);
            streamBound = ddpBound && realtimeBound && rawBound;
            if (!streamBound) {
                udpDDP.stop();
                udpRealTime.stop();
                udpRAW.stop();
            }
        }
    }

    void startDirectNetwork() {
        maintainDirectNetwork();
        const char *ssid = nullptr, *pass = nullptr;
        staConfigured = Config::getWifiCredentials(ssid, pass);
        if (staConfigured) {
            WiFi.mode(WIFI_STA);
            WiFi.setAutoReconnect(true);
            WiFi.begin(ssid, pass);
            // Wi-Fi's normal DHCP default route has priority 100; ETH's
            // default priority is reduced and it has no gateway.
            staRetry.due(millis(), 15000);
        } else {
            Log::SERIAL_LOG("No saved Wi-Fi credentials; direct cable management only.");
        }
    }
#endif

    void startAP(bool scheduleAutomaticRestartToReconnect) {
        constexpr uint16_t DNS_PORT = 53;
        inAPMode = true;
        WiFi.mode(WIFI_AP);
        WiFi.softAP(APP_NAME "-Setup");    
        delay(200);     
        IPAddress IP = WiFi.softAPIP();    
        dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
        dnsServer.start(DNS_PORT, "*", IP);        
        Log::SERIAL_LOG("Captive Portal Ready at: ", IP);

        if (scheduleAutomaticRestartToReconnect) {
            constexpr auto restartTime = 3 * 60000;
            Log::SERIAL_LOG("Scheduling automatic restart in ", (restartTime / 1000), " seconds to reconnect to the configured WiFi network");
            Manager::scheduleReboot(restartTime);
            scheduledApRestart = true;
        }    
    }
}

bool isAPMode() {
    return inAPMode;
}

void setup() {
    #if defined(ARDUINO_ARCH_ESP32)
        LittleFS.begin(true);
    #else
        if (!LittleFS.begin()) {
            Log::SERIAL_LOG("FS Mount failed, formatting...");
            LittleFS.format();
            LittleFS.begin();
        }
    #endif

    #ifdef ENABLE_DEBUG        
        delay(8000);
    #endif

    Config::loadConfig();

    SerialPort::init(Config::getSeriaPortSpeed());

    Leds::applyLedConfig();

    #if defined(HYPERK_DUAL_DIRECT)
        startDirectNetwork();
    #else
    #ifdef WEBSERVER_USE_ETHERNET
        ETH.begin();

        unsigned long timeout = millis() + 8000;
        while (millis() < timeout) {
            if (auto localIp = ETH.localIP(); localIp != IPAddress(0, 0, 0, 0)) {
                Log::SERIAL_LOG("Ethernet Connected → ", localIp.toString());
                hasEthernet = true;
                break;
            }
            if (millis() > (timeout - 5000) && !ETH.linkUp()) {
                Log::SERIAL_LOG("The cable is disconnected. Give up waiting for ethernet connection.");
                break;
            }
            delay(500);
            Log::SERIAL_LOG(".");    
        }

        if (!hasEthernet) {
            Log::SERIAL_LOG("Starting WiFi Fallback...");
        }
    #endif    

    // WiFi connection with fallback
    if (!hasEthernet){
        const char *ssid = nullptr, *pass = nullptr;
        bool hasWifiConfig = Config::getWifiCredentials(ssid, pass);
        if (hasWifiConfig)
        {
            WiFi.begin(ssid, pass);
            uint32_t timeout = millis() + 12000;
            while (WiFi.status() != WL_CONNECTED && millis() < timeout)
            {
                delay(400);
            }
        }

        if (WiFi.status() != WL_CONNECTED)
        {
            startAP(hasWifiConfig);
        }
        else
        {
            Log::SERIAL_LOG("Connected → ", WiFi.localIP());
        }

        #if defined(ARDUINO_ARCH_ESP32)
            // register recovery procedure if not in AP/ethernet mode
            if (!inAPMode) {
                WifiRecovery::registerEventHandler();
            }
        #endif                    
    }

    #endif // stock Ethernet-first fallback

    #if !defined(HYPERK_DUAL_DIRECT)
    if (!inAPMode) {
        Mdns::startMDNS();
    }
    #endif

    WebServerProvider::setupWebServer();

    Log::SERIAL_LOG("HTTP Server started");

    #if !defined(HYPERK_DUAL_DIRECT)
    if (!inAPMode) {
        udpDDP.begin(4048);
        Log::SERIAL_LOG("UDP DDP listener started on port 4048");
        udpRealTime.begin(21324);
        Log::SERIAL_LOG("UDP RealTime listener started on port 21324");
        udpRAW.begin(5568);
        Log::SERIAL_LOG("Raw RGB color stream listener started on port 5568");
    }

    #endif

    (void)Update;    
}

void loop()
{    
    #if defined(SERIAL_PORT_LITE)
        SerialPort::processEventsFromLoop();
    #endif

    #if defined(HYPERK_DUAL_DIRECT)
    maintainDirectNetwork();
    if (!mdnsStarted && (hasEthernet || WiFi.status() == WL_CONNECTED)) {
        Mdns::startMDNS();
        mdnsStarted = true;
    }
    if (streamBound) {
        UdpReceiver::handleDDP(udpDDP);
        UdpReceiver::handleRealTime(udpRealTime);
        UdpReceiver::handleRAW(udpRAW);
    }
    #else
    if (!inAPMode) {
        UdpReceiver::handleDDP(udpDDP);
        UdpReceiver::handleRealTime(udpRealTime);
        UdpReceiver::handleRAW(udpRAW);
    }

    #endif

    Manager::processEvents();

    // external libraries
    if (inAPMode)
    {
        dnsServer.processNextRequest();
        if (scheduledApRestart && WiFi.softAPgetStationNum()){
            scheduledApRestart = false;
            Log::SERIAL_LOG("Client has connected to Hyperk AP. Cancelling scheduled restart.");
            Manager::cancelScheduledReboot();
        }
    }
    #if !defined(ARDUINO_ARCH_ESP32)
        if (!inAPMode) {
            MDNS.update();
        }
    #elif defined(ARDUINO_ARCH_ESP32) && !defined(HYPERK_DUAL_DIRECT)
        if (!inAPMode && !hasEthernet) {
            // wifi recovery routine
            WifiRecovery::processWiFiRecovery();
        }
    #endif


    #if defined(ENABLE_DEBUG) && (defined(ESP32) || defined(ESP8266))
        static uint32_t lastAlive = 0;
        if (millis() - lastAlive > 1000) {
            lastAlive = millis();
            uint32_t log1 = 0, log2 = 0;
            #if defined(ESP32)
                log1 = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
                log2 = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
            #else
                log1 = ESP.getMaxFreeBlockSize();
                log2 = ESP.getHeapFragmentation();
            #endif
            if (auto serialRes = SerialPort::getFreeSerialPortStack(); serialRes)
                Log::SERIAL_LOG("[MEM_REPORT ", millis(), "] Heap: ", ESP.getFreeHeap()," | Largest block: ", log1," | Min free/frag: ", log2," | SerialTaskMem: ", serialRes);
            else
                Log::SERIAL_LOG("[MEM_REPORT ", millis(), "] Heap: ", ESP.getFreeHeap()," | Largest block: ", log1," | Min free/frag: ", log2);
        }
    #endif    
}