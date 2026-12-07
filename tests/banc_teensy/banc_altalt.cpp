// Monture alt-alt (type 3, :BMl#) : axe 1 horizontal nord-sud, axe 2 perpendiculaire.
// La direction reelle du tube est tiree des pas reellement emis (STEP/DIR), puis
// comparee a l'etoile calculee ici, par des formules independantes du firmware.
//   - conversions aller-retour, reponses :GM# :BM# :GU# :GA# :GZ#
//   - GoTo dans toutes les directions puis suivi
//   - passage au zenith (trou d'une alt-az, sans difficulte en alt-alt)
//   - GoTo en hauteur/azimut (:Sa/:Sz/:MA#, NINA/ASCOM)
//   - refus sous l'horizon et dans le trou des points nord et sud de l'horizon
//   - parking au zenith
// :GA#/:GZ# passent par l'AD en secondes entieres (15") : tolerance 20".
// Compile aussi pour le Mega (-DBANC_MEGA, voir banc.h) : tolerances plus larges
// (flottant 32 bits, synchro a une etoile).
#include "banc.h"
#ifdef BANC_MEGA
#define ideal_rd2aa_at rd2aa_at
#define TOL_SEC 30.0
#else
#define TOL_SEC 5.0
#endif

static int echecs = 0;
#define VERIF(c, ...) do { if (c) printf("  ok    "); else { printf("  ECHEC "); echecs++; } printf(__VA_ARGS__); printf("\n"); } while (0)

static const double LAT = 45.0, LON = 5.0;
static long offAz = 0, offAlt = 0;

// Vecteur (nord, est, haut) d'une hauteur / d'un azimut (deg).
static V3 hzVec(double alt, double az) {
  double h = alt * DEG_TO_RAD, z = az * DEG_TO_RAD;
  return { cos(h) * cos(z), cos(h) * sin(z), sin(h) };
}
// Etoile (AD h, dec deg) -> (nord, est, haut) maintenant, sans refraction.
static V3 etoileVec(double ra, double dec) {
  double H = (lst() - ra) * 15.0 * DEG_TO_RAD, d = dec * DEG_TO_RAD, l = LAT * DEG_TO_RAD;
  return { sin(d) * cos(l) - cos(d) * cos(H) * sin(l), -cos(d) * sin(H), sin(d) * sin(l) + cos(d) * cos(l) * cos(H) };
}
// Hauteur, azimut -> AD (h), dec (deg) maintenant.
static void hz2rd(double alt, double az, double* ra, double* dec) {
  V3 v = hzVec(alt, az);
  double l = LAT * DEG_TO_RAD;
  double sd = v.x * cos(l) + v.z * sin(l);
  double x = v.z * cos(l) - v.x * sin(l);       // composante vers l'equateur au meridien
  *dec = asin(sd) * RAD_TO_DEG;
  double H = atan2(-v.y, x) * RAD_TO_DEG;
  double r = lst() - H / 15.0;
  while (r < 0) r += 24.0;
  while (r >= 24.0) r -= 24.0;
  *ra = r;
}
// Direction reelle du tube d'apres les pas emis : axe 1 = a (+ ouest), axe 2 = e (+ nord).
static V3 tubeVec() {
  double a = (double)(g_phys.az + offAz) / AZ_PPD * DEG_TO_RAD;
  double e = (double)(g_phys.alt + offAlt) / ALT_PPD * DEG_TO_RAD;
  return { sin(e), -cos(e) * sin(a), cos(e) * cos(a) };
}
static double hauteur(V3 v) { return asin(v.z) * RAD_TO_DEG; }
static double azimut(V3 v) { double z = atan2(v.y, v.x) * RAD_TO_DEG; return z < 0 ? z + 360 : z; }

static double lxAngle(const std::string& s) {   // "+DD*MM:SS#" ou "DDD*MM:SS#"
  int sg = (s[0] == '-') ? -1 : 1;
  const char* p = s.c_str(); if (*p == '+' || *p == '-') p++;
  int d = 0, m = 0, x = 0; sscanf(p, "%d*%d:%d", &d, &m, &x);
  return sg * (d + m / 60.0 + x / 3600.0);
}

// Envoie la cible et la remplace par ce que la monture a recu (arrondi a la seconde).
static void cible(double& ra, double& dec) {
  long rs = lround(ra * 3600.0) % 86400L, ds = lround(fabs(dec) * 3600.0);
  ra = rs / 3600.0; dec = (dec < 0 ? -ds : ds) / 3600.0;
  char b[40];
  snprintf(b, sizeof b, ":Sr%02ld:%02ld:%02ld#", rs / 3600, (rs / 60) % 60, rs % 60); cmd(b);
  snprintf(b, sizeof b, ":Sd%c%02ld*%02ld:%02ld#", dec < 0 ? '-' : '+', ds / 3600, (ds / 60) % 60, ds % 60); cmd(b);
}

