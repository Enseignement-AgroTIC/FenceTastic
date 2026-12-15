#include "configuration.h"

#if !MESHTASTIC_EXCLUDE_CLOTURE

#include "ClotureConfigPortal.h"
#include "ClotureModule.h"
#include "ClotureTime.h"
#include "MeshService.h"
#include "NodeDB.h"
#include "PowerStatus.h"
#include "Router.h"
#include "gps/RTC.h"
#include "main.h"
#include "mesh/Throttle.h"
#include <Arduino.h>
#include <algorithm>
#if HAS_SCREEN
#include "graphics/Screen.h"
#include "graphics/ScreenFonts.h"
#endif
#ifdef ARCH_ESP32
#include <Preferences.h>
#endif

using namespace cloture;

ClotureModule *clotureModule;

static bool configModeAtBoot = false;

static uint8_t rxBlob[MAX_BLOB];  // reassembly of a fence being received
static uint8_t *txBlob = nullptr; // fence being distributed by this collar, allocated on first use
static uint32_t tmpMembers[MAX_MEMBERS];
static int32_t tmpLat[MAX_POINTS];
static int32_t tmpLon[MAX_POINTS];

static constexpr uint32_t NACK_AFTER_MS = 25 * 1000;
static constexpr uint32_t ASSEMBLY_GIVE_UP_MS = 4 * 60 * 1000;
static constexpr uint8_t MAX_NACKS = 4;
static constexpr uint32_t ROUND_WAIT_MS = 45 * 1000;
static constexpr uint8_t MAX_ROUNDS = 4;
static constexpr uint32_t SEND_SPACING_MS = 1500;
static constexpr uint32_t MIN_STATUS_SPACING_MS = 30 * 1000;
static constexpr uint32_t PEER_FORGET_MS = 6 * 60 * 60 * 1000;

#if CLOTURE_CONFIG_PIN >= 0
static bool configSwitchOn()
{
    return digitalRead(CLOTURE_CONFIG_PIN) == LOW;
}
#endif

void clotureEarlyBoot()
{
#if CLOTURE_CONFIG_PIN >= 0
    pinMode(CLOTURE_CONFIG_PIN, INPUT_PULLUP);
    delay(5);
    const bool on = configSwitchOn();
#ifdef ARCH_ESP32
    // Bluetooth and the Wi-Fi access point do not fit in RAM together: config mode turns Bluetooth off for
    // this boot only. The NVS flag restores it if a config save during config mode persisted the change.
    Preferences prefs;
    prefs.begin("cloture", false);
    if (on) {
        configModeAtBoot = true;
        if (config.bluetooth.enabled)
            prefs.putBool("bleoff", true);
        config.bluetooth.enabled = false;
        LOG_INFO("Cloture: configuration switch on, Bluetooth off for this boot");
    } else if (prefs.getBool("bleoff", false)) {
        prefs.putBool("bleoff", false);
        if (!config.bluetooth.enabled) {
            config.bluetooth.enabled = true;
            nodeDB->saveToDisk(SEGMENT_CONFIG);
            LOG_INFO("Cloture: Bluetooth restored after configuration mode");
        }
    }
    prefs.end();
#else
    configModeAtBoot = on;
#endif
#endif
}

ClotureModule::ClotureModule()
    : SinglePortModule("cloture", (meshtastic_PortNum)CLOTURE_PORTNUM), concurrency::OSThread("Cloture", 2000)
{
    cfg = new FenceConfig();
    polygon = new FencePolygon();
    buzzer = new Buzzer();
    if (loadFence(*cfg, rxBlob) && !polygon->set(cfg->lat, cfg->lon, cfg->nPoints))
        LOG_WARN("Cloture: stored fence is degenerate, ignored");
    rawZone = confirmedZone = polygon->valid() ? Zone::NO_FIX : Zone::NO_POLYGON;
    // First status once the mesh is up, spread between collars switched on together.
    scheduleStatus(60 * 1000 + random(0, 30 * 1000));
#if defined(ARCH_ESP32) && HAS_WIFI
    if (configModeAtBoot) {
        portal = new ConfigPortal(*this);
        if (!portal->begin()) {
            delete portal;
            portal = nullptr;
            buzzer->play(BeepPattern::ERROR);
        } else {
            buzzer->play(BeepPattern::CONFIG_MODE);
        }
    }
#endif
}

