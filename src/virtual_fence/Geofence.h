#pragma once
#include <vector>
#include <cstdint>
#include "Lambert93.h"

// Zone autorisée : polygone en mètres Lambert 93.
struct Polygon {
    std::vector<PointL93> pts;
    uint32_t version = 0;
    bool valid() const { return pts.size() >= 3; }
};

// Ray casting : vrai si le point est à l'intérieur du polygone.
bool pointInPolygon(const Polygon& poly, PointL93 p);

// Distance (m) du point au bord le plus proche du polygone.
double distanceToBorder(const Polygon& poly, PointL93 p);

enum class FenceState : uint8_t {
    INCONNU,       // pas de zone ou pas de fix fiable
    DANS_ZONE,
    AVERTISSEMENT, // dans la zone mais proche du bord
    ALERTE         // hors zone confirmée
};

// Chaîne de décision avec confirmation sur plusieurs fixes consécutifs,
// pour ne pas déclencher le buzzer sur une dérive ponctuelle du GNSS.
class FenceMonitor {
public:
    FenceMonitor(double warnDistM, int confirmOut, int confirmIn)
        : warnDist_(warnDistM), confirmOut_(confirmOut), confirmIn_(confirmIn) {}

    FenceState update(const Polygon& poly, PointL93 p);
    FenceState state() const { return state_; }
    void reset();

private:
    double warnDist_;
    int confirmOut_, confirmIn_;
    int outCount_ = 0, inCount_ = 0;
    FenceState state_ = FenceState::INCONNU;
};
