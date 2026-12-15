#pragma once

#include "configuration.h"

#if !MESHTASTIC_EXCLUDE_CLOTURE

#include "ClotureBuzzer.h"
#include "ClotureConfig.h"
#include "ClotureGeometry.h"
#include "ClotureProtocol.h"
#include "ClotureRequest.h"
#include "ClotureStore.h"
#include "Observer.h"
#include "SinglePortModule.h"
#include "concurrency/OSThread.h"

namespace cloture
{
class ConfigPortal;

enum class MemberSendState : uint8_t { PENDING, PARTIAL, OK, FAILED };

struct MemberProgress {
    NodeNum num = 0;
    MemberSendState state = MemberSendState::PENDING;
    uint32_t missing = 0; // chunks the collar reported missing
    bool needHeader = false;
    uint32_t needMask = 0; // chunks still to send to this collar by unicast
};

struct PeerStatus {
    NodeNum num = 0;
    Status status;
    uint32_t rxMs = 0;
    float snr = 0;
};

constexpr size_t MAX_PEERS = 64;
} // namespace cloture

// Virtual fence: keeps the collar's fence, judges its position, sounds the buzzer, shares status on the mesh,
// and in configuration mode distributes a new fence to the herd.
class ClotureModule : public SinglePortModule, public Observable<const UIFrameEvent *>, private concurrency::OSThread
{
  public:
    ClotureModule();

    // Read by the configuration page (same thread as the module).
    const cloture::FenceConfig &fence() const { return *cfg; }
    cloture::Zone zone() const { return confirmedZone; }
    int16_t distanceM() const { return lastDistM; }
    bool hasFix() const { return fixValid; }
    bool configMode() const;
    const cloture::PeerStatus *peers(size_t &n) const
    {
        n = peerCount;
        return peerList;
    }
    bool jobActive() const { return job.active; }
    uint32_t jobVersion() const { return job.h.polyVersion; }
    uint32_t jobTroupeau() const { return job.h.troupeauId; }
    uint8_t jobRound() const { return job.round; }
    const cloture::MemberProgress *jobMembers(size_t &n) const
    {
        n = job.nMembers;
        return job.members;
    }

    bool startSend(const cloture::SendRequest &req, const char *&error);
    void discover();

  protected:
    ProcessMessage handleReceived(const meshtastic_MeshPacket &mp) override;
    int32_t runOnce() override;
    Observable<const UIFrameEvent *> *getUIFrameObservable() override { return this; }
#if HAS_SCREEN
    bool wantUIFrame() override { return true; }
    void drawFrame(OLEDDisplay *display, OLEDDisplayUiState *state, int16_t x, int16_t y) override;
#endif

  private:
    struct Assembly {
        bool active = false;
        NodeNum from = 0;
        cloture::Header h;
        uint32_t have = 0;
        uint32_t lastRxMs = 0;
        uint32_t startedMs = 0;
        uint8_t nacks = 0;
        bool nackPending = false;
    };

    struct SendJob {
        bool active = false;
        cloture::Header h;
        size_t nMembers = 0;
        cloture::MemberProgress members[cloture::MAX_MEMBERS];
        bool bcastHeader = false;
        uint32_t bcastMask = 0;
        uint8_t round = 0;
        uint32_t roundWaitStartMs = 0;
        bool waiting = false;
        uint32_t lastSendMs = 0;
    };

    void handleHeader(const meshtastic_MeshPacket &mp, const uint8_t *p, size_t n);
    void handleChunk(const meshtastic_MeshPacket &mp, const uint8_t *p, size_t n);
    void handleAck(const meshtastic_MeshPacket &mp, const uint8_t *p, size_t n);
    void handleStatus(const meshtastic_MeshPacket &mp, const uint8_t *p, size_t n);
    void finishAssembly();
    void checkAssemblyTimeout();
    bool applyFence(const cloture::Header &h, const uint32_t *members, const int32_t *lat, const int32_t *lon);
    void sendAck(NodeNum to, const cloture::Header &h, cloture::AckResult r, uint32_t missing);

    void evaluatePosition();
    void soundAlarm();
    void sendStatus();
    void scheduleStatus(uint32_t delayMs);
    void recordPeer(NodeNum from, const cloture::Status &s, float snr);
    void serviceJob();
    void sendJobPacket(NodeNum to, int chunk);
    void markMember(NodeNum num, cloture::MemberSendState s, uint32_t missing = 0);
    void sendPayload(const uint8_t *buf, size_t n, NodeNum to, bool wantAck);
    void requestRedraw();

    cloture::FenceConfig *cfg;
    cloture::FencePolygon *polygon;
    cloture::Buzzer *buzzer;
    cloture::ConfigPortal *portal = nullptr;

    Assembly asmState;
    SendJob job;
    cloture::PeerStatus peerList[cloture::MAX_PEERS];
    size_t peerCount = 0;

    cloture::Zone rawZone = cloture::Zone::NO_POLYGON;
    cloture::Zone confirmedZone = cloture::Zone::NO_POLYGON;
    uint8_t zoneStreak = 0;
    int16_t lastDistM = 0;
    bool fixValid = false;
    uint32_t lastFixTime = 0;
    uint32_t lastFixSeenMs = 0;
    uint32_t lastAlarmMs = 0;
    uint32_t lastStatusMs = 0;
    uint32_t nextStatusMs = 0;
    bool statusScheduled = false;
    uint32_t lastAckSentMs = 0;
    uint32_t lastAckVersion = 0;
    uint32_t lastPositionPollMs = 0;
};

extern ClotureModule *clotureModule;

// Called right after the saved config is loaded and before Bluetooth starts.
void clotureEarlyBoot();

#endif
