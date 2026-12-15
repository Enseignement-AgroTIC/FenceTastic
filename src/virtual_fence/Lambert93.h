#pragma once

// Conversion WGS84 (latitude, longitude en degrés) vers Lambert 93 (EPSG:2154, en mètres).
// Formules de la note technique IGN NTG_71, ellipsoïde GRS80.

struct PointL93 {
    double x;
    double y;
};

PointL93 wgs84ToL93(double latDeg, double lonDeg);