bool ClotureModule::configMode() const
{
    return portal != nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------
// Radio input

ProcessMessage ClotureModule::handleReceived(const meshtastic_MeshPacket &mp)
{
    if (mp.which_payload_variant != meshtastic_MeshPacket_decoded_tag)
        return ProcessMessage::CONTINUE;
    const uint8_t *p = mp.decoded.payload.bytes;
    const size_t n = mp.decoded.payload.size;
    MsgType type;
    if (!peekType(p, n, type))
        return ProcessMessage::CONTINUE;
    if (mp.from == nodeDB->getNodeNum())
        return ProcessMessage::STOP;

    switch (type) {
    case MsgType::HEADER:
        handleHeader(mp, p, n);
        break;
    case MsgType::CHUNK:
        handleChunk(mp, p, n);
        break;
    case MsgType::ACK:
        handleAck(mp, p, n);
        break;
    case MsgType::STATUS:
        handleStatus(mp, p, n);
        break;
    case MsgType::DISCOVER:
        scheduleStatus(random(1000, 10000));
        break;
    }
    return ProcessMessage::STOP;
}

void ClotureModule::handleHeader(const meshtastic_MeshPacket &mp, const uint8_t *p, size_t n)
{
    Header h;
    if (!decodeHeader(p, n, h)) {
        LOG_WARN("Cloture: bad header from 0x%08x", mp.from);
        return;
    }
    // Already applied: a resend means our ACK was lost, so answer again without waiting for chunks.
    if (cfg->hasFence() && h.troupeauId == cfg->troupeauId && h.polyVersion == cfg->polyVersion &&
        cfg->isMember(nodeDB->getNodeNum())) {
        sendAck(mp.from, h, AckResult::APPLIED, 0);
        return;
    }
    // A late copy of an older fence must not replace a newer one, applied or being received.
    if ((cfg->hasFence() && h.troupeauId == cfg->troupeauId && h.polyVersion < cfg->polyVersion) ||
        (asmState.active && h.troupeauId == asmState.h.troupeauId && h.polyVersion < asmState.h.polyVersion))
        return;
    if (asmState.active && asmState.h.troupeauId == h.troupeauId && asmState.h.polyVersion == h.polyVersion) {
        asmState.from = mp.from;
        asmState.lastRxMs = millis();
        asmState.nackPending = false;
        return;
    }
    asmState = Assembly();
    asmState.active = true;
    asmState.from = mp.from;
    asmState.h = h;
    asmState.startedMs = asmState.lastRxMs = millis();
    LOG_INFO("Cloture: receiving fence troupeau %u version %u (%u chunks) from 0x%08x", h.troupeauId, h.polyVersion, h.chunkCount,
             mp.from);
}

void ClotureModule::handleChunk(const meshtastic_MeshPacket &mp, const uint8_t *p, size_t n)
{
    ChunkRef c;
    if (!decodeChunk(p, n, c) || !asmState.active)
        return;
    const Header &h = asmState.h;
    if (c.troupeauId != h.troupeauId || c.polyVersion != h.polyVersion || c.index >= h.chunkCount)
        return;
    const size_t off = (size_t)c.index * h.chunkSize;
    const size_t expected = (c.index == h.chunkCount - 1) ? h.blobLen - off : h.chunkSize;
    if (c.len != expected)
        return;
    memcpy(rxBlob + off, c.data, c.len);
    asmState.have |= 1u << c.index;
    asmState.lastRxMs = millis();
    asmState.nackPending = false;
    if (asmState.have == allChunksMask(h.chunkCount))
        finishAssembly();
}

void ClotureModule::finishAssembly()
{
    const Header h = asmState.h;
    const NodeNum from = asmState.from;
    if (crc32(rxBlob, h.blobLen) != h.blobCrc) {
        LOG_WARN("Cloture: fence CRC mismatch, asking for a resend");
        asmState.have = 0;
        sendAck(from, h, AckResult::BAD_CRC, allChunksMask(h.chunkCount));
        return;
    }
    asmState.active = false;
    if (!decodeBlob(rxBlob, h, tmpMembers, tmpLat, tmpLon))
        return;
    bool member = false;
    for (size_t i = 0; i < h.nMembers; i++)
        member |= tmpMembers[i] == nodeDB->getNodeNum();
    if (!member) {
        LOG_INFO("Cloture: fence for troupeau %u does not include this collar", h.troupeauId);
        return;
    }
    if (!applyFence(h, tmpMembers, tmpLat, tmpLon)) {
        sendAck(from, h, AckResult::INVALID, 0);
        return;
    }
    sendAck(from, h, AckResult::APPLIED, 0);
    scheduleStatus(random(5000, 15000));
}

void ClotureModule::checkAssemblyTimeout()
{
    if (!asmState.active)
        return;
    if (hasElapsed(asmState.startedMs, ASSEMBLY_GIVE_UP_MS)) {
        LOG_WARN("Cloture: fence reception abandoned");
        asmState.active = false;
        return;
    }
    if (asmState.nackPending || asmState.nacks >= MAX_NACKS || !hasElapsed(asmState.lastRxMs, NACK_AFTER_MS))
        return;
    const Header &h = asmState.h;
    // When the member list (first bytes of the blob) is complete we know whether the fence concerns us.
    const size_t memberBytes = (size_t)h.nMembers * 4;
    const uint8_t memberChunks = (uint8_t)((memberBytes + h.chunkSize - 1) / h.chunkSize);
    if ((asmState.have & allChunksMask(memberChunks)) == allChunksMask(memberChunks)) {
        bool member = false;
        for (size_t i = 0; i < h.nMembers; i++) {
            const uint8_t *m = rxBlob + i * 4;
            member |= (uint32_t)(m[0] | (m[1] << 8) | (m[2] << 16) | ((uint32_t)m[3] << 24)) == nodeDB->getNodeNum();
        }
        if (!member) {
            asmState.active = false;
            return;
        }
    }
    asmState.nackPending = true;
    asmState.nacks++;
    sendAck(asmState.from, h, AckResult::MISSING, allChunksMask(h.chunkCount) & ~asmState.have);
}

bool ClotureModule::applyFence(const Header &h, const uint32_t *members, const int32_t *lat, const int32_t *lon)
{
    if (!polygon->set(lat, lon, h.nPoints)) {
        LOG_WARN("Cloture: received polygon is degenerate");
        polygon->set(cfg->lat, cfg->lon, cfg->nPoints);
        return false;
    }
    cfg->troupeauId = h.troupeauId;
    cfg->polyVersion = h.polyVersion;
    cfg->borderM = h.borderM;
    cfg->statusIntervalS = h.statusIntervalS;
    cfg->flags = h.flags;
    cfg->nMembers = h.nMembers;
    cfg->nPoints = h.nPoints;
    memcpy(cfg->members, members, h.nMembers * sizeof(uint32_t));
    memcpy(cfg->lat, lat, h.nPoints * sizeof(int32_t));
    memcpy(cfg->lon, lon, h.nPoints * sizeof(int32_t));
    saveFence(*cfg, rxBlob);
    rawZone = confirmedZone = Zone::NO_FIX;
    zoneStreak = 0;
    lastFixTime = 0; // re-judge the current position against the new fence
    buzzer->play(BeepPattern::FENCE_RECEIVED);
    LOG_INFO("Cloture: fence applied, troupeau %u version %u, %u collars, border %u m", h.troupeauId, h.polyVersion, h.nMembers,
             h.borderM);
    requestRedraw();
    return true;
}

void ClotureModule::sendAck(NodeNum to, const Header &h, AckResult r, uint32_t missing)
{
    if (r == AckResult::APPLIED && lastAckVersion == h.polyVersion && Throttle::isWithinTimespanMs(lastAckSentMs, 5000))
        return;
    Ack a;
    a.troupeauId = h.troupeauId;
    a.polyVersion = h.polyVersion;
    a.result = r;
    a.missing = missing;
    uint8_t buf[32];
    size_t n = encodeAck(a, buf, sizeof(buf));
    sendPayload(buf, n, to, true);
    if (r == AckResult::APPLIED) {
        lastAckVersion = h.polyVersion;
        lastAckSentMs = millis();
    }
}

void ClotureModule::handleAck(const meshtastic_MeshPacket &mp, const uint8_t *p, size_t n)
{
    Ack a;
    if (!decodeAck(p, n, a) || !job.active || a.troupeauId != job.h.troupeauId || a.polyVersion != job.h.polyVersion)
        return;
    switch (a.result) {
    case AckResult::APPLIED:
        markMember(mp.from, MemberSendState::OK);
        break;
    case AckResult::MISSING:
    case AckResult::BAD_CRC:
        markMember(mp.from, MemberSendState::PARTIAL, a.missing ? a.missing : allChunksMask(job.h.chunkCount));
        break;
    case AckResult::INVALID:
        markMember(mp.from, MemberSendState::FAILED);
        break;
    }
}

void ClotureModule::handleStatus(const meshtastic_MeshPacket &mp, const uint8_t *p, size_t n)
{
    Status s;
    if (!decodeStatus(p, n, s))
        return;
    recordPeer(mp.from, s, mp.rx_snr);
    if (job.active && s.troupeauId == job.h.troupeauId && s.polyVersion == job.h.polyVersion)
        markMember(mp.from, MemberSendState::OK);
}

void ClotureModule::recordPeer(NodeNum from, const Status &s, float snr)
{
    size_t slot = peerCount;
    for (size_t i = 0; i < peerCount; i++)
        if (peerList[i].num == from)
            slot = i;
    if (slot == peerCount) {
        if (peerCount < MAX_PEERS) {
            peerCount++;
        } else { // replace the stalest entry
            slot = 0;
            for (size_t i = 1; i < peerCount; i++)
                if ((uint32_t)(millis() - peerList[i].rxMs) > (uint32_t)(millis() - peerList[slot].rxMs))
                    slot = i;
        }
    }
    peerList[slot].num = from;
    peerList[slot].status = s;
    peerList[slot].rxMs = millis();
    peerList[slot].snr = snr;
}

// ---------------------------------------------------------------------------------------------------------------------
// Position, alarm and status

void ClotureModule::evaluatePosition()
{
    // Freshness rather than the GPS lock flag: the receiver may sleep between fixes.
    const uint32_t now = getTime();
    const bool fresh = localPosition.time != 0 && now >= localPosition.time && now - localPosition.time <= CLOTURE_MAX_FIX_AGE_S;
    const bool precise = localPosition.PDOP == 0 || localPosition.PDOP <= CLOTURE_MAX_PDOP;
    const bool positioned = localPosition.latitude_i != 0 || localPosition.longitude_i != 0;
    fixValid = fresh && precise && positioned;

    Zone z;
    if (!polygon->valid()) {
        z = Zone::NO_POLYGON;
    } else if (!fixValid) {
        z = Zone::NO_FIX;
    } else {
        if (localPosition.time == lastFixTime)
            return; // same fix as last evaluation
        lastFixTime = localPosition.time;
        const float border = cfg->borderM ? cfg->borderM : CLOTURE_DEFAULT_BORDER_M;
        Evaluation e = polygon->evaluate(localPosition.latitude_i, localPosition.longitude_i);
        z = classify(e, border, rawZone);
        lastDistM = signedDistance(e);
    }

    zoneStreak = (z == rawZone) ? (uint8_t)std::min(zoneStreak + 1, 255) : 1;
    rawZone = z;
    const bool immediate = z == Zone::NO_POLYGON || z == Zone::NO_FIX;
    if (z != confirmedZone && (immediate || zoneStreak >= CLOTURE_ZONE_CONFIRMATIONS)) {
        LOG_INFO("Cloture: zone %u -> %u (distance %d m)", (unsigned)confirmedZone, (unsigned)z, lastDistM);
        const bool worse = z == Zone::OUTSIDE || (z == Zone::BORDER && confirmedZone == Zone::INSIDE);
        confirmedZone = z;
        if (worse)
            lastAlarmMs = millis() - 60 * 1000; // sound right away
        if (!immediate)
            scheduleStatus(Throttle::isWithinTimespanMs(lastStatusMs, MIN_STATUS_SPACING_MS) ? MIN_STATUS_SPACING_MS : 500);
        requestRedraw();
    }
}

void ClotureModule::soundAlarm()
{
    if (!(cfg->flags & FLAG_BUZZER) || buzzer->busy())
        return;
    if (confirmedZone == Zone::OUTSIDE && hasElapsed(lastAlarmMs, CLOTURE_OUTSIDE_BEEP_EVERY_S * 1000)) {
        buzzer->play(BeepPattern::OUTSIDE);
        lastAlarmMs = millis();
    } else if (confirmedZone == Zone::BORDER && hasElapsed(lastAlarmMs, CLOTURE_BORDER_BEEP_EVERY_S * 1000)) {
        buzzer->play(BeepPattern::BORDER);
        lastAlarmMs = millis();
    }
}

void ClotureModule::scheduleStatus(uint32_t delayMs)
{
    const uint32_t at = timerEndsAtMillis(delayMs);
    if (!statusScheduled || deadlinePassedAt(at, nextStatusMs) == false)
        nextStatusMs = at;
    statusScheduled = true;
}

void ClotureModule::sendStatus()
{
    Status s;
    s.troupeauId = cfg->troupeauId;
    s.polyVersion = cfg->polyVersion;
    s.numberColar = cfg->nMembers;
    s.zone = confirmedZone;
    s.distM = (confirmedZone == Zone::INSIDE || confirmedZone == Zone::BORDER || confirmedZone == Zone::OUTSIDE) ? lastDistM : 0;
    if (localPosition.latitude_i || localPosition.longitude_i) {
        s.latI = localPosition.latitude_i;
        s.lonI = localPosition.longitude_i;
        s.time = localPosition.time;
    }
    s.batteryPct = (powerStatus && powerStatus->getHasBattery()) ? powerStatus->getBatteryChargePercent() : 0xFF;
    s.sats = (uint8_t)std::min<uint32_t>(localPosition.sats_in_view, 255);
    s.flags =
        (configMode() ? STATUS_FLAG_CONFIG : 0) |
        ((confirmedZone == Zone::OUTSIDE || confirmedZone == Zone::BORDER) && (cfg->flags & FLAG_BUZZER) ? STATUS_FLAG_ALARM : 0);
    uint8_t buf[48];
    size_t n = encodeStatus(s, buf, sizeof(buf));
    sendPayload(buf, n, NODENUM_BROADCAST, false);
    lastStatusMs = millis();
    recordPeer(nodeDB->getNodeNum(), s, 0);
}

void ClotureModule::discover()
{
    uint8_t buf[16];
    size_t n = encodeDiscover(random(1, INT32_MAX), buf, sizeof(buf));
    sendPayload(buf, n, NODENUM_BROADCAST, false);
    scheduleStatus(500);
}

void ClotureModule::sendPayload(const uint8_t *buf, size_t n, NodeNum to, bool wantAck)
{
    if (!n)
        return;
    meshtastic_MeshPacket *p = allocDataPacket();
    if (!p)
        return;
    p->to = to;
    p->channel = CLOTURE_CHANNEL_INDEX;
    p->want_ack = wantAck;
    p->decoded.payload.size = n;
    memcpy(p->decoded.payload.bytes, buf, n);
    service->sendToMesh(p, RX_SRC_LOCAL, false);
}

// ---------------------------------------------------------------------------------------------------------------------
// Distribution of a new fence (configuration mode)

bool ClotureModule::startSend(const SendRequest &req, const char *&error)
{
    if (job.active) {
        error = "Un envoi est déjà en cours";
        return false;
    }
    if (req.nMembers == 0 || req.nMembers > MAX_MEMBERS) {
        error = "Aucun collier sélectionné";
        return false;
    }
    if (req.nPoints < 3 || req.nPoints > MAX_POINTS) {
        error = "Le polygone doit avoir entre 3 et 250 sommets";
        return false;
    }
    if (asmState.active) {
        error = "Réception d'un polygone en cours, réessayez dans une minute";
        return false;
    }
    if (!txBlob)
        txBlob = (uint8_t *)malloc(MAX_BLOB);
    if (!txBlob) {
        error = "Mémoire insuffisante";
        return false;
    }
    FencePolygon *check = new FencePolygon();
    const bool valid = check->set(req.lat, req.lon, req.nPoints);
    delete check;
    if (!valid) {
        error = "Polygone invalide (surface nulle)";
        return false;
    }

    Header &h = job.h;
    h = Header();
    h.troupeauId = req.troupeauId;
    const uint32_t now = getTime();
    h.polyVersion = (now > 1600000000u && now > cfg->polyVersion) ? now : cfg->polyVersion + 1;
    h.nMembers = req.nMembers;
    h.nPoints = req.nPoints;
    h.blobLen = encodeBlob(req.members, req.nMembers, req.lat, req.lon, req.nPoints, txBlob, MAX_BLOB);
    h.chunkCount = chunkCountFor(h.blobLen);
    h.chunkSize = CHUNK_DATA;
    h.borderM = req.borderM;
    h.statusIntervalS = req.statusIntervalS;
    h.flags = req.buzzer ? FLAG_BUZZER : 0;
    h.blobCrc = crc32(txBlob, h.blobLen);

    job.nMembers = req.nMembers;
    for (size_t i = 0; i < req.nMembers; i++) {
        job.members[i] = MemberProgress();
        job.members[i].num = req.members[i];
    }
    job.bcastHeader = true;
    job.bcastMask = allChunksMask(h.chunkCount);
    job.round = 0;
    job.waiting = false;
    job.active = true;

    // This collar applies the fence directly if it belongs to the herd.
    for (size_t i = 0; i < job.nMembers; i++) {
        if (job.members[i].num == nodeDB->getNodeNum()) {
            job.members[i].state = applyFence(h, req.members, req.lat, req.lon) ? MemberSendState::OK : MemberSendState::FAILED;
            scheduleStatus(2000);
        }
    }
    LOG_INFO("Cloture: distributing fence troupeau %u version %u to %u collars in %u chunks", h.troupeauId, h.polyVersion,
             h.nMembers, h.chunkCount);
    setIntervalFromNow(10);
    return true;
}

void ClotureModule::markMember(NodeNum num, MemberSendState s, uint32_t missing)
{
    for (size_t i = 0; i < job.nMembers; i++) {
        MemberProgress &m = job.members[i];
        if (m.num != num || m.state == MemberSendState::OK)
            continue;
        m.state = s;
        m.missing = missing;
        if (s == MemberSendState::OK || s == MemberSendState::FAILED) {
            m.needHeader = false;
            m.needMask = 0;
        }
    }
}

void ClotureModule::sendJobPacket(NodeNum to, int chunk)
{
    uint8_t buf[240];
    size_t n;
    if (chunk < 0) {
        n = encodeHeader(job.h, buf, sizeof(buf));
    } else {
        const size_t off = (size_t)chunk * job.h.chunkSize;
        const size_t len = std::min<size_t>(job.h.chunkSize, job.h.blobLen - off);
        n = encodeChunk(job.h.troupeauId, job.h.polyVersion, (uint8_t)chunk, txBlob + off, len, buf, sizeof(buf));
    }
    sendPayload(buf, n, to, to != NODENUM_BROADCAST);
    job.lastSendMs = millis();
}

static int lowestBit(uint32_t mask)
{
    for (int i = 0; i < 32; i++)
        if (mask & (1u << i))
            return i;
    return -1;
}

void ClotureModule::serviceJob()
{
    if (!job.active)
        return;

    bool allDone = true;
    for (size_t i = 0; i < job.nMembers; i++)
        allDone &= job.members[i].state == MemberSendState::OK || job.members[i].state == MemberSendState::FAILED;
    if (allDone) {
        job.active = false;
        LOG_INFO("Cloture: distribution of version %u finished", job.h.polyVersion);
        return;
    }

    // Pace transmissions and leave room in the radio queue for other traffic.
    if (Throttle::isWithinTimespanMs(job.lastSendMs, SEND_SPACING_MS) || router->getQueueStatus().free < 3)
        return;

    if (job.bcastHeader) {
        job.bcastHeader = false;
        sendJobPacket(NODENUM_BROADCAST, -1);
        return;
    }
    if (job.bcastMask) {
        int c = lowestBit(job.bcastMask);
        job.bcastMask &= ~(1u << c);
        sendJobPacket(NODENUM_BROADCAST, c);
        return;
    }
    for (size_t i = 0; i < job.nMembers; i++) {
        MemberProgress &m = job.members[i];
        if (m.needHeader) {
            m.needHeader = false;
            sendJobPacket(m.num, -1);
            return;
        }
        if (m.needMask) {
            int c = lowestBit(m.needMask);
            m.needMask &= ~(1u << c);
            sendJobPacket(m.num, c);
            return;
        }
    }

    // Everything queued for this round is out: give the collars time to answer.
    if (!job.waiting) {
        job.waiting = true;
        job.roundWaitStartMs = millis();
        return;
    }
    if (!hasElapsed(job.roundWaitStartMs, ROUND_WAIT_MS))
        return;

    job.waiting = false;
    if (job.round + 1 >= MAX_ROUNDS) {
        for (size_t i = 0; i < job.nMembers; i++)
            if (job.members[i].state != MemberSendState::OK)
                job.members[i].state = MemberSendState::FAILED;
        return;
    }
    job.round++;
    for (size_t i = 0; i < job.nMembers; i++) {
        MemberProgress &m = job.members[i];
        if (m.state == MemberSendState::OK || m.state == MemberSendState::FAILED)
            continue;
        m.needHeader = true;
        m.needMask = (m.state == MemberSendState::PARTIAL && m.missing) ? m.missing : allChunksMask(job.h.chunkCount);
    }
    LOG_INFO("Cloture: resend round %u", job.round);
}

// ---------------------------------------------------------------------------------------------------------------------

int32_t ClotureModule::runOnce()
{
#if CLOTURE_CONFIG_PIN >= 0
    // Entering or leaving configuration mode needs a reboot (Bluetooth cannot come back without one).
    static bool mismatch = false;
    static uint32_t mismatchSinceMs = 0;
    if (configSwitchOn() != configModeAtBoot) {
        if (!mismatch) {
            mismatch = true;
            mismatchSinceMs = millis();
        } else if (hasElapsed(mismatchSinceMs, 500) && !rebootAtMsec) {
            LOG_INFO("Cloture: configuration switch changed, rebooting");
            rebootAtMsec = timerEndsAtMillis(1500);
        }
    } else {
        mismatch = false;
    }
#endif

    if (hasElapsed(lastPositionPollMs, 1000)) {
        lastPositionPollMs = millis();
        evaluatePosition();
        soundAlarm();
        checkAssemblyTimeout();
        for (size_t i = 0; i < peerCount;) { // forget collars not heard for hours
            if (peerList[i].num != nodeDB->getNodeNum() && hasElapsed(peerList[i].rxMs, PEER_FORGET_MS))
                peerList[i] = peerList[--peerCount];
            else
                i++;
        }
    }

    const uint32_t interval = (cfg->statusIntervalS ? cfg->statusIntervalS : CLOTURE_DEFAULT_STATUS_INTERVAL_S) * 1000u;
    if (!statusScheduled && hasElapsed(lastStatusMs, interval))
        scheduleStatus(random(0, 5000));
    if (statusScheduled && deadlinePassed(nextStatusMs)) {
        statusScheduled = false;
        sendStatus();
    }

    serviceJob();

#if defined(ARCH_ESP32) && HAS_WIFI
    if (portal) {
        portal->loop();
        return 10;
    }
#endif
    return job.active ? 100 : 500;
}

void ClotureModule::requestRedraw()
{
#if HAS_SCREEN
    UIFrameEvent e;
    e.action = UIFrameEvent::Action::REDRAW_ONLY;
    notifyObservers(&e);
#endif
}

#if HAS_SCREEN
static const char *zoneLabel(Zone z)
{
    switch (z) {
    case Zone::INSIDE:
        return "DEDANS";
    case Zone::BORDER:
        return "BORDURE";
    case Zone::OUTSIDE:
        return "DEHORS";
    case Zone::NO_FIX:
        return "Pas de GPS";
    default:
        return "Pas de parcelle";
    }
}

void ClotureModule::drawFrame(OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y)
{
    display->setTextAlignment(TEXT_ALIGN_LEFT);
    display->setFont(FONT_SMALL);
    char line[48];
    int ly = y;
#if defined(ARCH_ESP32) && HAS_WIFI
    if (portal) {
        display->drawString(x, ly, "PARAMETRAGE Wi-Fi");
        ly += FONT_HEIGHT_SMALL;
        display->drawString(x, ly, portal->ssid());
        ly += FONT_HEIGHT_SMALL;
        display->drawString(x, ly, "Mdp: " CLOTURE_AP_PASSWORD);
        ly += FONT_HEIGHT_SMALL;
        display->drawString(x, ly, "http://192.168.4.1");
        return;
    }
#endif
    display->drawString(x, ly, "Cloture virtuelle");
    ly += FONT_HEIGHT_SMALL;
    display->setFont(FONT_MEDIUM);
    if (confirmedZone == Zone::INSIDE || confirmedZone == Zone::BORDER || confirmedZone == Zone::OUTSIDE)
        snprintf(line, sizeof(line), "%s %d m", zoneLabel(confirmedZone), lastDistM);
    else
        snprintf(line, sizeof(line), "%s", zoneLabel(confirmedZone));
    display->drawString(x, ly, line);
    ly += FONT_HEIGHT_MEDIUM;
    display->setFont(FONT_SMALL);
    if (cfg->hasFence()) {
        snprintf(line, sizeof(line), "Troupeau %u - %u colliers", cfg->troupeauId, cfg->nMembers);
        display->drawString(x, ly, line);
        ly += FONT_HEIGHT_SMALL;
        snprintf(line, sizeof(line), "Version %u", cfg->polyVersion);
        display->drawString(x, ly, line);
    }
}
#endif

#endif
