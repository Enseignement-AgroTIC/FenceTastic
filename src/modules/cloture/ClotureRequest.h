#pragma once
// Parser for the fence-distribution request posted by the configuration page. Pure C++, no Meshtastic dependency.
//
// Body: one "key=value" per line.
//   troupeau=<1..4294967295>
//   border=<metres, 1..1000>
//   interval=<seconds, 30..3600>
//   buzzer=<0|1>
//   members=<!hex8>,<!hex8>,...
//   points=<lat_e7>,<lon_e7>;<lat_e7>,<lon_e7>;...

#include "ClotureConfig.h"
#include "ClotureProtocol.h"
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace cloture
{

struct SendRequest {
    uint32_t troupeauId = 0;
    uint16_t borderM = CLOTURE_DEFAULT_BORDER_M;
    uint16_t statusIntervalS = CLOTURE_DEFAULT_STATUS_INTERVAL_S;
    bool buzzer = true;
    uint16_t nMembers = 0;
    uint32_t members[MAX_MEMBERS];
    uint16_t nPoints = 0;
    int32_t lat[MAX_POINTS];
    int32_t lon[MAX_POINTS];
};

namespace detail
{
inline bool parseUnsigned(const char *s, const char *end, int base, unsigned long long max, unsigned long long &out)
{
    if (s >= end)
        return false;
    char buf[24];
    size_t n = (size_t)(end - s);
    if (n >= sizeof(buf))
        return false;
    memcpy(buf, s, n);
    buf[n] = 0;
    char *stop = nullptr;
    errno = 0;
    out = strtoull(buf, &stop, base);
    return errno == 0 && stop && *stop == 0 && out <= max && buf[0] != '-';
}

inline bool parseSigned(const char *s, const char *end, long long min, long long max, long long &out)
{
    if (s >= end)
        return false;
    char buf[24];
    size_t n = (size_t)(end - s);
    if (n >= sizeof(buf))
        return false;
    memcpy(buf, s, n);
    buf[n] = 0;
    char *stop = nullptr;
    errno = 0;
    out = strtoll(buf, &stop, 10);
    return errno == 0 && stop && *stop == 0 && out >= min && out <= max;
}

inline bool parseMembers(const char *s, const char *end, SendRequest &r)
{
    r.nMembers = 0;
    while (s < end) {
        const char *comma = (const char *)memchr(s, ',', (size_t)(end - s));
        const char *itemEnd = comma ? comma : end;
        const char *p = s;
        if (p < itemEnd && *p == '!')
            p++;
        unsigned long long v;
        if (!parseUnsigned(p, itemEnd, 16, 0xFFFFFFFFull, v) || v == 0 || v == 0xFFFFFFFFull)
            return false;
        bool dup = false;
        for (size_t i = 0; i < r.nMembers; i++)
            dup |= r.members[i] == (uint32_t)v;
        if (!dup) {
            if (r.nMembers >= MAX_MEMBERS)
                return false;
            r.members[r.nMembers++] = (uint32_t)v;
        }
        s = comma ? comma + 1 : end;
    }
    return r.nMembers > 0;
}

inline bool parsePoints(const char *s, const char *end, SendRequest &r)
{
    r.nPoints = 0;
    while (s < end) {
        const char *semi = (const char *)memchr(s, ';', (size_t)(end - s));
        const char *itemEnd = semi ? semi : end;
        const char *comma = (const char *)memchr(s, ',', (size_t)(itemEnd - s));
        if (!comma || r.nPoints >= MAX_POINTS)
            return false;
        long long la, lo;
        if (!parseSigned(s, comma, -900000000LL, 900000000LL, la) ||
            !parseSigned(comma + 1, itemEnd, -1800000000LL, 1800000000LL, lo))
            return false;
        r.lat[r.nPoints] = (int32_t)la;
        r.lon[r.nPoints] = (int32_t)lo;
        r.nPoints++;
        s = semi ? semi + 1 : end;
    }
    // A closed ring repeats its first vertex at the end; the fence is closed implicitly.
    if (r.nPoints > 3 && r.lat[0] == r.lat[r.nPoints - 1] && r.lon[0] == r.lon[r.nPoints - 1])
        r.nPoints--;
    return r.nPoints >= 3;
}
} // namespace detail

// Returns nullptr on success, or a French message for the configuration page.
inline const char *parseSendRequest(const char *body, size_t len, SendRequest &r)
{
    r = SendRequest();
    bool haveTroupeau = false, haveMembers = false, havePoints = false;
    const char *s = body, *end = body + len;
    while (s < end) {
        const char *nl = (const char *)memchr(s, '\n', (size_t)(end - s));
        const char *lineEnd = nl ? nl : end;
        const char *e = lineEnd;
        if (e > s && e[-1] == '\r')
            e--;
        const char *eq = (const char *)memchr(s, '=', (size_t)(e - s));
        if (eq) {
            const size_t klen = (size_t)(eq - s);
            const char *v = eq + 1;
            unsigned long long u;
            if (klen == 8 && !memcmp(s, "troupeau", 8)) {
                if (!detail::parseUnsigned(v, e, 10, 0xFFFFFFFFull, u) || u == 0)
                    return "Numéro de troupeau invalide";
                r.troupeauId = (uint32_t)u;
                haveTroupeau = true;
            } else if (klen == 6 && !memcmp(s, "border", 6)) {
                if (!detail::parseUnsigned(v, e, 10, 1000, u) || u == 0)
                    return "Distance de bordure invalide (1 à 1000 m)";
                r.borderM = (uint16_t)u;
            } else if (klen == 8 && !memcmp(s, "interval", 8)) {
                if (!detail::parseUnsigned(v, e, 10, 3600, u) || u < 30)
                    return "Intervalle invalide (30 à 3600 s)";
                r.statusIntervalS = (uint16_t)u;
            } else if (klen == 6 && !memcmp(s, "buzzer", 6)) {
                r.buzzer = !(e > v && *v == '0');
            } else if (klen == 7 && !memcmp(s, "members", 7)) {
                if (!detail::parseMembers(v, e, r))
                    return "Liste de colliers invalide";
                haveMembers = true;
            } else if (klen == 6 && !memcmp(s, "points", 6)) {
                if (!detail::parsePoints(v, e, r))
                    return "Polygone invalide (3 à 250 sommets)";
                havePoints = true;
            }
        }
        s = nl ? nl + 1 : end;
    }
    if (!haveTroupeau)
        return "Numéro de troupeau manquant";
    if (!haveMembers)
        return "Aucun collier sélectionné";
    if (!havePoints)
        return "Polygone manquant";
    return nullptr;
}

} // namespace cloture
