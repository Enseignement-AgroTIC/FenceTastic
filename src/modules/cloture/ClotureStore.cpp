#include "configuration.h"

#if !MESHTASTIC_EXCLUDE_CLOTURE

#include "ClotureStore.h"
#include "FSCommon.h"
#include "SPILock.h"
#include "SafeFile.h"

namespace cloture
{

static const char *FENCE_FILE = "/prefs/cloture.dat";
static const uint8_t FILE_MAGIC[4] = {'C', 'L', 'O', '1'};

// File = magic, then the same record as a HEADER message, then the blob it describes.
bool saveFence(const FenceConfig &cfg, uint8_t *fileBlob)
{
#ifdef FSCom
    size_t blobLen = encodeBlob(cfg.members, cfg.nMembers, cfg.lat, cfg.lon, cfg.nPoints, fileBlob, MAX_BLOB);
    if (!blobLen)
        return false;
    Header h;
    h.troupeauId = cfg.troupeauId;
    h.polyVersion = cfg.polyVersion;
    h.blobLen = blobLen;
    h.nMembers = cfg.nMembers;
    h.nPoints = cfg.nPoints;
    h.chunkCount = chunkCountFor(blobLen);
    h.borderM = cfg.borderM;
    h.statusIntervalS = cfg.statusIntervalS;
    h.flags = cfg.flags;
    h.blobCrc = crc32(fileBlob, blobLen);
    uint8_t hdr[48];
    size_t hdrLen = encodeHeader(h, hdr, sizeof(hdr));

    auto file = SafeFile(FENCE_FILE, true);
    file.write(FILE_MAGIC, sizeof(FILE_MAGIC));
    file.write((uint8_t)hdrLen);
    file.write(hdr, hdrLen);
    file.write(fileBlob, blobLen);
    if (!file.close()) {
        LOG_WARN("Cloture: can't write %s", FENCE_FILE);
        return false;
    }
    LOG_INFO("Cloture: fence saved, troupeau %u version %u, %u points", cfg.troupeauId, cfg.polyVersion, cfg.nPoints);
    return true;
#else
    return false;
#endif
}

bool loadFence(FenceConfig &cfg, uint8_t *fileBlob)
{
#ifdef FSCom
    uint8_t magic[4] = {0};
    uint8_t hdr[48];
    uint8_t hdrLen = 0;
    Header h;
    bool ok = false;

    spiLock->lock();
    auto file = FSCom.open(FENCE_FILE, FILE_O_READ);
    if (file) {
        ok = file.read(magic, 4) == 4 && memcmp(magic, FILE_MAGIC, 4) == 0 && file.read(&hdrLen, 1) == 1 &&
             hdrLen <= sizeof(hdr) && file.read(hdr, hdrLen) == hdrLen && decodeHeader(hdr, hdrLen, h) &&
             file.read(fileBlob, h.blobLen) == h.blobLen;
        file.close();
    }
    spiLock->unlock();

    if (!ok || crc32(fileBlob, h.blobLen) != h.blobCrc || !decodeBlob(fileBlob, h, cfg.members, cfg.lat, cfg.lon)) {
        LOG_INFO("Cloture: no stored fence");
        cfg.nPoints = 0;
        cfg.nMembers = 0;
        return false;
    }
    cfg.troupeauId = h.troupeauId;
    cfg.polyVersion = h.polyVersion;
    cfg.borderM = h.borderM;
    cfg.statusIntervalS = h.statusIntervalS;
    cfg.flags = h.flags;
    cfg.nMembers = h.nMembers;
    cfg.nPoints = h.nPoints;
    LOG_INFO("Cloture: fence loaded, troupeau %u version %u, %u points, %u collars", cfg.troupeauId, cfg.polyVersion, cfg.nPoints,
             cfg.nMembers);
    return true;
#else
    return false;
#endif
}

} // namespace cloture

#endif
