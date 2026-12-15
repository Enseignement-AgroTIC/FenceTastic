#pragma once

#include "ClotureProtocol.h"
#include <cstddef>
#include <cstdint>

namespace cloture
{

// The herd and fence this collar currently obeys, persisted in flash.
struct FenceConfig {
    uint32_t troupeauId = 0;
    uint32_t polyVersion = 0;
    uint16_t borderM = 0;
    uint16_t statusIntervalS = 0;
    uint8_t flags = 0;
    uint16_t nMembers = 0;
    uint16_t nPoints = 0;
    uint32_t members[MAX_MEMBERS];
    int32_t lat[MAX_POINTS];
    int32_t lon[MAX_POINTS];

    bool hasFence() const { return nPoints >= 3; }
    bool isMember(uint32_t node) const
    {
        for (size_t i = 0; i < nMembers; i++)
            if (members[i] == node)
                return true;
        return false;
    }
};

// scratch must hold MAX_BLOB bytes; it is clobbered.
bool loadFence(FenceConfig &cfg, uint8_t *scratch);
bool saveFence(const FenceConfig &cfg, uint8_t *scratch);

} // namespace cloture
