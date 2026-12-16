#include "configuration.h"

#if !MESHTASTIC_EXCLUDE_CLOTURE && defined(ARCH_ESP32) && HAS_WIFI

#include "ClotureConfigPortal.h"
#include "ClotureModule.h"
#include "ClotureWebPage.h"
#include "NodeDB.h"
#include "PowerStatus.h"
#include "gps/RTC.h"
#include "mesh/Throttle.h"
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>

using namespace cloture;

static const IPAddress AP_IP(192, 168, 4, 1);
static SendRequest *pendingRequest = nullptr; // too large for the stack, only needed in config mode

static void jsonString(String &out, const char *s, size_t max)
{
    out += '"';
    for (size_t i = 0; i < max && s[i]; i++) {
        const unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') {
            out += '\\';
            out += (char)c;
        } else if (c < 0x20) {
            char b[8];
            snprintf(b, sizeof(b), "\\u%04x", c);
            out += b;
        } else {
            out += (char)c;
        }
    }
    out += '"';
}

static void jsonNodeId(String &out, uint32_t num)
{
    char b[16];
    snprintf(b, sizeof(b), "\"!%08x\"", num);
    out += b;
}

static const char *memberStateName(MemberSendState s)
{
    switch (s) {
    case MemberSendState::OK:
        return "ok";
    case MemberSendState::PARTIAL:
        return "partial";
    case MemberSendState::FAILED:
        return "failed";
    default:
        return "pending";
    }
}

bool ConfigPortal::begin()
{
    snprintf(ssidBuf, sizeof(ssidBuf), "Colar-%04X", (unsigned)(nodeDB->getNodeNum() & 0xFFFF));
    WiFi.persistent(false);
    WiFi.mode(WIFI_AP);
    WiFi.softAPConfig(AP_IP, AP_IP, IPAddress(255, 255, 255, 0));
    if (!WiFi.softAP(ssidBuf, CLOTURE_AP_PASSWORD)) {
        LOG_ERROR("Cloture: access point failed to start");
        WiFi.mode(WIFI_OFF);
        return false;
    }

    dns = new DNSServer();
    dns->setErrorReplyCode(DNSReplyCode::NoError);
    dns->start(53, "*", AP_IP); // every name resolves to us: phones then open the captive portal
    if (MDNS.begin(CLOTURE_MDNS_NAME))
        MDNS.addService("http", "tcp", 80);

    server = new WebServer(80);
    server->on("/", HTTP_GET, [this]() { handleRoot(); });
    server->on("/api/state", HTTP_GET, [this]() { handleState(); });
    server->on("/api/fence", HTTP_GET, [this]() { handleFence(); });
    server->on("/api/send", HTTP_POST, [this]() { handleSend(); });
    server->on("/api/discover", HTTP_POST, [this]() { handleDiscover(); });
    server->onNotFound([this]() { handleCaptive(); });
    server->begin();
    LOG_INFO("Cloture: configuration portal on %s, http://%s/ (free heap %u)", ssidBuf, AP_IP.toString().c_str(),
             ESP.getFreeHeap());
    return true;
}

void ConfigPortal::loop()
{
    dns->processNextRequest();
    server->handleClient();

    static uint32_t lastLogMs = 0;
    if (!Throttle::isWithinTimespanMs(lastLogMs, 10 * 1000)) {
        lastLogMs = millis();
        LOG_INFO("Cloture: portal up, %u client(s), free heap %u (min %u), CPU %u MHz", WiFi.softAPgetStationNum(),
                 ESP.getFreeHeap(), ESP.getMinFreeHeap(), getCpuFrequencyMhz());
    }
}

void ConfigPortal::handleRoot()
{
    LOG_INFO("Cloture: page requested");
    server->sendHeader("Content-Encoding", "gzip");
    server->sendHeader("Cache-Control", "no-store");
    server->send_P(200, "text/html; charset=utf-8", (const char *)CLOTURE_PAGE_GZ, CLOTURE_PAGE_GZ_LEN);
}

