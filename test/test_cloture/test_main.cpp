#include "TestUtil.h"
#include "modules/cloture/ClotureGeometry.h"
#include "modules/cloture/ClotureProtocol.h"
#include "modules/cloture/ClotureRequest.h"
#include <unity.h>

// Under test: cloture::FencePolygon::evaluate(), cloture::classify() and cloture::signedDistance() in
// src/modules/cloture/ClotureGeometry.h, and the encode/decode pairs in src/modules/cloture/ClotureProtocol.h.
//
// Why: every collar decides on its own whether the animal is inside the virtual fence and how far it is
// from the edge; a wrong side or a wrong distance makes the buzzer sound inside the pasture or stay silent
// outside it. The wire format is spoken between collars running different builds, so its byte layout and
// the header sanity checks (which size the reassembly buffer) are a contract, not an implementation detail.
// cloture::parseSendRequest() in src/modules/cloture/ClotureRequest.h is the only gate between the Wi-Fi page and
// the radio: it must reject anything the collars would choke on and normalise what the page legitimately sends.
//
// Regressions guarded: inverted ray-casting at vertices and concave notches, distance measured to vertices
// instead of edges, the BORDER hysteresis flapping at the threshold, a header whose blob length disagrees
// with its counts being accepted (out-of-bounds reassembly), the CRC drifting from standard CRC-32, a GeoJSON
// closing vertex being sent as an extra point, and broadcast/zero node ids or out-of-range values getting through.

using namespace cloture;

// Square of ~111 m x ~111 m at the equator: 0.001 deg = 10000 units of 1e-7 deg.
static const int32_t SQ_LAT[] = {0, 0, 10000, 10000};
static const int32_t SQ_LON[] = {0, 10000, 10000, 0};

// U-shaped (concave) pasture: the notch between x=4000..6000 above y=3000 is outside.
static const int32_t U_LAT[] = {0, 0, 10000, 10000, 3000, 3000, 10000, 10000};
static const int32_t U_LON[] = {0, 10000, 10000, 6000, 6000, 4000, 4000, 0};

static void test_square_centreInsideWithEdgeDistance()
{
    FencePolygon p;
    TEST_ASSERT_TRUE(p.set(SQ_LAT, SQ_LON, 4));
    Evaluation e = p.evaluate(5000, 5000);
    TEST_ASSERT_TRUE(e.inside);
    // Centre is half a side (~55.6 m) from every edge.
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 55.6f, e.distanceM);
}

static void test_square_outsidePointDistanceToEdgeNotVertex()
{
    FencePolygon p;
    p.set(SQ_LAT, SQ_LON, 4);
    // 0.0002 deg (~22.2 m) east of the east edge, level with its middle: nearest feature is the edge.
    Evaluation e = p.evaluate(5000, 12000);
    TEST_ASSERT_FALSE(e.inside);
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 22.2f, e.distanceM);
    TEST_ASSERT_EQUAL_INT16(-22, signedDistance(e));
}

static void test_square_rayThroughVertexCountsOnce()
{
    FencePolygon p;
    p.set(SQ_LAT, SQ_LON, 4);
    // Same latitude as the bottom vertices: a naive crossing count would see two crossings.
    TEST_ASSERT_FALSE(p.evaluate(0, -5000).inside);
    TEST_ASSERT_TRUE(p.evaluate(1, 5000).inside);
}

static void test_concave_notchIsOutside()
{
    FencePolygon p;
    TEST_ASSERT_TRUE(p.set(U_LAT, U_LON, 8));
    TEST_ASSERT_FALSE(p.evaluate(8000, 5000).inside);
    TEST_ASSERT_TRUE(p.evaluate(8000, 2000).inside);
    TEST_ASSERT_TRUE(p.evaluate(8000, 8000).inside);
    TEST_ASSERT_TRUE(p.evaluate(1000, 5000).inside);
}

static void test_orientation_doesNotMatter()
{
    const int32_t lat[] = {10000, 10000, 0, 0};
    const int32_t lon[] = {0, 10000, 10000, 0};
    FencePolygon p;
    p.set(lat, lon, 4);
    TEST_ASSERT_TRUE(p.evaluate(5000, 5000).inside);
    TEST_ASSERT_FLOAT_WITHIN(150.0f, 12350.0f, p.areaM2());
}

