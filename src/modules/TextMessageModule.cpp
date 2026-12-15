#include "TextMessageModule.h"
#include "MeshService.h"
#include "MessageStore.h"
#include "NodeDB.h"
#include "PowerFSM.h"
#include "buzz.h"
#include "configuration.h"
#include "graphics/Screen.h"
#include "graphics/SharedUIDisplay.h"
#include "graphics/draw/MessageRenderer.h"
#include "main.h"
#include <cstring>
TextMessageModule *textMessageModule;

ProcessMessage TextMessageModule::handleReceived(const meshtastic_MeshPacket &mp)
{
#if defined(DEBUG_PORT) && !defined(DEBUG_MUTE)
    auto &p = mp.decoded;
    LOG_INFO("Received text msg from=0x%0x, id=0x%x, msg=%.*s", mp.from, mp.id, p.payload.size, p.payload.bytes);
#endif
    // add packet ID to the rolling list of packets
    textPacketList[textPacketListIndex] = mp.id;
    textPacketListIndex = (textPacketListIndex + 1) % TEXT_PACKET_LIST_SIZE;

    // Les trames FENCE1 servent à synchroniser le polygone. Elles sont
    // transmises aux observateurs (GeofenceModule), mais ne doivent pas
    // encombrer l'historique de conversation de l'utilisateur.
    const bool isFenceControl = mp.decoded.payload.size >= 7 &&
                                memcmp(mp.decoded.payload.bytes, "FENCE1|", 7) == 0;
    if (!isFenceControl) {
        devicestate.rx_text_message = mp;
        devicestate.has_rx_text_message = true;
        IF_SCREEN(
            // Guard against running in MeshtasticUI or with no screen
            if (config.display.displaymode != meshtastic_Config_DisplayConfig_DisplayMode_COLOR) {
                const StoredMessage &sm = messageStore.addFromPacket(mp);
                auto *display = screen ? screen->getDisplayDevice() : nullptr;
                graphics::MessageRenderer::handleNewMessage(display, sm, mp);
            })
        if (shouldWakeOnReceivedMessage()) {
            powerFSM.trigger(EVENT_RECEIVED_MSG);
        }
    }

    // Notify any observers (e.g. external modules that care about packets)
    notifyObservers(&mp);

    return ProcessMessage::CONTINUE; // Let others look at this message also if they want
}

bool TextMessageModule::wantPacket(const meshtastic_MeshPacket *p)
{
    return MeshService::isTextPayload(p);
}

bool TextMessageModule::recentlySeen(uint32_t id)
{
    for (size_t i = 0; i < TEXT_PACKET_LIST_SIZE; i++) {
        if (textPacketList[i] != 0 && textPacketList[i] == id) {
            return true;
        }
    }
    return false;
}
