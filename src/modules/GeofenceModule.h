#pragma once

#include "concurrency/OSThread.h"
#include "geo/Geofence.h"
#include "Observer.h"
#include "SinglePortModule.h"

// Définir GEOFENCE_COORDINATOR=1 uniquement sur le nœud qui détient
// la configuration initiale du polygone. Les autres nœuds la demandent
// et la mémorisent après réception.
#ifndef GEOFENCE_COORDINATOR
#define GEOFENCE_COORDINATOR 0
#endif

class GeofenceModule : public SinglePortModule,
                       private concurrency::OSThread,
                       public Observer<const meshtastic_MeshPacket *>
{
  public:
    GeofenceModule();

  protected:
    virtual int32_t runOnce() override;
    virtual int onNotify(const meshtastic_MeshPacket *packet) override;

  private:
    static constexpr uint8_t MAX_ZONE_POINTS = 20;
    static constexpr uint32_t REQUEST_INTERVAL_MS = 30000;

    Polygon zone;
    FenceMonitor monitor;
    FenceState lastReportedState = FenceState::INCONNU;
    uint32_t lastRequestMs = 0;
    bool receivedZoneThisBoot = false;
    bool zoneSendPending = false;
    uint8_t outgoingPointIndex = 0;
    uint32_t lastZonePacketMs = 0;

    // Réception temporaire du polygone : on ne remplace la zone active
    // que lorsque tous les sommets ont été reçus.
    PointL93 stagedPoints[MAX_ZONE_POINTS]{};
    bool stagedReceived[MAX_ZONE_POINTS]{};
    uint32_t stagedVersion = 0;
    uint8_t stagedCount = 0;

    void loadZone();
    void saveZone();
    void requestZone();
    void sendZone();
    void sendNextZonePacket();
    void sendText(const char *message, bool copyToPhone = false);
    void sendStateMessage(FenceState state);
    bool commitStagedZone();
};

extern GeofenceModule *geofenceModule;