static void test_highLatitude_longitudeIsShrunk()
{
    // At 60 deg N a degree of longitude is half a degree of latitude.
    const int32_t base = 600000000;
    const int32_t lat[] = {base, base, base + 10000, base + 10000};
    const int32_t lon[] = {0, 20000, 20000, 0};
    FencePolygon p;
    p.set(lat, lon, 4);
    // Point 0.0002 deg of longitude east of the east edge: ~11.1 m, not ~22.2 m.
    Evaluation e = p.evaluate(base + 5000, 22000);
    TEST_ASSERT_FALSE(e.inside);
    TEST_ASSERT_FLOAT_WITHIN(0.3f, 11.1f, e.distanceM);
}

static void test_degeneratePolygonRejected()
{
    const int32_t lat[] = {0, 0, 0};
    const int32_t lon[] = {0, 5000, 10000};
    FencePolygon p;
    TEST_ASSERT_FALSE(p.set(lat, lon, 3));
    TEST_ASSERT_FALSE(p.valid());
    TEST_ASSERT_FALSE(p.set(SQ_LAT, SQ_LON, 2));
}

static void test_classify_zonesAndHysteresis()
{
    Evaluation e;
    e.inside = false;
    e.distanceM = 1;
    TEST_ASSERT_EQUAL(Zone::OUTSIDE, classify(e, 20, Zone::INSIDE));
    e.inside = true;
    e.distanceM = 10;
    TEST_ASSERT_EQUAL(Zone::BORDER, classify(e, 20, Zone::INSIDE));
    e.distanceM = 21; // inside the hysteresis band: stays BORDER only when coming from BORDER
    TEST_ASSERT_EQUAL(Zone::BORDER, classify(e, 20, Zone::BORDER));
    TEST_ASSERT_EQUAL(Zone::INSIDE, classify(e, 20, Zone::INSIDE));
    e.distanceM = 24;
    TEST_ASSERT_EQUAL(Zone::INSIDE, classify(e, 20, Zone::BORDER));
}

static void test_crc32_matchesStandardCheckValue()
{
    const char *s = "123456789";
    TEST_ASSERT_EQUAL_HEX32(0xCBF43926, crc32((const uint8_t *)s, 9));
}

static void test_header_roundTripAndSizeChecks()
{
    Header h;
    h.troupeauId = 42;
    h.polyVersion = 1761700000;
    h.nMembers = 3;
    h.nPoints = 5;
    h.blobLen = 3 * 4 + 5 * 8;
    h.chunkCount = chunkCountFor(h.blobLen);
    h.borderM = 20;
    h.statusIntervalS = 300;
    h.flags = FLAG_BUZZER;
    h.blobCrc = 0xDEADBEEF;
    uint8_t buf[64];
    size_t n = encodeHeader(h, buf, sizeof(buf));
    TEST_ASSERT_EQUAL(27, n);
    MsgType t;
    TEST_ASSERT_TRUE(peekType(buf, n, t));
    TEST_ASSERT_EQUAL(MsgType::HEADER, t);
    Header d;
    TEST_ASSERT_TRUE(decodeHeader(buf, n, d));
    TEST_ASSERT_EQUAL_UINT32(h.polyVersion, d.polyVersion);
    TEST_ASSERT_EQUAL_UINT16(300, d.statusIntervalS);
    TEST_ASSERT_EQUAL_HEX32(0xDEADBEEF, d.blobCrc);

    // A blob length that disagrees with the counts would size the reassembly buffer wrongly.
    h.blobLen += 1;
    n = encodeHeader(h, buf, sizeof(buf));
    TEST_ASSERT_FALSE(decodeHeader(buf, n, d));
    h.blobLen -= 1;
    h.nMembers = 0;
    h.blobLen = 5 * 8;
    h.chunkCount = chunkCountFor(h.blobLen);
    n = encodeHeader(h, buf, sizeof(buf));
    TEST_ASSERT_FALSE(decodeHeader(buf, n, d));
    TEST_ASSERT_FALSE(decodeHeader(buf, 10, d));
}

