#include "configuration.h"
#include "GeofenceModule.h"

#include "MeshService.h"
#include "NodeDB.h"
#include "TextMessageModule.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>

#if defined(ARCH_ESP32)
#include <Preferences.h>
#endif

GeofenceModule *geofenceModule;

namespace {
constexpr char FENCE_PROTOCOL_PREFIX[] = "FENCE1|";
constexpr char FENCE_PREF_NAMESPACE[] = "geofence";
}

GeofenceModule::GeofenceModule()
    : SinglePortModule("Geofence", meshtastic_PortNum_TEXT_MESSAGE_APP),
      concurrency::OSThread("Geofence"), monitor(10.0, 3, 3)
{
    // Le module de messages doit avoir été créé avant GeofenceModule.
    if (textMessageModule) {
        observe(textMessageModule);
    } else {
        LOG_ERROR("Geofence: TextMessageModule indisponible, reception config inactive");
    }

#if !GEOFENCE_COORDINATOR
    loadZone();
#endif

#if GEOFENCE_COORDINATOR
    // Zone initiale du projet. Elle n'est utilisée que sur le nœud coordinateur.
    // Incrémenter zone.version à chaque modification du polygone.
    if (!zone.valid()) {
        zone.version = 2;
        zone.pts.push_back({769185, 6280392});
        zone.pts.push_back({769235, 6280392});
        zone.pts.push_back({769235, 6280442});
        zone.pts.push_back({769185, 6280442});
        saveZone();
    }
#endif

    if (zone.valid()) {
        LOG_INFO("Geofence: zone chargee, version %lu, %u sommets",
                 (unsigned long)zone.version, (unsigned)zone.pts.size());
    } else {
        LOG_INFO("Geofence: aucune zone en memoire");
    }
}

void GeofenceModule::loadZone()
{
#if defined(ARCH_ESP32)
    Preferences prefs;
    if (!prefs.begin(FENCE_PREF_NAMESPACE, true)) {
        LOG_WARN("Geofence: impossible d'ouvrir la memoire de configuration");
        return;
    }

    const uint8_t count = prefs.getUChar("count", 0);
    const uint32_t version = prefs.getUInt("version", 0);
    const size_t expectedBytes = (size_t)count * sizeof(PointL93);
    if (count >= 3 && count <= MAX_ZONE_POINTS && prefs.getBytesLength("points") == expectedBytes) {
        zone.pts.resize(count);
        const size_t readBytes = prefs.getBytes("points", zone.pts.data(), expectedBytes);
        if (readBytes == expectedBytes) {
            zone.version = version;
        } else {
            zone.pts.clear();
            zone.version = 0;
        }
    }
    prefs.end();
#else
    LOG_WARN("Geofence: stockage persistant non configure pour cette architecture");
#endif
}

void GeofenceModule::saveZone()
{
#if defined(ARCH_ESP32)
    if (!zone.valid() || zone.pts.size() > MAX_ZONE_POINTS) return;

    Preferences prefs;
    if (!prefs.begin(FENCE_PREF_NAMESPACE, false)) {
        LOG_ERROR("Geofence: impossible d'ouvrir la memoire pour sauvegarder la zone");
        return;
    }

    const size_t bytes = zone.pts.size() * sizeof(PointL93);
    const size_t written = prefs.putBytes("points", zone.pts.data(), bytes);
    if (written == bytes) {
        prefs.putUChar("count", (uint8_t)zone.pts.size());
        prefs.putUInt("version", zone.version);
        LOG_INFO("Geofence: zone sauvegardee (version %lu)", (unsigned long)zone.version);
    } else {
        LOG_ERROR("Geofence: echec de sauvegarde de la zone");
    }
    prefs.end();
#endif
}

void GeofenceModule::sendText(const char *message, bool copyToPhone)
{
    if (!service || !message) return;

    const size_t length = strlen(message);
    if (length == 0 || length > meshtastic_Constants_DATA_PAYLOAD_LEN) {
        LOG_ERROR("Geofence: message trop long ou vide");
        return;
    }

    meshtastic_MeshPacket *packet = allocDataPacket();
    if (!packet) return;

    packet->to = NODENUM_BROADCAST;
    packet->decoded.dest = NODENUM_BROADCAST;
    packet->decoded.portnum = meshtastic_PortNum_TEXT_MESSAGE_APP;
    packet->want_ack = false;
    packet->decoded.payload.size = length;
    memcpy(packet->decoded.payload.bytes, message, length);
    service->sendToMesh(packet, RX_SRC_LOCAL, copyToPhone);
}

void GeofenceModule::sendStateMessage(FenceState state)
{
    char message[100];
    if (state == FenceState::AVERTISSEMENT) {
        snprintf(message, sizeof(message), "Cloture virtuelle : AVERTISSEMENT, animal proche de la limite.");
    } else if (state == FenceState::ALERTE) {
        snprintf(message, sizeof(message), "Cloture virtuelle : ALERTE, sortie de la zone confirmee !");
    } else {
        return;
    }
    sendText(message, true);
}

void GeofenceModule::requestZone()
{
    sendText("FENCE1|REQ");
    lastRequestMs = millis();
    LOG_INFO("Geofence: demande de configuration envoyee");
}

void GeofenceModule::sendZone()
{
#if GEOFENCE_COORDINATOR
    if (!zone.valid() || zone.pts.size() > MAX_ZONE_POINTS) return;
    // La diffusion est étalée dans runOnce pour ne pas bloquer le traitement
    // des paquets radio pendant toute la transmission du polygone.
    zoneSendPending = true;
    outgoingPointIndex = 0;
    lastZonePacketMs = 0;
#endif
}

