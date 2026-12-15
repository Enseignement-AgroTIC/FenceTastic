#include "configuration.h"
#include "GeofenceModule.h"
#include "NodeDB.h"

GeofenceModule *geofenceModule;

GeofenceModule::GeofenceModule() : concurrency::OSThread("Geofence"), monitor(10.0, 3, 3)
{
    // Zone en mètres Lambert 93 (copiée de ton zone.json)
    zone.version = 2;
    zone.pts.push_back({769185, 6280392});
    zone.pts.push_back({769235, 6280392});
    zone.pts.push_back({769235, 6280442});
    zone.pts.push_back({769185, 6280442});
}

int32_t GeofenceModule::runOnce()
{
    meshtastic_NodeInfoLite *node = nodeDB->getMeshNode(nodeDB->getNodeNum());
    if (!node || !nodeDB->hasValidPosition(node)) {
        LOG_INFO("Geofence: pas de position valide");
        return 5000;
    }

    double lat = node->position.latitude_i * 1e-7;
    double lon = node->position.longitude_i * 1e-7;

    PointL93 p = wgs84ToL93(lat, lon);
    FenceState s = monitor.update(zone, p);

    LOG_INFO("Geofence: %.6f,%.6f -> %.1f m du bord, etat %d", lat, lon, distanceToBorder(zone, p), (int)s);
    return 5000;
}