static void test_blob_roundTripThroughChunks()
{
    uint32_t members[] = {0x11223344, 0xaabbccdd};
    int32_t lat[MAX_POINTS], lon[MAX_POINTS];
    for (size_t i = 0; i < 40; i++) {
        lat[i] = 436000000 + (int32_t)i * 37;
        lon[i] = 43000000 - (int32_t)i * 53;
    }
    static uint8_t blob[MAX_BLOB];
    size_t len = encodeBlob(members, 2, lat, lon, 40, blob, sizeof(blob));
    TEST_ASSERT_EQUAL(2 * 4 + 40 * 8, len);
    uint8_t chunks = chunkCountFor(len);
    TEST_ASSERT_EQUAL(2, chunks);

    static uint8_t rebuilt[MAX_BLOB];
    for (uint8_t i = 0; i < chunks; i++) {
        uint8_t pkt[240];
        size_t off = (size_t)i * CHUNK_DATA;
        size_t n = (len - off) < CHUNK_DATA ? (len - off) : CHUNK_DATA;
        size_t pl = encodeChunk(7, 9, i, blob + off, n, pkt, sizeof(pkt));
        TEST_ASSERT_TRUE(pl <= 200); // leaves room for PKI overhead inside the 233-byte payload
        ChunkRef c;
        TEST_ASSERT_TRUE(decodeChunk(pkt, pl, c));
        TEST_ASSERT_EQUAL(i, c.index);
        memcpy(rebuilt + off, c.data, c.len);
    }
    Header h;
    h.nMembers = 2;
    h.nPoints = 40;
    h.blobLen = len;
    uint32_t m[2];
    int32_t la[40], lo[40];
    TEST_ASSERT_TRUE(decodeBlob(rebuilt, h, m, la, lo));
    TEST_ASSERT_EQUAL_HEX32(0xaabbccdd, m[1]);
    TEST_ASSERT_EQUAL_INT32(lat[39], la[39]);
    TEST_ASSERT_EQUAL_INT32(lon[39], lo[39]);
    TEST_ASSERT_EQUAL_HEX32(crc32(blob, len), crc32(rebuilt, len));
}

static void test_status_roundTripKeepsNegativeValues()
{
    Status s;
    s.troupeauId = 5;
    s.polyVersion = 77;
    s.numberColar = 12;
    s.latI = -12345678;
    s.lonI = 43567890;
    s.time = 1761700000;
    s.zone = Zone::OUTSIDE;
    s.distM = -35;
    s.batteryPct = 81;
    s.sats = 9;
    s.flags = STATUS_FLAG_ALARM;
    uint8_t buf[64];
    size_t n = encodeStatus(s, buf, sizeof(buf));
    TEST_ASSERT_EQUAL(30, n);
    Status d;
    TEST_ASSERT_TRUE(decodeStatus(buf, n, d));
    TEST_ASSERT_EQUAL_INT32(-12345678, d.latI);
    TEST_ASSERT_EQUAL_INT16(-35, d.distM);
    TEST_ASSERT_EQUAL(Zone::OUTSIDE, d.zone);
    TEST_ASSERT_EQUAL_UINT16(12, d.numberColar);
    TEST_ASSERT_FALSE(decodeStatus(buf, n - 1, d));
}

static void test_ack_roundTrip()
{
    Ack a;
    a.troupeauId = 3;
    a.polyVersion = 4;
    a.result = AckResult::MISSING;
    a.missing = 0x00000005;
    uint8_t buf[32];
    size_t n = encodeAck(a, buf, sizeof(buf));
    Ack d;
    TEST_ASSERT_TRUE(decodeAck(buf, n, d));
    TEST_ASSERT_EQUAL(AckResult::MISSING, d.result);
    TEST_ASSERT_EQUAL_HEX32(5, d.missing);
}

static void test_foreignPayloadIgnored()
{
    const uint8_t text[] = {'h', 'e', 'l', 'l', 'o'};
    MsgType t;
    TEST_ASSERT_FALSE(peekType(text, sizeof(text), t));
    TEST_ASSERT_FALSE(peekType(text, 1, t));
}

static SendRequest req; // large: keep off the stack

static void test_parseSendRequest_validBodyWithCrlfAndClosedRing()
{
    const char *body = "troupeau=42\r\nborder=25\r\ninterval=300\r\nbuzzer=0\r\n"
                       "members=!a1b2c3d4,00000002,!a1b2c3d4\r\n"
                       "points=436100000,43500000;436100000,43600000;436200000,43600000;436100000,43500000\r\n";
    TEST_ASSERT_NULL(parseSendRequest(body, strlen(body), req));
    TEST_ASSERT_EQUAL_UINT32(42, req.troupeauId);
    TEST_ASSERT_EQUAL_UINT16(25, req.borderM);
    TEST_ASSERT_EQUAL_UINT16(300, req.statusIntervalS);
    TEST_ASSERT_FALSE(req.buzzer);
    TEST_ASSERT_EQUAL_UINT16(2, req.nMembers); // duplicate dropped
    TEST_ASSERT_EQUAL_HEX32(0xa1b2c3d4, req.members[0]);
    TEST_ASSERT_EQUAL_HEX32(2, req.members[1]);
    TEST_ASSERT_EQUAL_UINT16(3, req.nPoints); // closing vertex dropped
    TEST_ASSERT_EQUAL_INT32(43600000, req.lon[2]);
}

