#pragma once
#include "concurrency/OSThread.h"
#include "geo/Geofence.h"

class GeofenceModule : private concurrency::OSThread
{
  public:
    GeofenceModule();

  protected:
    virtual int32_t runOnce() override;

  private:
    Polygon zone;
    FenceMonitor monitor;
};

extern GeofenceModule *geofenceModule;