// Phones probe a known URL to detect captive portals; answering with a redirect makes them open the page.
void ConfigPortal::handleCaptive()
{
    LOG_DEBUG("Cloture: redirecting %s", server->uri().c_str());
    server->sendHeader("Location", "http://192.168.4.1/", true);
    server->send(302, "text/plain", "");
}

void ConfigPortal::flush(String &buf, bool force)
{
    if (buf.length() > 1024 || (force && buf.length())) {
        server->sendContent(buf);
        buf = "";
    }
}

void ConfigPortal::handleState()
{
    server->sendHeader("Cache-Control", "no-store");
    server->setContentLength(CONTENT_LENGTH_UNKNOWN);
    server->send(200, "application/json", "");

    const uint32_t now = getTime();
    const NodeNum self = nodeDB->getNodeNum();
    const FenceConfig &f = mod.fence();
    String o;
    o.reserve(1400);
    char b[224];

    o += "{\"self\":{\"id\":";
    jsonNodeId(o, self);
    o += ",\"name\":";
    jsonString(o, owner.long_name, sizeof(owner.long_name));
    o += ",\"short\":";
    jsonString(o, owner.short_name, sizeof(owner.short_name));
    const int bat = (powerStatus && powerStatus->getHasBattery()) ? powerStatus->getBatteryChargePercent() : -1;
    snprintf(b, sizeof(b), ",\"bat\":%d,\"fix\":%s,\"lat\":%d,\"lon\":%d,\"sats\":%u,\"zone\":%u,\"dist\":%d,\"heap\":%u", bat,
             mod.hasFix() ? "true" : "false", localPosition.latitude_i, localPosition.longitude_i,
             (unsigned)localPosition.sats_in_view, (unsigned)mod.zone(), mod.distanceM(), (unsigned)ESP.getFreeHeap());
    o += b;
    snprintf(b, sizeof(b),
             ",\"fence\":{\"t\":%u,\"v\":%u,\"n\":%u,\"border\":%u,\"interval\":%u,\"buzzer\":%u,\"pts\":%u,\"members\":[",
             f.troupeauId, f.polyVersion, f.nMembers, f.borderM, f.statusIntervalS, (f.flags & FLAG_BUZZER) ? 1 : 0, f.nPoints);
    o += b;
    for (size_t i = 0; i < f.nMembers; i++) {
        if (i)
            o += ',';
        jsonNodeId(o, f.members[i]);
        flush(o, false);
    }
    o += "]}},\"nodes\":[";

    // Collars that reported a fence status, then other nodes heard in the last two hours.
    size_t nPeers;
    const PeerStatus *peers = mod.peers(nPeers);
    bool first = true;
    size_t listed = 0;
    auto peerFor = [&](NodeNum n) -> const PeerStatus * {
        for (size_t i = 0; i < nPeers; i++)
            if (peers[i].num == n)
                return &peers[i];
        return nullptr;
    };
    auto emitNode = [&](NodeNum num, const meshtastic_NodeInfoLite *info, const PeerStatus *ps) {
        const bool hasUser = info && info->has_user;
        if (!first)
            o += ',';
        first = false;
        o += "{\"id\":";
        jsonNodeId(o, num);
        o += ",\"name\":";
        jsonString(o, hasUser ? info->user.long_name : "", hasUser ? sizeof(info->user.long_name) : 0);
        o += ",\"short\":";
        jsonString(o, hasUser ? info->user.short_name : "", hasUser ? sizeof(info->user.short_name) : 0);
        const long heard = (info && info->last_heard && now >= info->last_heard) ? (long)(now - info->last_heard) : -1;
        snprintf(b, sizeof(b), ",\"heard\":%ld,\"snr\":%.1f,\"hops\":%d", heard, info ? info->snr : 0.0f,
                 (info && info->has_hops_away) ? info->hops_away : -1);
        o += b;
        if (ps) {
            const Status &s = ps->status;
            snprintf(b, sizeof(b),
                     ",\"st\":{\"t\":%u,\"v\":%u,\"n\":%u,\"zone\":%u,\"dist\":%d,\"bat\":%d,\"sats\":%u,\"lat\":%d,\"lon\":%d,"
                     "\"pt\":%u,\"age\":%lu,\"cfg\":%s,\"alarm\":%s}",
                     s.troupeauId, s.polyVersion, s.numberColar, (unsigned)s.zone, s.distM,
                     s.batteryPct == 0xFF ? -1 : s.batteryPct, s.sats, s.latI, s.lonI, s.time,
                     (unsigned long)((millis() - ps->rxMs) / 1000), (s.flags & STATUS_FLAG_CONFIG) ? "true" : "false",
                     (s.flags & STATUS_FLAG_ALARM) ? "true" : "false");
            o += b;
        }
        o += '}';
        listed++;
        flush(o, false);
    };
    for (size_t i = 0; i < nPeers; i++) {
        if (peers[i].num == self)
            continue;
        emitNode(peers[i].num, nodeDB->getMeshNode(peers[i].num), &peers[i]);
    }
    for (size_t i = 0; i < nodeDB->getNumMeshNodes() && listed < 120; i++) {
        const meshtastic_NodeInfoLite *n = nodeDB->getMeshNodeByIndex(i);
        if (!n || n->num == self || peerFor(n->num))
            continue;
        if (now && n->last_heard && now >= n->last_heard && now - n->last_heard > 2 * 3600)
            continue;
        emitNode(n->num, n, nullptr);
    }

    size_t nm;
    const MemberProgress *members = mod.jobMembers(nm);
    snprintf(b, sizeof(b), "],\"job\":{\"active\":%s,\"t\":%u,\"v\":%u,\"round\":%u,\"members\":[",
             mod.jobActive() ? "true" : "false", mod.jobTroupeau(), mod.jobVersion(), mod.jobRound());
    o += b;
    for (size_t i = 0; i < nm; i++) {
        if (i)
            o += ',';
        o += "{\"id\":";
        jsonNodeId(o, members[i].num);
        snprintf(b, sizeof(b), ",\"s\":\"%s\",\"miss\":%u}", memberStateName(members[i].state),
                 (unsigned)__builtin_popcount(members[i].missing));
        o += b;
        flush(o, false);
    }
    snprintf(b, sizeof(b), "]},\"now\":%u}", now);
    o += b;
    flush(o, true);
    server->sendContent("");
}