static void test_parseSendRequest_negativeCoordinatesAccepted()
{
    const char *body = "troupeau=1\nmembers=!00000001\npoints=-336100000,-703500000;-336100000,-703400000;-336000000,-703400000";
    TEST_ASSERT_NULL(parseSendRequest(body, strlen(body), req));
    TEST_ASSERT_EQUAL_INT32(-336100000, req.lat[0]);
    TEST_ASSERT_EQUAL_INT32(-703400000, req.lon[1]);
    TEST_ASSERT_EQUAL_UINT16(CLOTURE_DEFAULT_BORDER_M, req.borderM);
    TEST_ASSERT_TRUE(req.buzzer);
}

static void test_parseSendRequest_rejectsBadInput()
{
    const char *pts = "points=1,1;1,2;2,2\n";
    char body[256];
    snprintf(body, sizeof(body), "troupeau=0\nmembers=!00000001\n%s", pts);
    TEST_ASSERT_NOT_NULL(parseSendRequest(body, strlen(body), req));
    snprintf(body, sizeof(body), "troupeau=5\nmembers=!ffffffff\n%s", pts); // broadcast address
    TEST_ASSERT_NOT_NULL(parseSendRequest(body, strlen(body), req));
    snprintf(body, sizeof(body), "troupeau=5\nmembers=!00000001\nborder=0\n%s", pts);
    TEST_ASSERT_NOT_NULL(parseSendRequest(body, strlen(body), req));
    snprintf(body, sizeof(body), "troupeau=5\nmembers=!00000001\ninterval=10\n%s", pts);
    TEST_ASSERT_NOT_NULL(parseSendRequest(body, strlen(body), req));
    snprintf(body, sizeof(body), "troupeau=5\nmembers=!00000001\npoints=1,1;1,2\n");
    TEST_ASSERT_NOT_NULL(parseSendRequest(body, strlen(body), req));
    snprintf(body, sizeof(body), "troupeau=5\nmembers=!00000001\npoints=950000000,1;1,2;2,2\n"); // latitude > 90
    TEST_ASSERT_NOT_NULL(parseSendRequest(body, strlen(body), req));
    snprintf(body, sizeof(body), "troupeau=5\n%s", pts);
    TEST_ASSERT_NOT_NULL(parseSendRequest(body, strlen(body), req));
    snprintf(body, sizeof(body), "troupeau=5\nmembers=!0000zz01\n%s", pts);
    TEST_ASSERT_NOT_NULL(parseSendRequest(body, strlen(body), req));
}

void setUp(void) {}

void tearDown(void) {}

extern "C" {
void setup()
{
    initializeTestEnvironment();
    UNITY_BEGIN();
    RUN_TEST(test_square_centreInsideWithEdgeDistance);
    RUN_TEST(test_square_outsidePointDistanceToEdgeNotVertex);
    RUN_TEST(test_square_rayThroughVertexCountsOnce);
    RUN_TEST(test_concave_notchIsOutside);
    RUN_TEST(test_orientation_doesNotMatter);
    RUN_TEST(test_highLatitude_longitudeIsShrunk);
    RUN_TEST(test_degeneratePolygonRejected);
    RUN_TEST(test_classify_zonesAndHysteresis);
    RUN_TEST(test_crc32_matchesStandardCheckValue);
    RUN_TEST(test_header_roundTripAndSizeChecks);
    RUN_TEST(test_blob_roundTripThroughChunks);
    RUN_TEST(test_status_roundTripKeepsNegativeValues);
    RUN_TEST(test_ack_roundTrip);
    RUN_TEST(test_foreignPayloadIgnored);
    RUN_TEST(test_parseSendRequest_validBodyWithCrlfAndClosedRing);
    RUN_TEST(test_parseSendRequest_negativeCoordinatesAccepted);
    RUN_TEST(test_parseSendRequest_rejectsBadInput);
    exit(UNITY_END());
}

void loop() {}
}