void GeofenceModule::sendNextZonePacket()
{
#if GEOFENCE_COORDINATOR
    if (!zoneSendPending) return;
    if (lastZonePacketMs != 0 && millis() - lastZonePacketMs < 1000) return;

    char message[80];
    if (outgoingPointIndex == 0) {
        snprintf(message, sizeof(message), "FENCE1|H|%lu|%u",
                 (unsigned long)zone.version, (unsigned)zone.pts.size());
        sendText(message);
    } else if (outgoingPointIndex <= zone.pts.size()) {
        const size_t i = outgoingPointIndex - 1;
        // Les coordonnées Lambert 93 sont en mètres ; l'arrondi au mètre
        // suffit pour la zone de démonstration d'environ 50 m.
        snprintf(message, sizeof(message), "FENCE1|P|%lu|%u|%.0f|%.0f",
                 (unsigned long)zone.version, (unsigned)i,
                 zone.pts[i].x, zone.pts[i].y);
        sendText(message);
    } else {
        zoneSendPending = false;
        LOG_INFO("Geofence: diffusion terminee (version %lu)", (unsigned long)zone.version);
        return;
    }

    ++outgoingPointIndex;
    lastZonePacketMs = millis();
    if (lastZonePacketMs == 0) lastZonePacketMs = 1;
#endif
}

bool GeofenceModule::commitStagedZone()
{
    if (stagedCount < 3 || stagedCount > MAX_ZONE_POINTS) return false;
    for (uint8_t i = 0; i < stagedCount; ++i) {
        if (!stagedReceived[i]) return false;
    }

    zone.pts.assign(stagedPoints, stagedPoints + stagedCount);
    zone.version = stagedVersion;
    monitor.reset();
    lastReportedState = FenceState::INCONNU;
    saveZone();
    receivedZoneThisBoot = true;
    LOG_INFO("Geofence: nouvelle zone recue et activee (version %lu, %u sommets)",
             (unsigned long)zone.version, (unsigned)zone.pts.size());
    return true;
}

int GeofenceModule::onNotify(const meshtastic_MeshPacket *packet)
{
    if (!packet || packet->decoded.portnum != meshtastic_PortNum_TEXT_MESSAGE_APP) return 0;

    const size_t payloadSize = packet->decoded.payload.size;
    if (payloadSize == 0 || payloadSize >= 160) return 0;

    char message[160];
    memcpy(message, packet->decoded.payload.bytes, payloadSize);
    message[payloadSize] = '\0';
    if (strncmp(message, FENCE_PROTOCOL_PREFIX, sizeof(FENCE_PROTOCOL_PREFIX) - 1) != 0) return 0;

    if (strcmp(message, "FENCE1|REQ") == 0) {
#if GEOFENCE_COORDINATOR
        LOG_INFO("Geofence: demande de zone recue du noeud 0x%08lx", (unsigned long)packet->from);
        sendZone();
#endif
        return 0;
    }

    unsigned long version = 0;
    unsigned int count = 0;
    if (sscanf(message, "FENCE1|H|%lu|%u", &version, &count) == 2) {
        if (count < 3 || count > MAX_ZONE_POINTS) return 0;
        stagedVersion = (uint32_t)version;
        stagedCount = (uint8_t)count;
        memset(stagedReceived, 0, sizeof(stagedReceived));
        LOG_INFO("Geofence: reception entete zone version %lu (%u sommets)", version, count);
        return 0;
    }

    unsigned int index = 0;
    long x = 0, y = 0;
    if (sscanf(message, "FENCE1|P|%lu|%u|%ld|%ld", &version, &index, &x, &y) == 4) {
        if (stagedCount < 3 || (uint32_t)version != stagedVersion || index >= stagedCount) return 0;
        stagedPoints[index].x = (double)x;
        stagedPoints[index].y = (double)y;
        stagedReceived[index] = true;
        commitStagedZone();
    }
    return 0;
}

int32_t GeofenceModule::runOnce()
{
#if GEOFENCE_COORDINATOR
    if (zoneSendPending) {
        sendNextZonePacket();
        if (zoneSendPending) return 1000;
    }
#endif

#if !GEOFENCE_COORDINATOR
    // Même si une ancienne zone est sauvegardée, demander la version actuelle
    // au coordinateur au démarrage. En cas de perte de paquets, réessayer.
    if (!receivedZoneThisBoot &&
        (lastRequestMs == 0 || millis() - lastRequestMs >= REQUEST_INTERVAL_MS)) {
        requestZone();
    }
#endif

    if (!zone.valid()) {
        return 5000;
    }

    meshtastic_NodeInfoLite *node = nodeDB->getMeshNode(nodeDB->getNodeNum());
    if (!node || !nodeDB->hasValidPosition(node)) {
        LOG_INFO("Geofence: pas de position valide");
        return 5000;
    }

    const double lat = node->position.latitude_i * 1e-7;
    const double lon = node->position.longitude_i * 1e-7;
    const PointL93 position = wgs84ToL93(lat, lon);
    const FenceState state = monitor.update(zone, position);

    LOG_INFO("Geofence: %.6f,%.6f -> %.1f m du bord, etat %d",
             lat, lon, distanceToBorder(zone, position), (int)state);

    // Une notification uniquement lors d'une transition vers AVERTISSEMENT
    // ou ALERTE. Le retour à DANS_ZONE réarme une future notification.
    if (state != lastReportedState) {
        if (state == FenceState::AVERTISSEMENT || state == FenceState::ALERTE) {
            sendStateMessage(state);
        }
        lastReportedState = state;
    }

    return 5000;
}
