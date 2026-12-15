// ============================================================================
// Geofence.cpp : la géométrie de la clôture et la décision d'alerte
// ============================================================================
//
// Fait le test si la position du collier est dans le polygone ou non : calcul
// de distance par rapport aux bords et déclenche l'alerte en fonction.
//
// Le fichier contient quatre outils, du plus simple au plus complexe :
//   pointInPolygon      dit si un point est dans le polygone (oui ou non)
//   distToSegment       distance entre un point et UN côté du polygone
//   distanceToBorder    distance entre un point et le bord le plus proche
//   FenceMonitor        la mémoire et les règles qui décident de l'état du
//                       collier (0, 1, 2 ou 3) à partir des trois premiers
//
// Tout est calculé en mètres (repère Lambert 93), donc les distances qu'on
// obtient sont directement des mètres, sans conversion.
// ============================================================================

#include "Geofence.h"   // déclarations : Polygon, PointL93, FenceState, FenceMonitor
#include <cmath>        // pour hypot (racine carrée de x² + y²)
#include <algorithm>    // pour min et max

// ============================================================================
// pointInPolygon : le point est il dans le polygone ?
// ============================================================================
// Méthode du "rayon" : on imagine une demi droite partant du point vers la
// droite (vers les x croissants) et on compte combien de côtés du polygone
// elle traverse. Si le nombre est impair, le point est dedans. S'il est
// pair, il est dehors. (Pense à une ficelle tirée depuis ton point jusqu'à
// l'infini : chaque fois qu'elle croise la clôture, tu changes de côté.)
bool pointInPolygon(const Polygon& poly, PointL93 p) {
    bool inside = false;                    // on part du principe "dehors"
    const size_t n = poly.pts.size();       // nombre de sommets

    // On parcourt tous les côtés du polygone. Un côté relie deux sommets
    // consécutifs : le sommet i et le sommet précédent j.
    // Au premier tour, j est le DERNIER sommet (n - 1) : c'est ce qui referme
    // le polygone en reliant le dernier sommet au premier.
    // À la fin de chaque tour, "j = i++" fait passer j sur l'ancien i et
    // avance i d'un cran.
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        const PointL93& a = poly.pts[i];
        const PointL93& b = poly.pts[j];

        // Le rayon traverse ce côté si DEUX conditions sont vraies :
        //
        // 1) Le côté passe de part et d'autre de la hauteur du point :
        //    un de ses bouts est au dessus de p.y, l'autre en dessous.
        //    (a.y > p.y) != (b.y > p.y)
        //    Cette condition garantit aussi que b.y est différent de a.y,
        //    donc la division plus bas ne peut jamais se faire par zéro.
        //
        // 2) Le point d'intersection est à DROITE du point, c'est à dire que
        //    le rayon part bien dans sa direction. On calcule le x du côté à
        //    la hauteur p.y, puis on compare avec p.x.
        if (((a.y > p.y) != (b.y > p.y)) &&
            (p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)) {
            inside = !inside;   // un côté traversé de plus : on change d'avis
        }
    }
    return inside;
}

// ============================================================================
// distToSegment : distance entre un point et UN côté (un segment [a, b])
// ============================================================================
// Idée : on cherche le point du segment le plus proche de p, puis on mesure
// la distance entre p et ce point. Le plus proche peut être au milieu du
// segment (si p est "en face") ou à une de ses extrémités (si p dépasse).
static double distToSegment(PointL93 p, PointL93 a, PointL93 b) {

    // Le vecteur qui va de a à b, et sa longueur au carré.
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;

    // t indique où tomber sur le segment quand on projette p dessus :
    //   t = 0 correspond à a, t = 1 correspond à b, entre les deux c'est le milieu.
    // Le calcul est un produit scalaire divisé par len2. Si len2 vaut 0, le
    // segment est réduit à un point (a et b identiques), donc on prend t = 0
    // pour ne pas diviser par zéro.
    double t = (len2 > 0.0) ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2 : 0.0;

    // On "coince" t entre 0 et 1. Sans ça, on mesurerait la distance à la
    // droite infinie qui prolonge le côté, alors qu'on veut le segment seul.
    t = std::max(0.0, std::min(1.0, t));

    // Le point du segment le plus proche de p.
    const double cx = a.x + t * dx, cy = a.y + t * dy;

    // Distance entre p et ce point (Pythagore).
    return std::hypot(p.x - cx, p.y - cy);
}

