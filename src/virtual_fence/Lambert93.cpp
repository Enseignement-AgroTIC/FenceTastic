#include "Lambert93.h"
#include <cmath>

// Fait la conversion des coordonnées de position de degrés (WGS84) vers des mètres (Lambert93)
// Constantes de la projection Lambert 93 (IGN, NTG_71)
static const double E      = 0.0818191910428158;   // première excentricité GRS80
static const double N_EXP  = 0.7256077650532670;   // exposant de la projection
static const double C      = 11754255.426096;      // constante de la projection
static const double XS     = 700000.0;             // X du pôle
static const double YS     = 12655612.049876;      // Y du pôle
static const double LON0   = 3.0 * M_PI / 180.0;   // méridien central

PointL93 wgs84ToL93(double latDeg, double lonDeg) {
    const double phi = latDeg * M_PI / 180.0;
    const double lam = lonDeg * M_PI / 180.0;

    // Latitude isométrique
    const double L = std::log(std::tan(M_PI / 4.0 + phi / 2.0))
                   - (E / 2.0) * std::log((1.0 + E * std::sin(phi)) / (1.0 - E * std::sin(phi)));

    const double R     = C * std::exp(-N_EXP * L);
    const double gamma = N_EXP * (lam - LON0);

    PointL93 p;
    p.x = XS + R * std::sin(gamma);
    p.y = YS - R * std::cos(gamma);
    return p;
}