int main() {
  bancSetup(3, LAT, LON);
  cmd(":Tn#");

  printf("Type de monture :\n");
  VERIF(cmd(":GM#") == "AltAlt#", ":GM# -> %s", cmd(":GM#").c_str());
  VERIF(cmd(":BM#") == "3#", ":BM# -> %s", cmd(":BM#").c_str());
  std::string gu = cmd(":GU#");
  VERIF(gu.find('A') != std::string::npos && gu.find('K') == std::string::npos && gu.find('E') == std::string::npos,
        ":GU# annonce une monture non equatoriale (A) : %s", gu.c_str());
  // Le changement de type ne bouge pas les moteurs : on part du parking du nouveau type.
  cmd(":hP#"); runFor(200.0);
  offAz = azPos - g_phys.az; offAlt = altPos - g_phys.alt;

#ifndef BANC_MEGA
  printf("Conversions aller-retour :\n");
  {
    double pire = 0.0;
    for (double alt = -1.0; alt <= 90.0; alt += 7.3)
      for (double az = 0.0; az < 360.0; az += 11.7) {
        double e, a, h, z; hz2altalt(alt, az, &e, &a); altalt2hz(e, a, &h, &z);
        double d = angDeg({cos(alt*DEG_TO_RAD)*cos(az*DEG_TO_RAD), cos(alt*DEG_TO_RAD)*sin(az*DEG_TO_RAD), sin(alt*DEG_TO_RAD)},
                          {cos(h*DEG_TO_RAD)*cos(z*DEG_TO_RAD), cos(h*DEG_TO_RAD)*sin(z*DEG_TO_RAD), sin(h*DEG_TO_RAD)});
        if (d > pire) pire = d;
      }
    VERIF(pire * 3600.0 < 1e-6, "hauteur/azimut -> axes -> hauteur/azimut : %.2e\"", pire * 3600.0);
    double e, a;
    hz2altalt(30.0, 90.0, &e, &a);  VERIF(fabs(e) < 1e-9 && fabs(a - 300.0) < 1e-9, "est 30 deg : axe 1 = %.3f (-60), axe 2 = %.3f", a, e);
    hz2altalt(30.0, 270.0, &e, &a); VERIF(fabs(e) < 1e-9 && fabs(a - 60.0) < 1e-9, "ouest 30 deg : axe 1 = %.3f (+60), axe 2 = %.3f", a, e);
    hz2altalt(30.0, 0.0, &e, &a);   VERIF(fabs(e - 60.0) < 1e-9 && fabs(a) < 1e-9, "nord 30 deg : axe 2 = %.3f (+60), axe 1 = %.3f", e, a);
    hz2altalt(30.0, 180.0, &e, &a); VERIF(fabs(e + 60.0) < 1e-9 && fabs(a) < 1e-9, "sud 30 deg : axe 2 = %.3f (-60), axe 1 = %.3f", e, a);
    // AD/dec -> axes -> AD/dec, refraction comprise
    cmd(":Tr#");
    double pireRd = 0.0;
    for (double H = -80; H <= 80; H += 13) for (double dec = -30; dec <= 89; dec += 9.5) {
      double ra = lst() - H / 15.0; if (ra < 0) ra += 24;
      double ee, aa, r2, d2; ideal_rd2aa_at(ra, dec, &ee, &aa, 0.0); ideal_aa2rd_d(ee, aa, &r2, &d2);
      double dr = (r2 - ra) * 15.0; if (dr > 180) dr -= 360; if (dr < -180) dr += 360;
      double ecart = hypot(dr * cos(dec * DEG_TO_RAD), d2 - dec) * 3600.0;
      if (axesAlt(ee, aa) > 0 && ecart > pireRd) pireRd = ecart;
    }
    cmd(":Tn#");
    VERIF(pireRd < 0.1, "AD/dec -> axes -> AD/dec (refraction comprise) : %.4f\"", pireRd);
  }
#endif

  printf("GoTo puis 60 s de suivi (erreur reelle du tube, d'apres les pas) :\n");
  const double cibles[][2] = { {30, 0}, {20, 90}, {40, 180}, {15, 270}, {88, 120}, {10, 45}, {5, 315}, {60, 220}, {3, 170} };
  for (auto& c : cibles) {
    double ra, dec; hz2rd(c[0], c[1], &ra, &dec);
    cible(ra, dec);
    std::string r = cmd(":MS#");
    runFor(120.0);
    bool fini = !slewing;
    runFor(60.0);
    V3 t = tubeVec(), s = etoileVec(ra, dec);
    double err = angDeg(t, s) * 3600.0;
    double gA = lxAngle(cmd(":GA#")), gZ = lxAngle(cmd(":GZ#"));
    double eA = (gA - hauteur(s)) * 3600.0, eZ = (gZ - azimut(s)); if (eZ > 180) eZ -= 360; if (eZ < -180) eZ += 360;
    eZ *= 3600.0 * cos(hauteur(s) * DEG_TO_RAD);
    VERIF(r == "0" && fini && err < TOL_SEC && fabs(eA) < 20.0 && fabs(eZ) < 20.0,
          "haut %4.1f az %5.1f : %s, tube a %5.2f\" de l'etoile, :GA/:GZ a %+5.1f\"/%+5.1f\" (axes %+7.2f / %+7.2f)",
          hauteur(s), azimut(s), r.c_str(), err, eA, eZ,
          (double)(g_phys.az + offAz) / AZ_PPD, (double)(g_phys.alt + offAlt) / ALT_PPD);
  }

  printf("Etoile qui passe au zenith (dec = latitude), 40 min de suivi :\n");
  {
    double ra = lst() + 0.25; if (ra >= 24) ra -= 24;   // au meridien dans 15 min
    double dec = LAT;
    cible(ra, dec);
    cmd(":MS#");
    runFor(120.0);
    double pire = 0.0, hMax = 0.0;
    runFor(2400.0, [&](double) {
      static int k = 0; if (++k % 500) return;        // toutes les 5 s
      V3 s = etoileVec(ra, dec);
      double e = angDeg(tubeVec(), s) * 3600.0;
      if (e > pire) pire = e;
      if (hauteur(s) > hMax) hMax = hauteur(s);
    });
    VERIF(tracking && pire < TOL_SEC, "suivi continu jusqu'a %.3f deg de hauteur, erreur maxi %.2f\"", hMax, pire);
  }

  printf("GoTo en hauteur/azimut (:Sa/:Sz/:MA, utilise par NINA/ASCOM) :\n");
  {
    cmd(":Sz120*00:00#"); cmd(":Sa+40*00:00#");
    std::string r = cmd(":MA#");
    for (int k = 0; k < 1200 && slewing; k++) runFor(0.1);   // mesure a l'arrivee
    V3 t = tubeVec();
    double eA = (hauteur(t) - 40.0) * 3600.0, eZ = (azimut(t) - 120.0) * 3600.0 * cos(40.0 * DEG_TO_RAD);
    VERIF(r == "0" && fabs(eA) < 10.0 && fabs(eZ) < 10.0 && tracking,
          ":MA# -> %s, tube a l'arrivee : haut %.4f az %.4f (40 / 120)", r.c_str(), hauteur(t), azimut(t));
    // suivi de l'etoile atteinte
    double ra, dec; double h0 = hauteur(t), z0 = azimut(t); hz2rd(h0, z0, &ra, &dec);
    runFor(60.0);
    double err = angDeg(tubeVec(), etoileVec(ra, dec)) * 3600.0;
    // :MA# garde la cible en AD/dec a la seconde pres (jusqu'a 7,5" sur l'AD).
    VERIF(err < TOL_SEC + 8.0, "suivi apres :MA# : %.2f\"", err);
    cmd(":Sz000*20:00#"); cmd(":Sa+00*15:00#");
    long a0 = g_phys.az, l0 = g_phys.alt;
    r = cmd(":MA#"); runFor(5.0);
    bool bouge = (labs(g_phys.az - a0) > (long)AZ_PPD || labs(g_phys.alt - l0) > (long)ALT_PPD);
    VERIF(!bouge && r.rfind("6", 0) == 0, ":MA# dans le trou du point nord : pas de GoTo (%s)", r.c_str());
    cmd(":Sz120*00:00#"); cmd(":Sa-05*00:00#");
    r = cmd(":MA#");
    VERIF(r.rfind("1", 0) == 0, ":MA# sous l'horizon : %s", r.c_str());
  }

  printf("Refus :\n");
  {
    double ra, dec; hz2rd(-10.0, 120.0, &ra, &dec);
    cible(ra, dec);
    std::string r = cmd(":MS#");
    VERIF(r.rfind("1", 0) == 0, "sous l'horizon : %s", r.c_str());
    long a0 = g_phys.az, l0 = g_phys.alt;
    hz2rd(0.2, 0.3, &ra, &dec);                         // a 0,36 deg du point nord : trou
    cible(ra, dec);
    r = cmd(":MS#");
    runFor(5.0);
    bool bouge = (labs(g_phys.az - a0) > (long)AZ_PPD || labs(g_phys.alt - l0) > (long)ALT_PPD);
    VERIF(!bouge && r.rfind("6", 0) == 0, "dans le trou du point nord de l'horizon : pas de GoTo (%s)", r.c_str());
    cmd(":Q#");
  }

  printf("Parking :\n");
  {
    cmd(":hP#");
    runFor(120.0);
    std::string g = cmd(":GU#");
    VERIF(g.find('P') != std::string::npos && fabs(hauteur(tubeVec()) - 90.0) < 0.001,
          "parquee au zenith : %s, hauteur %.4f", g.c_str(), hauteur(tubeVec()));
  }

  printf(echecs ? "%d ECHEC(S)\n" : "alt-alt : tout est bon\n", echecs);
  return echecs ? 1 : 0;
}