// ============================================================================
// distanceToBorder : distance entre un point et le bord du polygone (en m)
// ============================================================================
// On mesure la distance à chaque côté et on garde la plus petite.
// Le résultat est positif que le point soit dedans ou dehors : cette
// fonction ne dit pas de quel côté on est, c'est pointInPolygon qui le dit.
double distanceToBorder(const Polygon& poly, PointL93 p) {
    double best = 1e18;                     // valeur de départ énorme, pour que
                                            // n'importe quelle vraie distance soit plus petite
    const size_t n = poly.pts.size();

    // Même parcours des côtés que dans pointInPolygon (j est le précédent de i).
    for (size_t i = 0, j = n - 1; i < n; j = i++) {
        best = std::min(best, distToSegment(p, poly.pts[j], poly.pts[i]));
    }
    return best;
}

// ============================================================================
// FenceMonitor : la mémoire et les règles de décision
// ============================================================================
// Le moniteur retient trois choses entre deux positions :
//   state_     l'état actuel (INCONNU, DANS_ZONE, AVERTISSEMENT, ALERTE)
//   outCount_  combien de positions DEHORS de suite on vient de recevoir
//   inCount_   combien de positions DEDANS de suite on vient de recevoir
// C'est ce comptage qui évite de crier à l'alerte pour une seule position
// aberrante : le GNSS a une précision de quelques mètres et peut "sauter".

// Remet tout à zéro, comme au démarrage.
void FenceMonitor::reset() {
    outCount_ = inCount_ = 0;
    state_ = FenceState::INCONNU;
}

// Appelée à chaque nouvelle position valide. Met à jour l'état et le renvoie.
FenceState FenceMonitor::update(const Polygon& poly, PointL93 p) {

    // Cas 0 : pas de zone utilisable (fichier absent, moins de 3 sommets...).
    // On ne peut rien décider, donc l'état est INCONNU et le buzzer reste muet.
    if (!poly.valid()) {
        state_ = FenceState::INCONNU;
        return state_;
    }

    // On pose la question une seule fois : le point est il dans la zone ?
    const bool inside = pointInPolygon(poly, p);

    if (inside) {
        // ------------------------------------------------------------------
        // La position est DANS la zone
        // ------------------------------------------------------------------
        outCount_ = 0;      // la série de positions dehors est cassée
        inCount_++;         // une position dedans de plus à la suite

        // Si on est en ALERTE, on n'en sort pas tout de suite : il faut avoir
        // confirmIn_ positions dedans consécutives. Tant que ce n'est pas le
        // cas, on renvoie l'état tel quel (donc ALERTE) et on s'arrête là.
        // Sortie d'alerte seulement après plusieurs fixes dans la zone
        if (state_ == FenceState::ALERTE && inCount_ < confirmIn_) return state_;

        // Sinon, on regarde la distance au bord. Moins de warnDist_ mètres
        // (10 m par défaut) : AVERTISSEMENT. Plus loin : DANS_ZONE tranquille.
        state_ = (distanceToBorder(poly, p) < warnDist_) ? FenceState::AVERTISSEMENT
                                                         : FenceState::DANS_ZONE;
    } else {
        // ------------------------------------------------------------------
        // La position est HORS de la zone
        // ------------------------------------------------------------------
        inCount_ = 0;       // la série de positions dedans est cassée
        outCount_++;        // une position dehors de plus à la suite

        if (outCount_ >= confirmOut_) {
            // Assez de positions dehors de suite (3 par défaut) : sortie
            // confirmée, c'est l'ALERTE.
            state_ = FenceState::ALERTE;

        } else if (state_ != FenceState::ALERTE) {
            // Dehors mais pas encore confirmé : simple AVERTISSEMENT.
            // La condition "state_ != ALERTE" protège une alerte déjà en
            // cours : si le collier revient dedans une seule fois puis
            // ressort, on reste en ALERTE au lieu de redescendre à
            // AVERTISSEMENT, puisque le retour n'avait pas été confirmé.
            state_ = FenceState::AVERTISSEMENT; // hors zone mais pas encore confirmé
        }
    }
    return state_;
}