void ConfigPortal::handleFence()
{
    const FenceConfig &f = mod.fence();
    server->setContentLength(CONTENT_LENGTH_UNKNOWN);
    server->send(200, "application/json", "");
    String o = "{\"pts\":[";
    char b[32];
    for (size_t i = 0; i < f.nPoints; i++) {
        snprintf(b, sizeof(b), "%s[%d,%d]", i ? "," : "", f.lat[i], f.lon[i]);
        o += b;
        flush(o, false);
    }
    o += "]}";
    flush(o, true);
    server->sendContent("");
}

void ConfigPortal::handleSend()
{
    const String &body = server->arg("plain");
    if (!pendingRequest)
        pendingRequest = new SendRequest();
    const char *err = parseSendRequest(body.c_str(), body.length(), *pendingRequest);
    if (!err)
        mod.startSend(*pendingRequest, err);
    String o;
    if (err) {
        o = "{\"ok\":false,\"error\":";
        jsonString(o, err, 120);
        o += '}';
        server->send(400, "application/json", o);
        return;
    }
    char b[64];
    snprintf(b, sizeof(b), "{\"ok\":true,\"v\":%u}", mod.jobVersion());
    server->send(200, "application/json", b);
}

void ConfigPortal::handleDiscover()
{
    mod.discover();
    server->send(200, "application/json", "{\"ok\":true}");
}

#endif
