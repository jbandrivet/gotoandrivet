/*
 * GotoAndrivetTeensy - Controleur de monture Astro Teensy 4.1 (Protocole OnStep)
 * Auteur : Andrivet Jean-Baptiste
 * 
 * Cablage (Adapté pour Teensy 4.1) :
 * - Moteur AZ  : Step Pin 2, Dir Pin 3
 * - Moteur ALT : Step Pin 5, Dir Pin 6
 * - Buzzer     : Pin 20
 * - Raquette   : Serial3 (Pin 14 TX, Pin 15 RX) @ 38400 baud
 * - Module GPS : Serial4 (Pin 17 TX, Pin 16 RX) @ 9600 baud
 * - TMC5160 SPI: SPI1 (MOSI 26, SCK 27, MISO 39), CS AZ/ALT/DEROT/FOCUS = 41/40/38/37
 */

IntervalTimer trackingTimer;


#include <math.h>
#include <EEPROM.h>
#include <TinyGPS++.h> // [ADD] Bibliotheque GPS

// === MECANIQUE ===
static uint32_t motorStepsPerRev = 200;
static uint16_t microstep = 128; // Par defaut 128 pour faire 25600 ppr (comme configure sur les switches SW5-SW7=OFF, SW8=ON du M542)
static double   gearRatioAZ = 750.0;
static double   gearRatioALT = 750.0;

static double AZ_PPD  = (double)motorStepsPerRev * microstep * gearRatioAZ / 360.0;
static double ALT_PPD = (double)motorStepsPerRev * microstep * gearRatioALT / 360.0;

static void recalculatePPD() {
  AZ_PPD  = (double)motorStepsPerRev * microstep * gearRatioAZ / 360.0;
  ALT_PPD = (double)motorStepsPerRev * microstep * gearRatioALT / 360.0;
}

uint8_t mountType = 1; // 0=AltAz, 1=ForkEq, 2=GermanEq, 3=AltAlt (configure par defaut en equatorial pour la monture)
// AltAlt : axe 1 horizontal oriente nord-sud, axe 2 perpendiculaire, qui porte le tube.
// Axe 1 (az) : 0 = tube dans le plan du meridien, + vers l'ouest (comme un angle horaire) ;
// axe 2 (alt) : 0 = plan est-ouest passant par le zenith, + vers le nord. Repos : zenith (0, 0).
// C'est la geometrie d'une fourche equatoriale a la latitude 0 : son "pole" est le point
// nord de l'horizon. Plus de trou au zenith ; il est aux points nord et sud de l'horizon.
static inline bool isEqMount() { return mountType == 1 || mountType == 2; }

// === VITESSES (microsecondes) ===
#define STEP_DELAY_FAST   5       // 200 kHz max - Teensy 4.1 can handle it easily
#define STEP_DELAY_SLOW  100      // 10 kHz  -> 0.3 deg/s manuel
#define MAX_DELAY        500      // 2 kHz   -> 0.06 deg/s depart rampe
#define RAMP_START_DEG_S 0.45     // vitesse d'axe maxi au depart de rampe (voir slewToAA)
#define AZ_WRAP_MAX      270.0    // AltAz : course maxi de l'axe AZ de part et d'autre du zero (cables)
#define DEFAULT_SLEW_RATE 3.0
#define ACCEL_STEPS      2000UL
#define ACCEL_MIN_SLEW   (2 * ACCEL_STEPS)

static unsigned long stepDelaySlew = STEP_DELAY_FAST;
static double         maxSlewRate   = DEFAULT_SLEW_RATE;

// === BROCHES ===
#define AZ_STEP   2
#define AZ_DIR    3
#define AZ_EN     4
#define BUZZER_PIN 20
#define BUZZ_FREQ  2000
#define ALT_STEP  5
#define ALT_DIR   6
#define ALT_EN    7

#define DEROT_STEP 8
#define DEROT_DIR  9
#define DEROT_EN   10

#define FOCUS_STEP 11
#define FOCUS_DIR  12
#define FOCUS_EN   21  // [FIX] Pin 21 (libere Pin 13 pour LED_BUILTIN sans conflit)

// === LIMITES ===
#define ALT_MIN  -1.0
#define ALT_MAX  89.5

// === COORDONNEES PAR DEFAUT ===
static double siteLat = 0.0;
static double siteLon = 0.0;
static double utcOff  = 0.0;   // :SG (LX200/OnStep) : heures a ajouter a l'heure locale pour obtenir l'UTC

// Date/Heure
static int dt_y=2026, dt_m=4, dt_d=26;
static int dt_h=12, dt_mi=0, dt_s=0;
static unsigned long lastClkMs=0;
static bool timeSet = false;           // [FIX 25] False par defaut jusqu'au fix GPS ou :SC/:SL


// === MODELE DE POINTAGE N-ETOILES (IDW) ===
#define MAX_SYNC_POINTS 50
struct SyncPoint {
  double ideal_az;
  double ideal_alt;
  double mach_az;
  double mach_alt;
  double res_az;    // ecart restant apres les termes geometriques (pmFit)
  double res_alt;
  double vx, vy, vz; // direction (vecteur unite) du point ideal, calculee par pmFit
  bool   normal;     // allemande : cote normal du pilier (e entre -90 et 90)
};
static SyncPoint syncPoints[MAX_SYNC_POINTS];
static int numSyncPoints = 0;
static int syncIndex = 0;

// === ETAT ===
static double currAz=0.0, currAlt=0.0;
static volatile long azPos=0, altPos=0; // Volatile because modified in ISR
static long currRA=0, currDEC=0;
static long inRA=0, inDEC=0;

static double inAlt=0.0, inAz=0.0;
static bool   haveAltAzTarget=false;

static double trkRA=0.0, trkDec=0.0;
static volatile bool tracking=false; // Volatile because read in ISR
static volatile bool slewing=false;  // Volatile because read in ISR
// Arret demande pendant un GoTo. slewing reste vrai jusqu'a l'arret reel, freinage
// compris : :D#, l'ISR de suivi et les gardes de :MS/:hP voient la monture en mouvement.
static volatile bool slewAbort=false;
static bool synced=false;
static bool parked=false;
static bool atHome=false;
static volatile bool guiding=false;   // ecrit aussi par l'ISR (fin d'impulsion)
// Deplacement donne par le guidage (:Mg) depuis la derniere cible de suivi, en
// millioniemes de pas (unite de az_accum/alt_accum), cumule par l'ISR. doTrack()
// decale la cible d'autant : sans cela le servo prenait l'impulsion pour une
// erreur et la defaisait pendant qu'elle durait (sur le vrai Teensy : 5 s de
// guidage = 18-22" au lieu de 37,6"). Remis a zero a chaque nouvelle cible.
static volatile int64_t guideSumAz = 0, guideSumAlt = 0;
static volatile bool limitHit=false; // Volatile because modified in ISR
static bool alarmActive = false;
static bool buzzerEnabled = true;
static bool azReversed = false;
float parkAlt = 90.0;
float parkAz = 0.0;
// Position de repos (home) selon le type de monture, en coordonnees moteur.
// Allemande : contrepoids en bas, tube au pole. Dans le modele GEM du firmware
// (az = angle horaire, plage 0..180 deg de chaque cote du pilier), c'est le
// milieu de la course, az = 90 : AD = TSL - 6 h. az = 0 correspond au
// contrepoids a l'horizontale, en butee de meridien.
// Fourche : tube au pole, descente sur le meridien (az = 0, AD = TSL).
// AltAz : horizon nord. AltAlt : zenith (les deux axes a 0).
static double homeAlt(uint8_t t) { return (t == 1 || t == 2) ? 90.0 : 0.0; }
static double homeAz(uint8_t t)  { return (t == 2) ? 90.0 : 0.0; }
static bool altReversed = false;
static uint8_t trackRate=0;
static bool force_tracking_rebase = false;
static bool gpsEnabled = true;
static bool derotEnabled = false;
static double derotPPD = 100.0;
static long derotPos = 0;
static double derotTarget = 0.0;

static bool focusEnabled = false;
bool useSpiDrivers = false; // configuration SPI des TMC5160 (voir section DRIVERS TMC5160)
static uint16_t tmcCurrent[4] = {800, 800, 400, 400};  // mA RMS : AZ, ALT, DEROT, FOCUS
static uint8_t  tmcHoldPct = 50;                         // courant de maintien, % du courant de marche
static bool     tmcStealth = true;                       // stealthChop a basse vitesse
static uint16_t tmcMicroDerot = 16, tmcMicroFocus = 16;  // AZ/ALT utilisent `microstep`
static uint16_t backlashAz = 0;
static uint16_t backlashAlt = 0;
static uint16_t wormTeeth = 0;   // dents de la roue de l'axe 1 (PEC), 0 = pas de PEC
static int focusSpeed = 1000;
static int8_t focusMove = 0;
static uint8_t slowSpeed=8;
static unsigned long lastTrkMs=0;
static double trkStartLST = 0.0;
static unsigned long azStepInterval = 0;
static unsigned long altStepInterval = 0;
static long azStepsLeft = 0;
static long altStepsLeft = 0;
static int8_t azDirSign = 0;
static int8_t altDirSign = 0;
static unsigned long lastAzStepUs = 0;
static unsigned long lastAltStepUs = 0;

static volatile int8_t azMove=0, altMove=0; // Volatile because read in ISR
static unsigned long lastSlowAz=0, lastSlowAlt=0;

// === SPIRAL SEARCH ===
static bool spiralActive = false;
static unsigned long spiralNextMs = 0;
static int spiralCurrentStep = 0;
static int spiralDirection = 0; 
static int spiralSegmentLength = 1;

// === PERSISTENCE EEPROM ===
const uint16_t EEPROM_ADDR_MAGIC    = 0;
const uint16_t EEPROM_ADDR_PARKED   = 1;
const uint16_t EEPROM_ADDR_SYNCED   = 2;
const uint16_t EEPROM_ADDR_AZ_POS   = 3;
const uint16_t EEPROM_ADDR_ALT_POS  = 7;
const uint16_t EEPROM_ADDR_CURR_RA  = 11;
const uint16_t EEPROM_ADDR_CURR_DEC = 15;
const uint16_t EEPROM_ADDR_TRACKING = 19;
const uint16_t EEPROM_ADDR_SLEW_RATE = 20; 
const uint16_t EEPROM_ADDR_STEPS     = 28; 
const uint16_t EEPROM_ADDR_MICROSTEP = 32; 
const uint16_t EEPROM_ADDR_GEAR_AZ   = 34; 
const uint16_t EEPROM_ADDR_GEAR_ALT  = 42; 
const uint16_t EEPROM_ADDR_MOUNT_TYPE = 50; 
const uint16_t EEPROM_ADDR_BUZZER     = 51; 
const uint16_t EEPROM_ADDR_LATITUDE   = 52; 
const uint16_t EEPROM_ADDR_LONGITUDE  = 60; 
const uint16_t EEPROM_ADDR_REV_AZ     = 68; 
const uint16_t EEPROM_ADDR_REV_ALT    = 69; 
const uint16_t EEPROM_ADDR_PARK_ALT   = 70;
const uint16_t EEPROM_ADDR_PARK_AZ    = 78;
const uint16_t EEPROM_ADDR_DEROT_EN   = 86;
const uint16_t EEPROM_ADDR_DEROT_PPD  = 87;
const uint16_t EEPROM_ADDR_FOCUS_EN   = 95;
const uint16_t EEPROM_ADDR_GPS_EN     = 96;
const uint16_t EEPROM_ADDR_BACKLASH_AZ = 97;
const uint16_t EEPROM_ADDR_BACKLASH_ALT = 99;
const uint16_t EEPROM_ADDR_USE_SPI_DRIVERS = 101;
const uint16_t EEPROM_ADDR_TMC_CURRENT  = 102;  // 4 x uint16
const uint16_t EEPROM_ADDR_TMC_HOLD     = 110;
const uint16_t EEPROM_ADDR_TMC_STEALTH  = 111;
const uint16_t EEPROM_ADDR_TMC_MS_DEROT = 112;  // uint16
const uint16_t EEPROM_ADDR_TMC_MS_FOCUS = 114;  // uint16
const uint16_t EEPROM_ADDR_TMC_MAGIC    = 116;
const byte     EEPROM_MAGIC         = 0x5F;
const byte     EEPROM_TMC_MAGIC     = 0xA5;
// Modele de pointage : magic, nombre de points, index du prochain, refraction
// (coordonnees ideales avec ou sans), puis les points (4 double chacun).
const uint16_t EEPROM_ADDR_PM       = 256;   // 4 + 50 x 32 = 1604 octets
const byte     EEPROM_PM_MAGIC      = 0xC7;
// PEC : dents de la roue de l'axe 1 (reglage), puis la courbe : magic, origine
// du tour de vis (long), courbe valide, lecture demandee, 256 x int16.
const uint16_t EEPROM_ADDR_WORM_MAGIC = 117;
const uint16_t EEPROM_ADDR_WORM_TEETH = 118;  // uint16
const byte     EEPROM_WORM_MAGIC      = 0x3B;
const uint16_t EEPROM_ADDR_PEC      = 2048;  // 8 + 256 x 2 = 520 octets
const byte     EEPROM_PEC_MAGIC     = 0x9E;

template <typename T>
void eepromWrite(int address, const T& value) {
  const byte* p = (const byte*)(const void*)&value;
  for (unsigned int i = 0; i < sizeof(value); i++) {
    EEPROM.update(address + i, p[i]);
  }
}

template <typename T>
void eepromRead(int address, T& value) {
  byte* p = (byte*)(void*)&value;
  for (unsigned int i = 0; i < sizeof(value); i++) {
    p[i] = EEPROM.read(address + i);
  }
}

static void saveStateToEEPROM() {
  EEPROM.update(EEPROM_ADDR_MAGIC, EEPROM_MAGIC);
  EEPROM.update(EEPROM_ADDR_PARKED, parked ? 1 : 0);
  EEPROM.update(EEPROM_ADDR_SYNCED, synced ? 1 : 0);
  EEPROM.update(EEPROM_ADDR_TRACKING, 0); 
  EEPROM.update(EEPROM_ADDR_MOUNT_TYPE, mountType);
  EEPROM.update(EEPROM_ADDR_BUZZER, buzzerEnabled ? 1 : 0);
  eepromWrite(EEPROM_ADDR_AZ_POS, azPos);
  eepromWrite(EEPROM_ADDR_ALT_POS, altPos);
  eepromWrite(EEPROM_ADDR_CURR_RA, currRA);
  eepromWrite(EEPROM_ADDR_CURR_DEC, currDEC);
  eepromWrite(EEPROM_ADDR_SLEW_RATE, maxSlewRate); 
  eepromWrite(EEPROM_ADDR_STEPS, motorStepsPerRev);
  eepromWrite(EEPROM_ADDR_MICROSTEP, microstep);
  eepromWrite(EEPROM_ADDR_GEAR_AZ, gearRatioAZ);
  eepromWrite(EEPROM_ADDR_GEAR_ALT, gearRatioALT);
  eepromWrite(EEPROM_ADDR_LATITUDE, siteLat);
  eepromWrite(EEPROM_ADDR_LONGITUDE, siteLon);
  EEPROM.update(EEPROM_ADDR_REV_AZ, azReversed ? 1 : 0);
  EEPROM.update(EEPROM_ADDR_REV_ALT, altReversed ? 1 : 0);
  eepromWrite(EEPROM_ADDR_PARK_ALT, parkAlt);
  eepromWrite(EEPROM_ADDR_PARK_AZ, parkAz);
  EEPROM.update(EEPROM_ADDR_DEROT_EN, derotEnabled ? 1 : 0);
  eepromWrite(EEPROM_ADDR_DEROT_PPD, derotPPD);
  EEPROM.update(EEPROM_ADDR_FOCUS_EN, focusEnabled ? 1 : 0);
  EEPROM.update(EEPROM_ADDR_GPS_EN, gpsEnabled ? 1 : 0);
  eepromWrite(EEPROM_ADDR_BACKLASH_AZ, backlashAz);
  eepromWrite(EEPROM_ADDR_BACKLASH_ALT, backlashAlt);
  EEPROM.update(EEPROM_ADDR_USE_SPI_DRIVERS, useSpiDrivers ? 1 : 0);
  for (int i = 0; i < 4; i++) eepromWrite(EEPROM_ADDR_TMC_CURRENT + 2 * i, tmcCurrent[i]);
  EEPROM.update(EEPROM_ADDR_TMC_HOLD, tmcHoldPct);
  EEPROM.update(EEPROM_ADDR_TMC_STEALTH, tmcStealth ? 1 : 0);
  eepromWrite(EEPROM_ADDR_TMC_MS_DEROT, tmcMicroDerot);
  eepromWrite(EEPROM_ADDR_TMC_MS_FOCUS, tmcMicroFocus);
  EEPROM.update(EEPROM_ADDR_TMC_MAGIC, EEPROM_TMC_MAGIC);
  eepromWrite(EEPROM_ADDR_WORM_TEETH, wormTeeth);
  EEPROM.update(EEPROM_ADDR_WORM_MAGIC, EEPROM_WORM_MAGIC);
}

static void mach2rd(double mach_alt, double mach_az, long *rs, long *ds);
static void mach2rd_d(double mach_alt, double mach_az, double *ra_h, double *dec_d);
static void ideal_aa2rd_d(double alt, double az, double *ra_h, double *dec_d);
static void axesFromSteps();
static void trkHere();
static long azPosFromAz(double az);
static long pecOffsetSteps(long raw);
static double pecSlope(long raw);
static void pecLoad(bool wasParked);
static void pecClear();
static void pmLoad(bool wasParked);
static void pmSave();
static void pmClear();

static void loadStateFromEEPROM() {
  // Etat du parking a l'extinction, lu avant toute ecriture.
  bool wasParked = (EEPROM.read(EEPROM_ADDR_MAGIC) == EEPROM_MAGIC) &&
                   (EEPROM.read(EEPROM_ADDR_PARKED) == 1);
  if (EEPROM.read(EEPROM_ADDR_MAGIC) == EEPROM_MAGIC) {
    mountType = EEPROM.read(EEPROM_ADDR_MOUNT_TYPE);
    buzzerEnabled = (EEPROM.read(EEPROM_ADDR_BUZZER) == 1);
    eepromRead(EEPROM_ADDR_SLEW_RATE, maxSlewRate); 
    eepromRead(EEPROM_ADDR_STEPS, motorStepsPerRev);
    eepromRead(EEPROM_ADDR_MICROSTEP, microstep);
    eepromRead(EEPROM_ADDR_GEAR_AZ, gearRatioAZ);
    eepromRead(EEPROM_ADDR_GEAR_ALT, gearRatioALT);
    eepromRead(EEPROM_ADDR_LATITUDE, siteLat);
    eepromRead(EEPROM_ADDR_LONGITUDE, siteLon);
    azReversed = (EEPROM.read(EEPROM_ADDR_REV_AZ) == 1);
    altReversed = (EEPROM.read(EEPROM_ADDR_REV_ALT) == 1);
    eepromRead(EEPROM_ADDR_PARK_ALT, parkAlt);
    eepromRead(EEPROM_ADDR_PARK_AZ, parkAz);
    derotEnabled = (EEPROM.read(EEPROM_ADDR_DEROT_EN) == 1);
    eepromRead(EEPROM_ADDR_DEROT_PPD, derotPPD);
    focusEnabled = (EEPROM.read(EEPROM_ADDR_FOCUS_EN) == 1);
    gpsEnabled = (EEPROM.read(EEPROM_ADDR_GPS_EN) == 1);
    eepromRead(EEPROM_ADDR_BACKLASH_AZ, backlashAz);
    eepromRead(EEPROM_ADDR_BACKLASH_ALT, backlashAlt);
    useSpiDrivers = (EEPROM.read(EEPROM_ADDR_USE_SPI_DRIVERS) == 1);
    if (EEPROM.read(EEPROM_ADDR_TMC_MAGIC) == EEPROM_TMC_MAGIC) {
      for (int i = 0; i < 4; i++) {
        eepromRead(EEPROM_ADDR_TMC_CURRENT + 2 * i, tmcCurrent[i]);
        if (tmcCurrent[i] < 100 || tmcCurrent[i] > 3000) tmcCurrent[i] = (i < 2) ? 800 : 400;
      }
      tmcHoldPct = EEPROM.read(EEPROM_ADDR_TMC_HOLD);
      if (tmcHoldPct > 100) tmcHoldPct = 50;
      tmcStealth = (EEPROM.read(EEPROM_ADDR_TMC_STEALTH) != 0);
      eepromRead(EEPROM_ADDR_TMC_MS_DEROT, tmcMicroDerot);
      eepromRead(EEPROM_ADDR_TMC_MS_FOCUS, tmcMicroFocus);
      if (tmcMicroDerot < 1 || tmcMicroDerot > 256) tmcMicroDerot = 16;
      if (tmcMicroFocus < 1 || tmcMicroFocus > 256) tmcMicroFocus = 16;
    } else {
      // Premier demarrage avec ce firmware : :XFS n'avait jusqu'ici aucun effet,
      // on l'active. Sans pont SPI ferme sur le PCB, la detection ne trouve rien
      // et les supports fonctionnent comme avant.
      useSpiDrivers = true;
      saveStateToEEPROM();
    }
    if (EEPROM.read(EEPROM_ADDR_WORM_MAGIC) == EEPROM_WORM_MAGIC) {
      eepromRead(EEPROM_ADDR_WORM_TEETH, wormTeeth);
      if (wormTeeth > 2000) wormTeeth = 0;
    }
    if(backlashAz > 10000) backlashAz = 0;
    if(backlashAlt > 10000) backlashAlt = 0;
    recalculatePPD();
    if(isnan(derotPPD) || derotPPD < 1.0) derotPPD = 100.0;
    if (isnan(parkAlt) || parkAlt < -90.0 || parkAlt > 90.0) parkAlt = homeAlt(mountType);
    if (isnan(parkAz) || parkAz < 0.0 || parkAz > 360.0) parkAz = homeAz(mountType);
    
    if (isnan(siteLat) || siteLat < -90.0 || siteLat > 90.0 ||
        isnan(siteLon) || siteLon < -180.0 || siteLon > 180.0) {
      siteLat = 0.0;
      siteLon = 0.0;
    }
    
    if (motorStepsPerRev < 100 || motorStepsPerRev > 100000UL ||
        microstep < 1 || microstep > 512 ||
        isnan(gearRatioAZ) || gearRatioAZ < 1.0 || gearRatioAZ > 10000.0 ||
        isnan(gearRatioALT) || gearRatioALT < 1.0 || gearRatioALT > 10000.0 ||
        isnan(maxSlewRate) || maxSlewRate < 0.1 || maxSlewRate > 25.0 ||
        mountType > 3) 
    {
      motorStepsPerRev = 200;
      microstep = 125; 
      gearRatioAZ = 750.0;
      gearRatioALT = 750.0;
      maxSlewRate = DEFAULT_SLEW_RATE;
      mountType = 2; 
      buzzerEnabled = true;
    }
  } else {
    motorStepsPerRev = 200;
    microstep = 125; 
    gearRatioAZ = 750.0;
    gearRatioALT = 750.0;
    maxSlewRate = DEFAULT_SLEW_RATE;
    mountType = 2; 
    buzzerEnabled = true;
    azReversed = false;
    altReversed = false;
    parkAlt = homeAlt(mountType);
    parkAz = homeAz(mountType);
    derotEnabled = false;
    derotPPD = 100.0;
    focusEnabled = false;
    useSpiDrivers = true;
    saveStateToEEPROM();
  }

  parked = true;
  synced = true;
  tracking = false;

  recalculatePPD();
  pmLoad(wasParked);   // avant mach2rd : la position de parking passe par le modele
  pecLoad(wasParked);

  // Monture declaree parquee : elle est a sa position de parking (et non a
  // az = 0, faux en allemande parquee contrepoids en bas).
  currAz = parkAz;
  currAlt = parkAlt;
  azPos = 0;                    // reference de azPosFromAz (hors GEM)
  azPos = azPosFromAz(currAz);
  altPos = (long)(currAlt * ALT_PPD);
  mach2rd(currAlt, currAz, &currRA, &currDEC);

  trkHere();

  double d = 1.0e6 / (AZ_PPD * maxSlewRate);
  if(d < (double)STEP_DELAY_FAST) d = STEP_DELAY_FAST;
  if(d > (double)MAX_DELAY)       d = MAX_DELAY;
  stepDelaySlew = (unsigned long)d;
}

// ======================== DRIVERS TMC5160 (SPI1) ===========================
// Modules BTT TMC5160 Pro dans les supports StepStick, avec les ponts SPI du PCB
// fermes : broches 2..6 du support -> MOSI, SCK, CS, MISO, et CLK a GND
// (horloge interne). Le moteur reste pilote en STEP/DIR par l'ISR ; le SPI ne
// sert qu'a la configuration : courant, micro-pas, stealthChop.
// A la mise sous tension, un TMC5160 en mode SPI a TOFF = 0 : son etage de
// puissance reste coupe tant qu'il n'a pas ete configure ici.
// Sans 36V, le module ne repond pas : on reessaie chaque seconde, et on
// reconfigure si GSTAT.reset signale une remise a zero (36V coupe puis revenu).
#include <SPI.h>
#define TMC_MISO 39                                    // MISO1 alternatif (MOSI1 = 26, SCK1 = 27)
static const uint8_t TMC_CS[4] = {41, 40, 38, 37};     // AZ, ALT, DEROT, FOCUS
#define TMC_RSENSE 0.075f                              // BTT TMC5160 Pro
#define TMC_VFS    0.325f                              // tension pleine echelle du comparateur
#define TMC_VERSION 0x30                               // IOIN[31:24] d'un TMC5160
// Etat par axe : '-' SPI desactive, '0' pas de reponse, '1' configure,
// 'M' micro-pas non supporte (puissance de 2 <= 256), 'E' defaut driver (surchauffe/court-circuit)
static char tmcState[4] = {'-', '-', '-', '-'};
static unsigned long tmcLastPollMs = 0;
static bool tmcSpiStarted = false;

static uint32_t tmcXfer(uint8_t ax, uint8_t addr, uint32_t data) {
  SPI1.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE3));
  digitalWrite(TMC_CS[ax], LOW);
  SPI1.transfer(addr);                                 // octet d'etat SPI, ignore
  uint32_t r = 0;
  for (int i = 3; i >= 0; i--) r = (r << 8) | SPI1.transfer((uint8_t)(data >> (8 * i)));
  digitalWrite(TMC_CS[ax], HIGH);
  SPI1.endTransaction();
  return r;
}
static void tmcWrite(uint8_t ax, uint8_t reg, uint32_t v) { tmcXfer(ax, reg | 0x80, v); }
static uint32_t tmcRead(uint8_t ax, uint8_t reg) {
  tmcXfer(ax, reg, 0);                                 // la valeur arrive avec la trame suivante
  return tmcXfer(ax, reg, 0);
}

static int8_t tmcMres(uint16_t ms) {                   // 256 -> 0, 128 -> 1, ..., 1 -> 8
  for (int8_t m = 0; m <= 8; m++) if ((256u >> m) == ms) return m;
  return -1;
}

// I_rms = GLOBALSCALER/256 * (CS+1)/32 * VFS/RSENSE / sqrt(2). GLOBALSCALER est
// choisi pour que CS = 31 donne le courant de marche (meilleure resolution),
// sans descendre sous 32 (valeurs inferieures deconseillees par Trinamic).
static void tmcCurrentRegs(uint16_t mA, uint8_t& gs, uint8_t& irun, uint8_t& ihold) {
  const float imax = TMC_VFS / TMC_RSENSE / sqrtf(2.0f);
  float i = mA / 1000.0f;
  int g = constrain((int)(256.0f * i / imax + 0.5f), 32, 256);
  float ifs = imax * g / 256.0f;
  irun  = constrain((int)(32.0f * i / ifs - 0.5f), 0, 31);
  ihold = constrain((int)(32.0f * i * tmcHoldPct / 100.0f / ifs - 0.5f), 0, 31);
  gs = (g >= 256) ? 0 : (uint8_t)g;                    // 0 = 256
}

static char tmcConfigure(uint8_t ax) {
  if ((tmcRead(ax, 0x04) >> 24) != TMC_VERSION) return '0';           // IOIN
  uint16_t ms = (ax < 2) ? microstep : (ax == 2 ? tmcMicroDerot : tmcMicroFocus);
  int8_t mres = tmcMres(ms);
  if (mres < 0) { tmcWrite(ax, 0x6C, 0); return 'M'; }                // TOFF = 0 : etage coupe
  uint8_t gs, irun, ihold;
  tmcCurrentRegs(tmcCurrent[ax], gs, irun, ihold);
  tmcWrite(ax, 0x00, 0x08UL | (tmcStealth ? 0x04UL : 0));             // GCONF : multistep_filt (+ en_pwm_mode)
  tmcWrite(ax, 0x0B, gs);                                             // GLOBALSCALER
  tmcWrite(ax, 0x10, ihold | ((uint32_t)irun << 8) | (6UL << 16));    // IHOLD_IRUN, IHOLDDELAY = 6
  tmcWrite(ax, 0x11, 10);                                             // TPOWERDOWN ~0,2 s
  tmcWrite(ax, 0x13, 500);                                            // TPWMTHRS : stealthChop sous ~0,5 tr/s
  tmcWrite(ax, 0x70, 0xC40C001EUL);                                   // PWMCONF : defauts, autoscale + autograd
  tmcWrite(ax, 0x6C, 3UL | (5UL << 4) | (2UL << 7) | (2UL << 15)      // CHOPCONF : TOFF 3, HSTRT 5, HEND 2, TBL 2,
                     | (4UL << 20) | ((uint32_t)mres << 24) | (1UL << 28)); //   TPFD 4, MRES, interpolation 256
  tmcWrite(ax, 0x01, 0x07);                                           // GSTAT : efface reset/drv_err/uv_cp
  return '1';
}

// force = reconfigure tous les axes tout de suite (changement de reglage).
static void tmcService(bool force) {
  if (!useSpiDrivers) {
    for (int i = 0; i < 4; i++) tmcState[i] = '-';
    return;
  }
  // Pas d'acces SPI pendant un GoTo : la boucle de slew est cadencee en micros().
  if (!force && (slewing || millis() - tmcLastPollMs < 1000)) return;
  tmcLastPollMs = millis();
  if (!tmcSpiStarted) { SPI1.setMISO(TMC_MISO); SPI1.begin(); tmcSpiStarted = true; }
  for (uint8_t ax = 0; ax < 4; ax++) {
    char s = tmcState[ax];
    if (force || s == '-' || s == '0') { tmcState[ax] = tmcConfigure(ax); continue; }
    if (s != '1') continue;                    // 'M' et 'E' attendent un reglage ou :XTC#
    if ((tmcRead(ax, 0x04) >> 24) != TMC_VERSION) { tmcState[ax] = '0'; continue; }
    uint32_t gstat = tmcRead(ax, 0x01);
    if (gstat & 0x02) tmcState[ax] = 'E';                    // drv_err : le driver s'est coupe
    else if (gstat & 0x01) tmcState[ax] = tmcConfigure(ax);  // reset : registres perdus
  }
}

static char lxRA[12]="00:00:00#";
static char lxDEC[14]="+90*00:00#";

#define CMD_MAX 40
#define SLEW_SERVE_MARGIN_US 300UL   // temps garde pour traiter une commande entre deux pas lents
static char cmdUsb[CMD_MAX];   static uint8_t ciUsb=0;
static char cmdRj[CMD_MAX];    static uint8_t ciRj=0;
static char cmdPc[CMD_MAX];    static uint8_t ciPc=0;

static Print* slewOut = nullptr;

static void processCmd(const char* cmd, uint8_t ci, Print& out);
static void sendGU(Print& out);
static void handleGX(const char* cmd, Print& out);
static void handleGBE(Print& out);
static int slewToAA(double tAlt, double tAz);
void updateBuzzer();
void triggerConnectBeep();
void triggerGpsFixBeep();

// ======================== HELPERS DATE =====================

static uint8_t daysInMonth(int m, int y) {
  static const uint8_t d[] = {31,28,31,30,31,30,31,31,30,31,30,31};
  if(m < 1 || m > 12) return 30;
  if(m == 2 && ((y%4==0 && y%100!=0) || y%400==0)) return 29;
  return d[m-1];
}

// En secondes entieres. Le calcul en heures decimales tronquait parfois les
// secondes (2/3600 h * 3600 = 1,999... -> 1) : l'heure reculait d'une seconde
// pendant une seconde entiere, la cible du suivi sautait de 15" en AD et la
// monture courait apres (vu sur le banc d'essai, environ une seconde sur trois).
static void getUTC(int *uy, int *um, int *ud, int *uh, int *umi, int *us) {
  long t = (long)dt_h * 3600L + (long)dt_mi * 60L + (long)dt_s + lround(utcOff * 3600.0);
  int dayOff = 0;
  while(t < 0)       { t += 86400L; dayOff--; }
  while(t >= 86400L) { t -= 86400L; dayOff++; }
  *uh  = (int)(t / 3600L);
  *umi = (int)((t / 60L) % 60L);
  *us  = (int)(t % 60L);
  *uy = dt_y; *um = dt_m; *ud = dt_d + dayOff;
  while(*ud < 1) {
    (*um)--;
    if(*um < 1) { *um = 12; (*uy)--; }
    *ud += daysInMonth(*um, *uy);
  }
  while(*ud > daysInMonth(*um, *uy)) {
    *ud -= daysInMonth(*um, *uy);
    (*um)++;
    if(*um > 12) { *um = 1; (*uy)++; }
  }
}

// ======================== GPS ADAFRUIT =====================
TinyGPSPlus gps;

static bool gpsHasFixedOnce = false;
static unsigned long gpsSearchStart = 0;

static void handleGPS() {
  if (gpsSearchStart == 0) gpsSearchStart = millis();

  // Desactivation auto apres 10 min (600 000 ms) sans fix
  if (gpsEnabled && !gpsHasFixedOnce) {
    if (millis() - gpsSearchStart > 600000UL) {
      gpsEnabled = false; 
    }
  }

  while (Serial4.available() > 0) {
    char c = Serial4.read();
    if (!gpsEnabled) continue;

    if (gps.encode(c)) {
      if (!gpsHasFixedOnce && gps.location.isValid() && gps.date.isValid()) {
        gpsHasFixedOnce = true;
        triggerGpsFixBeep();
      }
      // Mise a jour des coordonnees
      if (gps.location.isValid() && gps.location.isUpdated()) {
        siteLat = gps.location.lat();
        siteLon = gps.location.lng();
      }
      
      // Mise a jour de l'heure
      if (gps.time.isValid() && gps.date.isValid() && gps.time.isUpdated()) {
        int new_y = gps.date.year();
        int new_m = gps.date.month();
        int new_d = gps.date.day();
        int new_h = gps.time.hour();
        int new_mi = gps.time.minute();
        int new_s = gps.time.second();

        // Le GPS donne l'heure UTC : heure locale = UTC - utcOff
        int offsetH = (int)utcOff;
        new_h -= offsetH;

        // Wrap-around simple pour ajustement du jour selon l'heure locale
        if (new_h >= 24) {
          new_h -= 24;
          new_d++;
          if (new_d > daysInMonth(new_m, new_y)) {
            new_d = 1;
            new_m++;
            if (new_m > 12) { new_m = 1; new_y++; }
          }
        } else if (new_h < 0) {
          new_h += 24;
          new_d--;
          if (new_d < 1) {
            new_m--;
            if (new_m < 1) { new_m = 12; new_y--; }
            new_d = daysInMonth(new_m, new_y);
          }
        }

        dt_y = new_y;
        dt_m = new_m;
        dt_d = new_d;
        dt_h = new_h;
        dt_mi = new_mi;
        dt_s = new_s;

        lastClkMs = millis(); // Resynchronisation de l'horloge interne
        timeSet = true;       // Deverrouillage des commandes GoTo !
      }
    }
  }
}

// ======================== ASTRO ============================

static void jday_split(long *days_whole, double *days_frac) {
  int uy, um, ud, uh, umi, us;
  getUTC(&uy, &um, &ud, &uh, &umi, &us);
  
  unsigned long ms = millis() - lastClkMs;
  if (ms > 2000) ms = 0;
  double sub_sec = (double)ms / 1000.0;
  
  double h = uh + umi/60.0 + (us + sub_sec)/3600.0;
  int y = uy, m = um;
  if(m <= 2) { y--; m += 12; }
  long A = y / 100;
  long B = A / 4;
  long C = 2 - A + B;
  long tempY = y + 4716;
  long E_val = (tempY * 365) + (tempY / 4);
  long tempM = m + 1;
  long F_val = (tempM * 306) / 10;
  
  long jd_whole = C + E_val + F_val + ud - 1524;
  
  *days_whole = jd_whole - 2451545;
  *days_frac = -0.5 + h/24.0;
}

static double jday() {
  long whole;
  double frac;
  jday_split(&whole, &frac);
  return (double)whole + frac + 2451545.0;
}

static double lst_offset(double offset_sec) {
  long whole;
  double frac;
  jday_split(&whole, &frac);
  frac += offset_sec / 86400.0;
  
  double jd_diff = (double)whole + frac;
  double T = jd_diff / 36525.0;
  
  double w_term = 0.98564736629 * (double)whole;
  double w_term_mod = fmod(w_term, 360.0);
  if (w_term_mod < 0) w_term_mod += 360.0;
  
  double frac_term = 360.98564736629 * frac;
  double T_term = 0.000387933 * T * T;
  
  double g = 280.46061837 + w_term_mod + frac_term + T_term;
  g = fmod(g, 360.0); if(g < 0) g += 360.0;
  g = fmod(g + siteLon, 360.0); if(g < 0) g += 360.0;
  return g / 15.0;
}

static double lst() {
  return lst_offset(0.0);
}

// ======================== LUNE ET SOLEIL ========================
// Suivi lunaire (:TL#) et solaire (:TS#) : plutot qu'une vitesse fixe, on suit
// le DEPLACEMENT calcule de l'astre depuis l'instant ou la cible a ete fixee
// (GoTo, sync, reprise du suivi) : cible(t) = cible(t0) + astre(t) - astre(t0).
// Les coordonnees du logiciel restent la reference ; seule leur derive est
// calculee ici, ce qui tolere l'ecart absolu (2' au plus) de ces formules
// abregees (Meeus, ch. 25 et 47) : en 3 h, le deplacement calcule differe de
// moins de 7" de celui d'une ephemeride complete. La Lune est vue du lieu
// (parallaxe jusqu'a 1 deg) et suivie aussi en declinaison, qui varie
// jusqu'a 6 deg par jour : une vitesse fixe ne suivait que l'angle horaire.

// (a0 + vitesse x jours) modulo 360. Le produit par les jours entiers est fait
// en entier 64 bits (nano-degres) : en flottant 32 bits (Mega), 13,18 x 9 800
// jours = 129 000 deg n'auraient plus que 0,01 deg de resolution.
static double ephArg(double a0, int64_t rateNano, long whole, double frac) {
  int64_t w = (rateNano * (int64_t)whole) % 360000000000LL;
  double a = a0 + (double)w * 1.0e-9 + (double)rateNano * 1.0e-9 * frac;
  a = fmod(a, 360.0);
  if (a < 0.0) a += 360.0;
  return a;
}

// Termes principaux de Meeus, tables 47.A et 47.B : multiples de D, M, M', F,
// longitude en 1e-6 deg, distance en m, latitude en 1e-6 deg.
struct MoonTermLR { int8_t d, m, mp, f; int32_t l, r; };
struct MoonTermB  { int8_t d, m, mp, f; int32_t b; };
static const MoonTermLR MOON_LR[] PROGMEM = {
  {0,0,1,0, 6288774,-20905355}, {2,0,-1,0,1274027,-3699111}, {2,0,0,0, 658314,-2955968},
  {0,0,2,0,  213618,  -569925}, {0,1,0,0, -185116,   48888}, {0,0,0,2,-114332,  -3149},
  {2,0,-2,0,  58793,   246158}, {2,-1,-1,0, 57066, -152138}, {2,0,1,0,  53322, -170733},
  {2,-1,0,0,  45758,  -204586}, {0,1,-1,0, -40923, -129620}, {1,0,0,0, -34720,  108743},
  {0,1,1,0,  -30383,   104755}, {2,0,0,-2,  15327,   10321}, {0,0,1,2, -12528,       0},
  {0,0,1,-2,  10980,    79661}, {4,0,-1,0,  10675,  -34782}, {0,0,3,0,  10034,  -23210},
  {4,0,-2,0,   8548,   -21636}, {2,1,-1,0,  -7888,   24208}, {2,1,0,0,  -6766,   30824},
  {1,0,-1,0,  -5163,    -8379}, {1,1,0,0,    4987,  -16675}, {2,-1,1,0,  4036,  -12831},
};
static const MoonTermB MOON_B[] PROGMEM = {
  {0,0,0,1,5128122}, {0,0,1,1,280602}, {0,0,1,-1,277693}, {2,0,0,-1,173237},
  {2,0,-1,1,  55413}, {2,0,-1,-1,46271}, {2,0,0,1,  32573}, {0,0,2,1,  17198},
  {2,0,1,-1,   9266}, {0,0,2,-1,  8822}, {2,-1,0,-1, 8216}, {2,0,-2,-1,  4324},
};

static void ecl2eq(double lam, double bet, double T, double *ra_h, double *dec_d) {
  double e = (23.4392911 - 0.0130042 * T) * DEG_TO_RAD;
  double l = lam * DEG_TO_RAD, b = bet * DEG_TO_RAD;
  double ra = atan2(sin(l) * cos(e) - tan(b) * sin(e), cos(l)) * RAD_TO_DEG;
  if (ra < 0.0) ra += 360.0;
  *ra_h = ra / 15.0;
  *dec_d = asin(sin(b) * cos(e) + cos(b) * sin(e) * sin(l)) * RAD_TO_DEG;
}

// Lune vue du lieu (topocentrique), equinoxe de la date, a maintenant + offset_sec.
static void moonTopo(double offset_sec, double *ra_h, double *dec_d) {
  long whole; double frac;
  jday_split(&whole, &frac);
  frac += offset_sec / 86400.0;
  double T = ((double)whole + frac) / 36525.0;
  double Lp = ephArg(218.3164477, 13176396476LL, whole, frac);
  double D  = ephArg(297.8501921, 12190749117LL, whole, frac);
  double M  = ephArg(357.5291092,   985600281LL, whole, frac);
  double Mp = ephArg(134.9633964, 13064992950LL, whole, frac);
  double F  = ephArg( 93.2720950, 13229350249LL, whole, frac);
  double E = 1.0 - 0.002516 * T;
  double sl = 0.0, sr = 0.0, sb = 0.0;
  for (unsigned i = 0; i < sizeof(MOON_LR) / sizeof(MOON_LR[0]); i++) {
    MoonTermLR t; memcpy_P(&t, &MOON_LR[i], sizeof(t));
    double a = (t.d * D + t.m * M + t.mp * Mp + t.f * F) * DEG_TO_RAD;
    double k = (t.m == 0) ? 1.0 : E;
    sl += (double)t.l * k * sin(a);
    sr += (double)t.r * k * cos(a);
  }
  for (unsigned i = 0; i < sizeof(MOON_B) / sizeof(MOON_B[0]); i++) {
    MoonTermB t; memcpy_P(&t, &MOON_B[i], sizeof(t));
    double a = (t.d * D + t.m * M + t.mp * Mp + t.f * F) * DEG_TO_RAD;
    sb += (double)t.b * ((t.m == 0) ? 1.0 : E) * sin(a);
  }
  double ra, dec;
  ecl2eq(Lp + sl * 1.0e-6, sb * 1.0e-6, T, &ra, &dec);
  double dist = 385000.56 + sr * 1.0e-3;                    // km

  // Parallaxe (Meeus ch. 40), altitude du lieu negligee.
  double lr = siteLat * DEG_TO_RAD;
  double u = atan(0.99664719 * tan(lr));
  double rs = 0.99664719 * sin(u), rc = cos(u);
  double sp = 6378.14 / dist;
  double H = (lst_offset(offset_sec) - ra) * 15.0 * DEG_TO_RAD;
  double d = dec * DEG_TO_RAD;
  double A = cos(d) - rc * sp * cos(H);
  double dra = atan2(-rc * sp * sin(H), A);
  *dec_d = atan2((sin(d) - rs * sp) * cos(dra), A) * RAD_TO_DEG;
  ra += dra * RAD_TO_DEG / 15.0;
  if (ra < 0.0) ra += 24.0;
  if (ra >= 24.0) ra -= 24.0;
  *ra_h = ra;
}

// Soleil, equinoxe de la date (Meeus ch. 25, precision 0,01 deg).
static void sunApp(double offset_sec, double *ra_h, double *dec_d) {
  long whole; double frac;
  jday_split(&whole, &frac);
  frac += offset_sec / 86400.0;
  double T = ((double)whole + frac) / 36525.0;
  double L0 = ephArg(280.46646, 985647360LL, whole, frac);
  double M  = ephArg(357.52911, 985600281LL, whole, frac) * DEG_TO_RAD;
  double C = (1.914602 - 0.004817 * T) * sin(M) + 0.019993 * sin(2.0 * M) + 0.000289 * sin(3.0 * M);
  ecl2eq(L0 + C - 0.00569, 0.0, T, ra_h, dec_d);
}

// Astre du mode de suivi 'rate' (1 = Lune, 2 = Soleil). Faux en sideral.
static bool bodyAt(uint8_t rate, double offset_sec, double *ra_h, double *dec_d) {
  if (rate == 1) { moonTopo(offset_sec, ra_h, dec_d); return true; }
  if (rate == 2) { sunApp(offset_sec, ra_h, dec_d);   return true; }
  return false;
}

// Cible (ra0, dec0) fixee quand l'astre etait en (eRA, eDec), deplacee comme
// lui jusqu'a maintenant + offset_sec. En sideral : la cible ne bouge pas.
static void movingTarget(double ra0, double dec0, uint8_t rate, double eRA, double eDec,
                         double offset_sec, double *ra_h, double *dec_d) {
  *ra_h = ra0; *dec_d = dec0;
  double bR, bD;
  if (!bodyAt(rate, offset_sec, &bR, &bD)) return;
  double dR = bR - eRA;
  if (dR > 12.0) dR -= 24.0;
  if (dR < -12.0) dR += 24.0;
  double ra = ra0 + dR;
  if (ra < 0.0) ra += 24.0;
  if (ra >= 24.0) ra -= 24.0;
  double dec = dec0 + (bD - eDec);
  if (dec > 90.0) dec = 90.0;
  if (dec < -90.0) dec = -90.0;
  *ra_h = ra; *dec_d = dec;
}

// Reference de la cible suivie : position de l'astre quand trkRA/trkDec ont ete
// fixes, et le mode de suivi de ce moment-la.
static double trkEphRA = 0.0, trkEphDec = 0.0;
static uint8_t trkEphRate = 0;

static void setTrkRef(double ra_h, double dec_d, uint8_t rate, double eRA, double eDec) {
  trkRA = ra_h; trkDec = dec_d;
  trkEphRate = rate; trkEphRA = eRA; trkEphDec = eDec;
  noInterrupts(); guideSumAz = 0; guideSumAlt = 0; interrupts();
}

// Toute nouvelle cible de suivi passe par ici (et non par trkRA = ...) : sinon,
// en suivi lunaire, la reference de l'astre ne correspond plus a la cible.
static void setTrk(double ra_h, double dec_d) {
  double eR = 0.0, eD = 0.0;
  bodyAt(trackRate, 0.0, &eR, &eD);
  setTrkRef(ra_h, dec_d, trackRate, eR, eD);
}

// Cible suivie a maintenant + offset_sec.
static void trackTargetAt(double offset_sec, double *ra_h, double *dec_d) {
  movingTarget(trkRA, trkDec, trkEphRate, trkEphRA, trkEphDec, offset_sec, ra_h, dec_d);
}

// Changement de mode de suivi : la cible repart de la ou elle est maintenant.
static void setTrackRate(uint8_t rate) {
  if (rate == trackRate) return;
  double r, d;
  trackTargetAt(0.0, &r, &d);
  trackRate = rate;
  setTrk(r, d);
}

// ======================== REFRACTION ========================
// L'atmosphere remonte les astres : 29' a l'horizon, 5,4' a 10 deg, 1' a 45 deg.
// Formule de Saemundsson (hauteur vraie -> apparente), a la temperature et a la
// pression du lieu : 10 deg C et 1010 hPa tant qu'on ne les donne pas par
// :SX9A,<deg C># et :SX9B,<hPa># (commandes OnStep, envoyees aussi par le pilote
// INDI, onglet meteo, et par la carte du ciel). Gardees jusqu'a l'extinction.
// L'effet reste petit : 10 deg C d'ecart changent la refraction de 3,5 %, soit
// 0,2' a 10 deg de hauteur. Un point deja synchronise n'est pas recalcule : sa
// position etait juste avec la meteo du moment.
// Appliquee au pointage comme au suivi (compensation complete). Active par
// defaut ; :Tn# la coupe, :To# ou :Tr# la remettent ; drapeau 't' de :GU#.
static double refrPressHpa = 1010.0;
static double refrTempC    = 10.0;
static bool   weatherTSet = false, weatherPSet = false, weatherHSet = false;
static double weatherHum = 0.0;
static bool refractionOn = true;

static double refrDeg(double hTrue) {
  if (hTrue < -1.0) hTrue = -1.0;      // au-dela la formule diverge : on fige sous l'horizon
  double r = 1.02 / tan((hTrue + 10.3 / (hTrue + 5.11)) * DEG_TO_RAD);   // minutes d'arc
  r *= (refrPressHpa / 1010.0) * (283.0 / (273.0 + refrTempC));
  if (r < 0.0) r = 0.0;
  return r / 60.0;
}

// Hauteur vraie a partir de la hauteur apparente (la formule va dans l'autre sens).
static double unrefract(double hApp) {
  double h = hApp;
  for (int k = 0; k < 5; k++) h = hApp - refrDeg(h);
  return h;
}

// Refraction d'un point (angle horaire, declinaison) en degres : le point glisse
// le long de son cercle vertical (vers le zenith si sens > 0). Calcul en
// vecteurs, sans cas particulier au pole ; hauteurs et declinaisons par atan2,
// precises aussi en flottant 32 bits (Mega).
static void refrHaDec(double *ha, double *dec, int sens) {
  double lr = siteLat * DEG_TO_RAD, d = *dec * DEG_TO_RAD, h = *ha * DEG_TO_RAD;
  double vx = cos(d) * cos(h), vy = -cos(d) * sin(h), vz = sin(d);
  double zx = cos(lr), zz = sin(lr);                 // zenith : AH 0, dec = latitude
  double c = zx * vx + zz * vz;                      // sinus de la hauteur
  double tx = zx - c * vx, ty = -c * vy, tz = zz - c * vz;
  double n = sqrt(tx * tx + ty * ty + tz * tz);      // cosinus de la hauteur
  if (n < 1.0e-9) return;                            // au zenith : rien a faire
  double alt = atan2(c, n) * RAD_TO_DEG;
  double dist = (sens > 0) ? refrDeg(alt) : unrefract(alt) - alt;
  // Attenuee pres du pole celeste : a 0,1 deg du pole, 1' de refraction fait
  // tourner l'axe horaire de plusieurs degres en quelques minutes, sans rien
  // gagner en precision (l'ecart reste sous 1'). Nulle au-dela de 89,8 deg.
  double fade = (89.8 - fabs(*dec)) / 0.8;
  // Au-dela de 89,8 deg, rien a deplacer : on sort sans recalculer. En flottant
  // 32 bits (Mega), cos(90 deg) vaut -4e-8 : le point refait par atan2 passait de
  // l'autre cote du pole et l'angle horaire tournait de 180 deg.
  if (fade <= 0.0) return;
  if (fade < 1.0) dist *= fade;
  double cr = cos(dist * DEG_TO_RAD), sr = sin(dist * DEG_TO_RAD) / n;
  double wx = vx * cr + tx * sr, wy = vy * cr + ty * sr, wz = vz * cr + tz * sr;
  *ha = atan2(-wy, wx) * RAD_TO_DEG;
  *dec = atan2(wz, sqrt(wx * wx + wy * wy)) * RAD_TO_DEG;
}

// AltAlt : hauteur/azimut (nord = 0, est = 90) <-> axes (e = axe 2, a = axe 1, 0..360).
// Formes en atan2, justes aussi pres des points nord et sud de l'horizon.
static void hz2altalt(double alt, double az, double *e, double *a) {
  double ca = cos(alt * DEG_TO_RAD);
  double n = ca * cos(az * DEG_TO_RAD), est = ca * sin(az * DEG_TO_RAD), u = sin(alt * DEG_TO_RAD);
  *e = atan2(n, sqrt(est * est + u * u)) * RAD_TO_DEG;
  double x = atan2(-est, u) * RAD_TO_DEG;
  if (x < 0.0) x += 360.0;
  if (x >= 360.0) x -= 360.0;
  *a = x;
}
static void altalt2hz(double e, double a, double *alt, double *az) {
  double ce = cos(e * DEG_TO_RAD);
  double n = sin(e * DEG_TO_RAD), est = -ce * sin(a * DEG_TO_RAD), u = ce * cos(a * DEG_TO_RAD);
  *alt = atan2(u, sqrt(n * n + est * est)) * RAD_TO_DEG;
  double z = atan2(est, n) * RAD_TO_DEG;
  if (z < 0.0) z += 360.0;
  if (z >= 360.0) z -= 360.0;
  *az = z;
}

// AltAlt : angle horaire / dec vraies (deg) <-> axes, en passant par le vecteur
// (nord, est, haut) : pas d'asin ni d'acos pres du zenith, ou ils perdent
// jusqu'a une minute d'arc en flottant 32 bits (Mega). Refraction sur la hauteur.
static void hadec2altalt(double ha, double dec, double *e, double *a) {
  double hr = ha * DEG_TO_RAD, dr = dec * DEG_TO_RAD, lr = siteLat * DEG_TO_RAD;
  double n = sin(dr) * cos(lr) - cos(dr) * cos(hr) * sin(lr);
  double est = -cos(dr) * sin(hr);
  double u = sin(dr) * sin(lr) + cos(dr) * cos(hr) * cos(lr);
  if (refractionOn) {
    double ch = sqrt(n * n + est * est);
    double h = atan2(u, ch) * RAD_TO_DEG;
    double h2 = (h + refrDeg(h)) * DEG_TO_RAD;
    if (ch > 1.0e-9) { double k = cos(h2) / ch; n *= k; est *= k; }
    u = sin(h2);
  }
  *e = atan2(n, sqrt(est * est + u * u)) * RAD_TO_DEG;
  double x = atan2(-est, u) * RAD_TO_DEG;
  if (x < 0.0) x += 360.0;
  if (x >= 360.0) x -= 360.0;
  *a = x;
}
// Sans refraction (les axes l'ont deja retiree) ; ha en deg, 0..360.
static void altalt2hadec(double e, double a, double *ha, double *dec) {
  double ce = cos(e * DEG_TO_RAD), lr = siteLat * DEG_TO_RAD;
  double n = sin(e * DEG_TO_RAD), est = -ce * sin(a * DEG_TO_RAD), u = ce * cos(a * DEG_TO_RAD);
  double z = n * cos(lr) + u * sin(lr);                  // vers le pole
  double x = u * cos(lr) - n * sin(lr);                  // vers l'equateur, au meridien
  *dec = atan2(z, sqrt(x * x + est * est)) * RAD_TO_DEG;
  double h = atan2(-est, x) * RAD_TO_DEG;
  if (h < 0.0) h += 360.0;
  if (h >= 360.0) h -= 360.0;
  *ha = h;
}

// Hauteur vraie (deg) d'une position d'axes (e = axe 2, a = axe 1), sans modele.
static double axesAlt(double e, double a) {
  if (mountType == 0) return e;
  double lr = (mountType == 3) ? 0.0 : siteLat * DEG_TO_RAD;   // AltAlt = equatoriale a la latitude 0
  double er = e * DEG_TO_RAD, ar = a * DEG_TO_RAD;
  double sa = sin(er) * sin(lr) + cos(er) * cos(lr) * cos(ar);
  return asin(constrain(sa, -1.0, 1.0)) * RAD_TO_DEG;
}

// Trou de la monture (keyhole), ou l'axe 1 devrait tourner trop vite : le zenith
// en AltAz (hauteur > ALT_MAX), les points nord et sud de l'horizon en AltAlt
// (|axe 2| > ALT_MAX). Rend le depassement en degres (> 0 = dans le trou).
static double keyholeOver(double e, double hAlt) {
  if (mountType == 0) return hAlt - ALT_MAX;
  if (mountType == 3) return fabs(e) - ALT_MAX;
  return -1.0;
}

// Refraction dans les coordonnees de la monture (alt, az) : sens > 0 vrai ->
// apparent, sens < 0 apparent -> vrai. AltAz : alt = hauteur ; fourche :
// az = angle horaire, alt = dec ; allemande retournee : az = AH + 180, alt = 180 - dec.
// AltAlt : passage par la hauteur et l'azimut.
static void refrMount(double *alt, double *az, int sens) {
  if (!refractionOn) return;
  if (mountType == 0) {
    *alt = (sens > 0) ? *alt + refrDeg(*alt) : unrefract(*alt);
    return;
  }
  if (mountType == 3) {
    double h, z;
    altalt2hz(*alt, *az, &h, &z);
    h = (sens > 0) ? h + refrDeg(h) : unrefract(h);
    hz2altalt(h, z, alt, az);
    return;
  }
  bool flipped = (mountType == 2) && !(*alt >= -90.0 && *alt <= 90.0);
  double ha = flipped ? *az + 180.0 : *az;
  double dec = flipped ? 180.0 - *alt : *alt;
  refrHaDec(&ha, &dec, sens);
  ha = fmod(ha, 360.0);
  if (ha < 0.0) ha += 360.0;
  if (flipped) {
    *az = fmod(ha + 180.0, 360.0);
    *alt = 180.0 - dec;
  } else {
    *az = ha;
    *alt = dec;
  }
}

// Coordonnees vraies (AD, dec de la date) -> coordonnees ideales de la monture,
// refraction comprise. Le mouvement propre de la Lune ou du Soleil n'est pas
// traite ici mais dans trackTargetAt() : offset_sec ne fait tourner que le ciel.
static void ideal_rd2aa_at(double ra, double dec, double *alt, double *az, double offset_sec) {
  double l = lst_offset(offset_sec);
  double ha_hours = l - ra;
  double ha = fmod(ha_hours * 15.0, 360.0);
  if (ha < 0.0) ha += 360.0;

  if (mountType == 3) {
    hadec2altalt(ha, dec, alt, az);
    return;
  }
  if (mountType == 1) {
    *alt = dec;
    *az = ha;
    refrMount(alt, az, +1);
    return;
  }
  if (mountType == 2) {
    if (ha >= 0.0 && ha < 180.0) {
      *az = ha;
      *alt = dec;
    } else {
      *az = fmod(ha + 180.0, 360.0);
      *alt = 180.0 - dec;
    }
    refrMount(alt, az, +1);
    return;
  }
  double hr=ha*DEG_TO_RAD,dr=dec*DEG_TO_RAD,lr=siteLat*DEG_TO_RAD;
  double sa=sin(dr)*sin(lr)+cos(dr)*cos(lr)*cos(hr);
  *alt=asin(sa)*RAD_TO_DEG;
  double ca=(sin(dr)-sin(*alt*DEG_TO_RAD)*sin(lr))/(cos(*alt*DEG_TO_RAD)*cos(lr));
  ca=constrain(ca,-1.0,1.0);
  *az=acos(ca)*RAD_TO_DEG;
  if(sin(hr)>0)*az=360.0-*az;
  refrMount(alt, az, +1);
}


// ======================== MODELE DE POINTAGE ========================
// Deux etages, dans les coordonnees de la monture : a = axe 1 (azimut ou angle
// horaire), e = axe 2 (hauteur ou declinaison ; au-dela de 90 deg du cote
// retourne d'une allemande, ou les termes changent de signe d'eux-memes).
// 1. Les defauts de la monture, ajustes par moindres carres sur les points de
//    synchro :
//      IH, ID   decalage des codeurs           da = IH            de = ID
//      P, Q     inclinaison de l'axe principal da = tan e (Q sin a - P cos a)
//               (mise en station ou calage)    de = P sin a + Q cos a
//      CH       cone (tube pas d'equerre)      da = CH sec e
//      NP       axes pas perpendiculaires      da = NP tan e
//      TF       flexion du tube, qui pique vers l'horizon (proportionnelle au
//               cosinus de la hauteur). Alt-az : de = TF cos e. Equatoriale,
//               en angle horaire h et declinaison d vraies :
//                 dh = TF cos(lat) sin h sec d
//                 dd = TF (cos(lat) cos h sin d - sin(lat) cos d)
//      FO       flexion de la fourche (fourche seulement) : de = FO cos a
//      A1S/A1C  roue de l'axe 1 decentree      da = A1S sin a + A1C cos a
//      A2S/A2C  roue de l'axe 2 decentree      de = A2S sin e + A2C cos e
//               (equatoriales : en alt-az, la hauteur ne parcourt que 90 deg,
//               ces termes s'y confondent avec ID et TF)
//    Termes pris selon le nombre de points : 1 : IH ID ; 2 : + P Q ;
//    3 : + CH NP ; 4 : + TF ; 5 : + FO ; 12 : + roues decentrees.
// 2. Ce qui reste a chaque point est interpole (IDW, distance vraie sur le
//    ciel) pour tomber juste sur les etoiles de synchro. Loin d'elles, un point
//    fictif sans ecart a PM_R0 deg fait s'effacer l'interpolation au profit des
//    seuls defauts calcules.
// Banc d'essai (tests/banc_teensy/banc_modele.cpp) : monture simulee par sa
// vraie geometrie (decalages 2 deg, mise en station 1 deg, cone 0,3 deg,
// flexion, roues decentrees), etoiles centrees a 0,5' pres.
enum { T_IH, T_ID, T_P, T_Q, T_CH, T_NP, T_TF, T_FO, T_A1S, T_A1C, T_A2S, T_A2C, PM_NPAR };
#define PM_R0   20.0
// Premier sync apres un redemarrage : au-dela de cet ecart (deg) avec le modele
// garde en memoire, la monture a ete remontee ou deplacee, le modele est efface.
#define PM_REUSE_MAX 0.25
// Synchro suspecte (mauvaise etoile centree) : a partir de 3 points, une
// synchro qui tombe a plus de PM_OUTLIER_MIN deg du modele (ou de 5 fois son
// ecart habituel) est refusee (E9). Refaite au meme endroit, elle est
// acceptee : la monture a bouge, l'ancien modele est efface.
#define PM_OUTLIER_MIN   1.5
#define PM_OUTLIER_SAME  2.0     // deg : "meme endroit" pour la confirmation
static bool pmFromMemory = false;   // modele relu en memoire, pas encore confirme par un sync
static double pmPar[PM_NPAR];   // valeurs des termes, en degres
static uint8_t pmUsed = 0;      // nombre de termes ajustes
static double pmRms = -1.0;     // ecart type des residus (deg), -1 si trop peu de points
static double pmLastErr = 0.0;  // ecart au modele de la derniere synchro (deg)
static bool pmSuspectArmed = false;
static double pmSuspectAz = 0.0, pmSuspectAlt = 0.0;

static double pmWrap(double x) {
  x = fmod(x, 360.0);
  if (x > 180.0) x -= 360.0;
  if (x <= -180.0) x += 360.0;
  return x;
}

// Angle vrai (deg) entre deux points en coordonnees monture. Le vecteur
// (cos e cos a, cos e sin a, sin e) est le meme des deux cotes d'une allemande
// (a + 180, 180 - e). Avant, la distance etait prise a plat en (a, e) : pres du
// zenith (alt-az) ou du pole, deux points voisins paraissaient tres eloignes.
// Allemande : deux points de cotes du pilier differents sont mis a 180 deg l'un
// de l'autre, car le cone et la non-perpendicularite y changent de signe.
static void pmVec(double a, double e, double *x, double *y, double *z) {
  double ce = cos(e * DEG_TO_RAD);
  *x = ce * cos(a * DEG_TO_RAD); *y = ce * sin(a * DEG_TO_RAD); *z = sin(e * DEG_TO_RAD);
}

// Angle (deg) entre deux vecteurs unite, par la corde : precis aussi pour les petits angles.
static double pmVecDist(double x1, double y1, double z1, double x2, double y2, double z2) {
  double dx = x1 - x2, dy = y1 - y2, dz = z1 - z2;
  double ch = sqrt(dx * dx + dy * dy + dz * dz) * 0.5;
  if (ch > 1.0) ch = 1.0;
  return 2.0 * asin(ch) * RAD_TO_DEG;
}

static double pmDist(double a1, double e1, double a2, double e2) {
  if (mountType == 2 && ((e1 >= -90.0 && e1 <= 90.0) != (e2 >= -90.0 && e2 <= 90.0))) return 180.0;
  double x1, y1, z1, x2, y2, z2;
  pmVec(a1, e1, &x1, &y1, &z1);
  pmVec(a2, e2, &x2, &y2, &z2);
  return pmVecDist(x1, y1, z1, x2, y2, z2);
}

// Tableaux de PM_NPAR termes (pointeurs : l'IDE Arduino recopie les prototypes
// en tete du fichier, avant la definition de PM_NPAR).
static void pmTerms(double a, double e, double *r1, double *r2) {
  for (int k = 0; k < PM_NPAR; k++) { r1[k] = 0.0; r2[k] = 0.0; }
  double ce = cos(e * DEG_TO_RAD), se = sin(e * DEG_TO_RAD);
  double cl = ce;                                   // borne : sec et tan a 87 deg
  if (fabs(cl) < 0.0523) cl = (cl < 0.0) ? -0.0523 : 0.0523;
  double sec = 1.0 / cl, tn = se / cl;
  double sa = sin(a * DEG_TO_RAD), ca = cos(a * DEG_TO_RAD);
  r1[T_IH] = 1.0;
  r2[T_ID] = 1.0;
  r1[T_P] = -ca * tn;  r2[T_P] = sa;
  r1[T_Q] = sa * tn;   r2[T_Q] = ca;
  r1[T_CH] = sec;
  r1[T_NP] = tn;
  r1[T_A1S] = sa; r1[T_A1C] = ca;
  if (mountType == 0) {
    r2[T_TF] = ce;
    return;
  }
  r2[T_A2S] = se; r2[T_A2C] = ce;
  if (mountType == 1 || mountType == 3) r2[T_FO] = ca;
  // Flexion : effet de la pesanteur, donc dans le ciel (angle horaire et dec
  // vrais), ramene aux coordonnees de la monture (de change de signe du cote
  // retourne de l'allemande, ou e = 180 - dec).
  bool flipped = (mountType == 2) && !(e >= -90.0 && e <= 90.0);
  double h = flipped ? a + 180.0 : a, d = flipped ? 180.0 - e : e;
  double sh = sin(h * DEG_TO_RAD), chh = cos(h * DEG_TO_RAD);
  double sd = sin(d * DEG_TO_RAD), cd = cos(d * DEG_TO_RAD);
  double cdl = (fabs(cd) < 0.0523) ? ((cd < 0.0) ? -0.0523 : 0.0523) : cd;
  // AltAlt : meme forme, le "pole" de la monture etant a la latitude 0 (horizon nord).
  double cp = (mountType == 3) ? 1.0 : cos(siteLat * DEG_TO_RAD);
  double sp = (mountType == 3) ? 0.0 : sin(siteLat * DEG_TO_RAD);
  r1[T_TF] = cp * sh / cdl;
  r2[T_TF] = (flipped ? -1.0 : 1.0) * (cp * chh * sd - sp * cd);
}

static void pmGeom(double a, double e, double *da, double *de) {
  double r1[PM_NPAR], r2[PM_NPAR];
  pmTerms(a, e, r1, r2);
  *da = 0.0; *de = 0.0;
  for (int k = 0; k < PM_NPAR; k++) { *da += r1[k] * pmPar[k]; *de += r2[k] * pmPar[k]; }
}

// Termes ajustes pour n points, dans l'ordre ou ils entrent.
static int pmActive(int n, uint8_t *idx) {
  int m = 0;
  if (n >= 1) { idx[m++] = T_IH; idx[m++] = T_ID; }
  if (n >= 2) { idx[m++] = T_P;  idx[m++] = T_Q; }
  if (n >= 3) { idx[m++] = T_CH; idx[m++] = T_NP; }
  if (n >= 4) idx[m++] = T_TF;
  if (n >= 5 && (mountType == 1 || mountType == 3)) idx[m++] = T_FO;
  if (n >= 12) {
    idx[m++] = T_A1S; idx[m++] = T_A1C;
    if (mountType != 0) { idx[m++] = T_A2S; idx[m++] = T_A2C; }
  }
  return m;
}

// Ajuste les termes sur les points de synchro, puis calcule les residus.
static void pmFit() {
  for (int k = 0; k < PM_NPAR; k++) pmPar[k] = 0.0;
  pmUsed = 0;
  pmRms = -1.0;
  int n = numSyncPoints;
  if (n <= 0) return;
  uint8_t idx[PM_NPAR];
  int np = pmActive(n, idx);
  // Rappel vers zero (a priori, mesures a 0,1 deg : inclinaison ~2 deg,
  // cone/NP ~1 deg, flexions ~0,25 deg, roues decentrees ~0,1 deg) : evite les
  // termes absurdes quand les points sont mal repartis. Sans effet notable des
  // que les etoiles sont ecartees. Regle sur le banc d'essai : plus faible, la
  // flexion et les roues absorbaient le bruit de centrage et degradaient le
  // pointage des montures qui n'en ont pas.
  static const double prior[PM_NPAR] = {0.0, 0.0, 0.0025, 0.0025, 0.01, 0.01, 0.16, 0.16,
                                        1.0, 1.0, 1.0, 1.0};
  double N[PM_NPAR][PM_NPAR + 1];
  for (int r = 0; r < np; r++) for (int c = 0; c <= np; c++) N[r][c] = 0.0;
  for (int i = 0; i < n; i++) {
    double r1[PM_NPAR], r2[PM_NPAR];
    pmTerms(syncPoints[i].ideal_az, syncPoints[i].ideal_alt, r1, r2);
    double y1 = pmWrap(syncPoints[i].mach_az - syncPoints[i].ideal_az);
    double y2 = pmWrap(syncPoints[i].mach_alt - syncPoints[i].ideal_alt);
    for (int r = 0; r < np; r++) {
      for (int c = 0; c < np; c++) N[r][c] += r1[idx[r]] * r1[idx[c]] + r2[idx[r]] * r2[idx[c]];
      N[r][np] += r1[idx[r]] * y1 + r2[idx[r]] * y2;
    }
  }
  for (int k = 0; k < np; k++) {
    // Alt-az : la flexion garde son ancien rappel (0,5 deg), meilleur sur le banc.
    double pr = (idx[k] == T_TF && mountType == 0) ? 0.04 : prior[idx[k]];
    N[k][k] += pr;
  }
  // Gauss avec pivot partiel
  bool ok = true;
  for (int c = 0; c < np && ok; c++) {
    int piv = c;
    for (int r = c + 1; r < np; r++) if (fabs(N[r][c]) > fabs(N[piv][c])) piv = r;
    if (fabs(N[piv][c]) < 1.0e-12) { ok = false; break; }
    if (piv != c) for (int k = 0; k <= np; k++) { double tmp = N[c][k]; N[c][k] = N[piv][k]; N[piv][k] = tmp; }
    for (int r = 0; r < np; r++) {
      if (r == c) continue;
      double f = N[r][c] / N[c][c];
      for (int k = c; k <= np; k++) N[r][k] -= f * N[c][k];
    }
  }
  if (ok) {
    for (int k = 0; k < np; k++) {
      double v = N[k][np] / N[k][k];
      if (!(fabs(v) < 15.0)) { ok = false; break; }     // aberrant (ou NaN) : on renonce
      pmPar[idx[k]] = v;
    }
  }
  if (!ok) {
    // Repli : simple decalage moyen, comme une synchro a une etoile.
    for (int k = 0; k < PM_NPAR; k++) pmPar[k] = 0.0;
    for (int i = 0; i < n; i++) {
      pmPar[T_IH] += pmWrap(syncPoints[i].mach_az - syncPoints[i].ideal_az) / n;
      pmPar[T_ID] += pmWrap(syncPoints[i].mach_alt - syncPoints[i].ideal_alt) / n;
    }
    np = 2;
  }
  pmUsed = (uint8_t)np;
  double s2 = 0.0;
  for (int i = 0; i < n; i++) {
    SyncPoint &q = syncPoints[i];
    pmVec(q.ideal_az, q.ideal_alt, &q.vx, &q.vy, &q.vz);
    q.normal = (q.ideal_alt >= -90.0 && q.ideal_alt <= 90.0);
    double da, de;
    pmGeom(syncPoints[i].ideal_az, syncPoints[i].ideal_alt, &da, &de);
    syncPoints[i].res_az = pmWrap(syncPoints[i].mach_az - syncPoints[i].ideal_az) - da;
    syncPoints[i].res_alt = pmWrap(syncPoints[i].mach_alt - syncPoints[i].ideal_alt) - de;
    double ra = syncPoints[i].res_az * cos(syncPoints[i].ideal_alt * DEG_TO_RAD);
    s2 += ra * ra + syncPoints[i].res_alt * syncPoints[i].res_alt;
  }
  // Ecart type d'un point sur le ciel (deux mesures par etoile, np inconnues).
  if (2 * n > np) pmRms = sqrt(s2 / (2 * n - np));
}

// Correction totale (machine - ideal) au point ideal (a, e).
static void pmCorr(double a, double e, double *da, double *de) {
  pmGeom(a, e, da, de);
  if (numSyncPoints == 0) return;
  double sw = 1.0 / (PM_R0 * PM_R0), s1 = 0.0, s2 = 0.0;
  // Directions des points rangees par pmFit : un seul jeu de sinus/cosinus ici
  // (cette correction est relue 6 fois a chaque lecture de la position).
  double x, y, z;
  pmVec(a, e, &x, &y, &z);
  bool normal = (e >= -90.0 && e <= 90.0);
  for (int i = 0; i < numSyncPoints; i++) {
    const SyncPoint &q = syncPoints[i];
    double d = (mountType == 2 && q.normal != normal) ? 180.0 : pmVecDist(x, y, z, q.vx, q.vy, q.vz);
    double dd = d * d;
    if (dd < 0.0001) { *da += syncPoints[i].res_az; *de += syncPoints[i].res_alt; return; }
    double w = 1.0 / dd;
    sw += w; s1 += w * syncPoints[i].res_az; s2 += w * syncPoints[i].res_alt;
  }
  *da += s1 / sw;
  *de += s2 / sw;
}

// Les points sont ranges du plus ancien au plus recent ; plein, le plus ancien
// est oublie. syncIndex (= numSyncPoints modulo MAX_SYNC_POINTS) reste ecrit en
// EEPROM comme avant.
static void pmAppend(double ia, double ie, double ma, double me) {
  if (numSyncPoints >= MAX_SYNC_POINTS) {
    for (int i = 1; i < MAX_SYNC_POINTS; i++) syncPoints[i - 1] = syncPoints[i];
    numSyncPoints = MAX_SYNC_POINTS - 1;
  }
  SyncPoint &p = syncPoints[numSyncPoints++];
  p.ideal_az = ia; p.ideal_alt = ie; p.mach_az = ma; p.mach_alt = me;
  p.res_az = 0.0; p.res_alt = 0.0;
  syncIndex = numSyncPoints % MAX_SYNC_POINTS;
}

static void pmRemoveAt(int j) {
  if (j < 0 || j >= numSyncPoints) return;
  for (int i = j + 1; i < numSyncPoints; i++) syncPoints[i - 1] = syncPoints[i];
  numSyncPoints--;
  syncIndex = numSyncPoints % MAX_SYNC_POINTS;
}

// Ancien rangement (tableau circulaire, EEPROM d'avant) -> du plus ancien au plus recent.
static void pmNormalize() {
  if (numSyncPoints < MAX_SYNC_POINTS || syncIndex == 0) { syncIndex = numSyncPoints % MAX_SYNC_POINTS; return; }
  static SyncPoint tmp[MAX_SYNC_POINTS];
  for (int i = 0; i < MAX_SYNC_POINTS; i++) tmp[i] = syncPoints[(syncIndex + i) % MAX_SYNC_POINTS];
  for (int i = 0; i < MAX_SYNC_POINTS; i++) syncPoints[i] = tmp[i];
  syncIndex = 0;
}

// Mise en station (equatoriales) ou calage (alt-az) d'apres P et Q, en degres.
// Equatoriales, hemisphere du lieu : *haut > 0 = axe polaire trop haut, *est > 0
// = axe polaire trop a l'est du pole. Alt-az : l'axe vertical penche de
// *haut degres vers l'azimut *est. Signes verifies sur le banc d'essai.
static void pmPolar(double *haut, double *est) {
  double P = pmPar[T_P], Q = pmPar[T_Q];
  if (mountType == 0) {
    *haut = sqrt(P * P + Q * Q);
    double z = atan2(P, Q) * RAD_TO_DEG;
    if (z < 0.0) z += 360.0;
    *est = z;
    return;
  }
  // P > 0 incline l'axe vers l'angle horaire -6 h au pole nord, +6 h au pole
  // sud ; Q > 0 le leve vers le zenith au nord, le baisse au sud.
  // AltAlt : l'axe 1 vise le point nord de l'horizon. *haut > 0 = bout nord de
  // l'axe trop haut, *est > 0 = bout nord de l'axe trop a l'est.
  double s = (siteLat < 0.0 && mountType != 3) ? -1.0 : 1.0;
  *haut = s * Q;
  *est = -s * P;
}

// :GXMS# -> "n,termes,ecart,haut,est,CH,NP,TF,FO,derniere#" : nombre de points,
// termes ajustes, ecart type des residus (', -1 = pas encore estimable),
// mise en station (voir pmPolar, ' ; en alt-az : inclinaison en ' et azimut en
// deg), cone, non-perpendicularite, flexions (') et ecart au modele de la
// derniere synchro refusee ou acceptee (').
static void pmReport(Print& out) {
  double haut, est;
  pmPolar(&haut, &est);
  out.print(numSyncPoints); out.write(',');
  out.print((int)pmUsed); out.write(',');
  out.print(pmRms < 0.0 ? -1.0 : pmRms * 60.0, 2); out.write(',');
  out.print(haut * 60.0, 1); out.write(',');
  out.print(mountType == 0 ? est : est * 60.0, 1); out.write(',');
  out.print(pmPar[T_CH] * 60.0, 1); out.write(',');
  out.print(pmPar[T_NP] * 60.0, 1); out.write(',');
  out.print(pmPar[T_TF] * 60.0, 1); out.write(',');
  out.print(pmPar[T_FO] * 60.0, 1); out.write(',');
  out.print(pmLastErr * 60.0, 1);
  out.write('#');
}

static void rd2mach_at(double ra, double dec, double *mach_alt, double *mach_az, double offset_sec) {
  double ideal_alt, ideal_az;
  ideal_rd2aa_at(ra, dec, &ideal_alt, &ideal_az, offset_sec);
  if (numSyncPoints == 0) {
    *mach_alt = ideal_alt;
    *mach_az = ideal_az;
    return;
  }
  double da, de;
  pmCorr(ideal_az, ideal_alt, &da, &de);
  *mach_alt = ideal_alt + de;
  *mach_az = fmod(ideal_az + da, 360.0);
  if (*mach_az < 0) *mach_az += 360.0;
}

static void rd2mach(double ra, double dec, double *mach_alt, double *mach_az) {
  rd2mach_at(ra, dec, mach_alt, mach_az, 0.0);
}

// Inverse de rd2mach : on cherche le point ideal dont la correction mene a la
// position machine (point fixe, corrections petites : 6 tours suffisent).
static void mach2rd_d(double mach_alt, double mach_az, double *ra_h, double *dec_d) {
  double ia = mach_az, ie = mach_alt;
  if (numSyncPoints > 0) {
    for (int k = 0; k < 6; k++) {
      double da, de;
      pmCorr(ia, ie, &da, &de);
      ia = mach_az - da;
      ie = mach_alt - de;
    }
    ia = fmod(ia, 360.0);
    if (ia < 0) ia += 360.0;
  }
  ideal_aa2rd_d(ie, ia, ra_h, dec_d);
}

static void mach2rd(double mach_alt, double mach_az, long *rs, long *ds) {
  double ra, dec;
  mach2rd_d(mach_alt, mach_az, &ra, &dec);
  *rs = (long)(ra * 3600.0); *ds = (long)(dec * 3600.0);
}

// Le suivi repart de la ou pointe la monture. En double : currRA est en
// secondes d'AD entieres (15"), et recaler la cible dessus apres chaque
// impulsion de guidage la faisait sauter au hasard de +-7,5" en AD, contre
// lesquels l'autoguideur se battait (vu sur le banc d'essai).
static void trkHere() {
  axesFromSteps();
  double r, d;
  mach2rd_d(currAlt, currAz, &r, &d);
  setTrk(r, d);
}

// Bascule de la refraction : les points de synchro gardent des coordonnees
// ideales coherentes (avec ou sans refraction), puis le modele est refait.
static void setRefraction(bool on) {
  if (on == refractionOn) return;
  if (on) refractionOn = true;
  for (int i = 0; i < numSyncPoints; i++)
    refrMount(&syncPoints[i].ideal_alt, &syncPoints[i].ideal_az, on ? +1 : -1);
  refractionOn = on;
  pmFit();
  pmSave();
}

// Le modele (points de synchro) est garde en memoire : apres un redemarrage
// parque, la monture pointe comme avant l'extinction. Les residus sont
// recalcules par pmFit(), seuls les points sont ecrits.
static void pmSave() {
  EEPROM.update(EEPROM_ADDR_PM, 0);                // invalide pendant l'ecriture
  EEPROM.update(EEPROM_ADDR_PM + 1, (byte)numSyncPoints);
  EEPROM.update(EEPROM_ADDR_PM + 2, (byte)syncIndex);
  EEPROM.update(EEPROM_ADDR_PM + 3, refractionOn ? 1 : 0);
  for (int i = 0; i < numSyncPoints; i++) {
    int a = EEPROM_ADDR_PM + 4 + 32 * i;
    eepromWrite(a,      syncPoints[i].ideal_az);
    eepromWrite(a + 8,  syncPoints[i].ideal_alt);
    eepromWrite(a + 16, syncPoints[i].mach_az);
    eepromWrite(a + 24, syncPoints[i].mach_alt);
  }
  EEPROM.update(EEPROM_ADDR_PM, EEPROM_PM_MAGIC);
}

static void pmClear() {
  numSyncPoints = 0; syncIndex = 0; pmFromMemory = false;
  pmSuspectArmed = false; pmLastErr = 0.0;
  pmFit();
  pmSave();
}

// Au demarrage. Le modele n'est repris que si la monture etait parquee a
// l'extinction : sinon sa position n'est plus connue et les points seraient faux.
static void pmLoad(bool wasParked) {
  numSyncPoints = 0; syncIndex = 0; pmFromMemory = false;
  if (EEPROM.read(EEPROM_ADDR_PM) == EEPROM_PM_MAGIC) {
    int n = EEPROM.read(EEPROM_ADDR_PM + 1);
    int idx = EEPROM.read(EEPROM_ADDR_PM + 2);
    bool refr = (EEPROM.read(EEPROM_ADDR_PM + 3) == 1);
    bool ok = wasParked && n >= 1 && n <= MAX_SYNC_POINTS && idx < MAX_SYNC_POINTS;
    for (int i = 0; ok && i < n; i++) {
      int a = EEPROM_ADDR_PM + 4 + 32 * i;
      SyncPoint &p = syncPoints[i];
      eepromRead(a,      p.ideal_az);
      eepromRead(a + 8,  p.ideal_alt);
      eepromRead(a + 16, p.mach_az);
      eepromRead(a + 24, p.mach_alt);
      ok = isfinite(p.ideal_az) && isfinite(p.ideal_alt) && isfinite(p.mach_az) && isfinite(p.mach_alt)
           && fabs(p.ideal_az) <= 720.0 && fabs(p.mach_az) <= 720.0
           && p.ideal_alt >= -180.0 && p.ideal_alt <= 270.0
           && p.mach_alt  >= -180.0 && p.mach_alt  <= 270.0;
    }
    if (ok) {
      numSyncPoints = n; syncIndex = idx; pmFromMemory = true;
      pmNormalize();                  // ancien rangement circulaire
      bool want = refractionOn;
      refractionOn = refr;            // coordonnees ideales telles qu'enregistrees
      if (refr != want) { setRefraction(want); return; }
    } else if (n != 0) {
      pmSave();                       // efface : il ne doit pas revenir plus tard
    }
  }
  pmFit();
}


// Coordonnees ideales de la monture -> AD/dec vraies (refraction retiree).
// Coordonnees ideales de la monture -> AD (h) / dec (deg) vraies, en double.
static void ideal_aa2rd_d(double alt, double az, double *ra_h, double *dec_d) {
  refrMount(&alt, &az, -1);
  if (mountType == 1) {  
    *dec_d = alt;
    double ra = lst() - (az / 15.0);
    while (ra < 0) ra += 24.0;
    while (ra >= 24.0) ra -= 24.0;
    *ra_h = ra;
    return;
  }
  if (mountType == 2) { 
    double dec, ha;
    double az_norm = fmod(az, 360.0);
    if (az_norm < 0) az_norm += 360.0;
    if (alt >= -90.0 && alt <= 90.0) { 
      ha = az_norm;
      dec = alt;
    } else { 
      ha = fmod(az_norm + 180.0, 360.0);
      dec = 180.0 - alt;
    }
    *dec_d = dec;
    double ra = lst() - (ha / 15.0);
    while (ra < 0) ra += 24.0;
    while (ra >= 24.0) ra -= 24.0;
    *ra_h = ra;
    return;
  }
  if (mountType == 3) {
    double ha, dec;
    altalt2hadec(alt, az, &ha, &dec);
    *dec_d = dec;
    double ra = lst() - (ha / 15.0);
    while (ra < 0) ra += 24.0;
    while (ra >= 24.0) ra -= 24.0;
    *ra_h = ra;
    return;
  }
  double ar=alt*DEG_TO_RAD,zr=az*DEG_TO_RAD,lr=siteLat*DEG_TO_RAD;
  double sd=sin(ar)*sin(lr)+cos(ar)*cos(lr)*cos(zr);
  double dec=asin(sd)*RAD_TO_DEG;
  double ch=(sin(ar)-sd*sin(lr))/(cos(dec*DEG_TO_RAD)*cos(lr));
  ch=constrain(ch,-1.0,1.0);
  double ha=acos(ch)*RAD_TO_DEG;
  if(sin(zr)>0)ha=360.0-ha;
  double ra=lst()-ha/15.0;
  if(ra<0)ra+=24.0; if(ra>=24)ra-=24.0;
  *ra_h = ra; *dec_d = dec;
}

// Meme chose en secondes d'AD et d'arc entieres (affichage, protocole LX200).
static void ideal_aa2rd(double alt, double az, long *rs, long *ds) {
  double ra, dec;
  ideal_aa2rd_d(alt, az, &ra, &dec);
  *rs = (long)(ra * 3600.0); *ds = (long)(dec * 3600.0);
}

static double getAstronomicalAlt(double ra, double dec) {
  double current_lst = lst();
  double ha_hours = current_lst - ra;
  double ha = fmod(ha_hours * 15.0, 360.0);
  if (ha < 0.0) ha += 360.0;
  double hr = ha * DEG_TO_RAD;
  double dr = dec * DEG_TO_RAD;
  double lr = siteLat * DEG_TO_RAD;
  double sa = sin(dr) * sin(lr) + cos(dr) * cos(lr) * cos(hr);
  return asin(constrain(sa, -1.0, 1.0)) * RAD_TO_DEG;
}

static double getPhysicalAlt() {
  if (mountType == 0) {
    return currAlt;
  }
  if (mountType == 3) return axesAlt(currAlt, currAz);
  double ha, dec;
  if (mountType == 1) { 
    ha = currAz;
    dec = currAlt;
  } else { 
    double az_norm = fmod(currAz, 360.0);
    if (az_norm < 0) az_norm += 360.0;
    if (currAlt >= -90.0 && currAlt <= 90.0) {
      ha = az_norm;
      dec = currAlt;
    } else { 
      ha = fmod(az_norm + 180.0, 360.0);
      dec = 180.0 - currAlt;
    }
  }
  double hr = ha * DEG_TO_RAD;
  double dr = dec * DEG_TO_RAD;
  double lr = siteLat * DEG_TO_RAD;
  double sa = sin(dr) * sin(lr) + cos(dr) * cos(lr) * cos(hr);
  return asin(constrain(sa, -1.0, 1.0)) * RAD_TO_DEG;
}

static double getPhysicalAz() {
  if (mountType == 0) {
    return currAz;
  }
  if (mountType == 3) { double h, z; altalt2hz(currAlt, currAz, &h, &z); return z; }
  double ha, dec;
  if (mountType == 1) { 
    ha = currAz;
    dec = currAlt;
  } else { 
    double az_norm = fmod(currAz, 360.0);
    if (az_norm < 0) az_norm += 360.0;
    if (currAlt >= -90.0 && currAlt <= 90.0) {
      ha = az_norm;
      dec = currAlt;
    } else { 
      ha = fmod(az_norm + 180.0, 360.0);
      dec = 180.0 - currAlt;
    }
  }
  double hr = ha * DEG_TO_RAD;
  double dr = dec * DEG_TO_RAD;
  double lr = siteLat * DEG_TO_RAD;
  double sa = sin(dr) * sin(lr) + cos(dr) * cos(lr) * cos(hr);
  double alt = asin(constrain(sa, -1.0, 1.0)) * RAD_TO_DEG;
  
  double ca = (sin(dr) - sin(alt * DEG_TO_RAD) * sin(lr)) / (cos(alt * DEG_TO_RAD) * cos(lr));
  ca = constrain(ca, -1.0, 1.0);
  double az = acos(ca) * RAD_TO_DEG;
  if (sin(hr) > 0) az = 360.0 - az;
  return az;
}

static void astronomy_aa2rd(double alt, double az, long *rs, long *ds) {
  double ar=alt*DEG_TO_RAD,zr=az*DEG_TO_RAD,lr=siteLat*DEG_TO_RAD;
  double sd=sin(ar)*sin(lr)+cos(ar)*cos(lr)*cos(zr);
  double dec=asin(sd)*RAD_TO_DEG;
  double ch=(sin(ar)-sd*sin(lr))/(cos(dec*DEG_TO_RAD)*cos(lr));
  ch=constrain(ch,-1.0,1.0);
  double ha=acos(ch)*RAD_TO_DEG;
  if(sin(zr)>0)ha=360.0-ha;
  double ra=lst()-ha/15.0;
  while(ra<0)ra+=24.0; while(ra>=24.0)ra-=24.0;
  *rs=(long)(ra*3600.0); *ds=(long)(dec*3600.0);
}

static void rd2aa_same_pier(double ra, double dec, double *alt, double *az) {
  double l = lst_offset(0.0);
  double ha_hours = l - ra;
  double ha = fmod(ha_hours * 15.0, 360.0);
  if (ha < 0.0) ha += 360.0;
  
  if (mountType == 1) { 
    *alt = dec;
    *az = ha;
    return;
  }
  if (mountType == 2) { 
    bool currentIsNormal = (currAlt >= -90.0 && currAlt <= 90.0);
    if (currentIsNormal) { 
      *az = ha;
      *alt = dec;
    } else { 
      *az = fmod(ha + 180.0, 360.0);
      *alt = 180.0 - dec;
    }
    return;
  }
  
  double hr=ha*DEG_TO_RAD,dr=dec*DEG_TO_RAD,lr=siteLat*DEG_TO_RAD;
  double sa=sin(dr)*sin(lr)+cos(dr)*cos(lr)*cos(hr);
  *alt=asin(sa)*RAD_TO_DEG;
  double ca=(sin(dr)-sin(*alt*DEG_TO_RAD)*sin(lr))/(cos(*alt*DEG_TO_RAD)*cos(lr));
  ca=constrain(ca,-1.0,1.0);
  *az=acos(ca)*RAD_TO_DEG;
  if(sin(hr)>0)*az=360.0-*az;
}

// ======================== MOTEURS ==========================

static inline void stepPulse(uint8_t pin) {
  digitalWriteFast(pin, HIGH);
  delayMicroseconds(1);
  digitalWriteFast(pin, LOW);
}

#define DIR_SETUP_US  5   // etablissement DIR avant PUL (DM556/DM860)
#define STEP_PULSE_US 3   // largeur d'impulsion PUL cote ISR

// ------------------- DIRECTION DES AXES : POINT UNIQUE ---------------------
// Toute ecriture de AZ_DIR / ALT_DIR passe par setDirAz() / setDirAlt() :
// ISR de suivi, guidage, GOTO et mouvement manuel. Rien d'autre ne doit
// toucher ces broches, sinon le cache ci-dessous devient faux et l'axe part
// a l'envers sans que personne ne le detecte (le compteur de pas, lui,
// continue de compter dans le bon sens).
//
// On memorise le NIVEAU reellement ecrit, et non la direction logique : si
// azReversed / altReversed change en cours de session, le niveau recalcule
// differe du cache et la broche est bien reecrite.
// -1 = etat inconnu depuis le boot, force la premiere ecriture.
volatile uint16_t pendingBacklashAz = 0;
volatile uint16_t pendingBacklashAlt = 0;
volatile bool inISR = false;
static volatile int8_t lastLvlAz  = -1;
static volatile int8_t lastLvlAlt = -1;

static inline void setDirAz(int8_t dir) {
  int8_t lvl = ((dir > 0) ^ azReversed) ? 1 : 0;
  if (lvl == lastLvlAz) return;        // deja au bon niveau : pas de delai
  digitalWrite(AZ_DIR, lvl ? HIGH : LOW);
  bool applyBacklash = (lastLvlAz != -1);
  lastLvlAz = lvl;
  delayMicroseconds(DIR_SETUP_US);     // etablissement avant le prochain PUL
  if (applyBacklash && backlashAz > 0) {
      if (inISR) {
          pendingBacklashAz += backlashAz;
      } else {
          for(uint16_t i=0; i<backlashAz; i++) {
              digitalWriteFast(AZ_STEP, HIGH); delayMicroseconds(3);
              digitalWriteFast(AZ_STEP, LOW); delayMicroseconds(3);
          }
      }
  }
}

static inline void setDirAlt(int8_t dir) {
  int8_t lvl = ((dir > 0) ^ altReversed) ? 1 : 0;
  if (lvl == lastLvlAlt) return;
  digitalWrite(ALT_DIR, lvl ? HIGH : LOW);
  bool applyBacklash = (lastLvlAlt != -1);
  lastLvlAlt = lvl;
  delayMicroseconds(DIR_SETUP_US);
  if (applyBacklash && backlashAlt > 0) {
      if (inISR) {
          pendingBacklashAlt += backlashAlt;
      } else {
          for(uint16_t i=0; i<backlashAlt; i++) {
              digitalWriteFast(ALT_STEP, HIGH); delayMicroseconds(3);
              digitalWriteFast(ALT_STEP, LOW); delayMicroseconds(3);
          }
      }
  }
}

static inline void stepAxisAz(int8_t dir) {
  setDirAz(dir);
  digitalWriteFast(AZ_STEP, HIGH);
  delayMicroseconds(STEP_PULSE_US);
  digitalWriteFast(AZ_STEP, LOW);
}

static inline void stepAxisAlt(int8_t dir) {
  setDirAlt(dir);
  digitalWriteFast(ALT_STEP, HIGH);
  delayMicroseconds(STEP_PULSE_US);
  digitalWriteFast(ALT_STEP, LOW);
}

static void enableMotors(bool en) {
  if (alarmActive && en) {
    digitalWrite(AZ_EN, HIGH);
    digitalWrite(ALT_EN, HIGH);
    return;
  }
  digitalWrite(AZ_EN,en?LOW:HIGH); digitalWrite(ALT_EN,en?LOW:HIGH);
}

static void formatRaDec(long ra_s, long dec_s) {
  long r = ra_s; if(r<0)r+=86400; if(r>=86400)r-=86400;
  sprintf(lxRA,"%02d:%02d:%02d#",(int)(r/3600),(int)((r%3600)/60),(int)(r%60));
  long ad = abs(dec_s);
  sprintf(lxDEC,"%c%02d*%02d:%02d#",dec_s>=0?'+':'-',
          (int)(ad/3600),(int)((ad%3600)/60),(int)(ad%60));
}

// currAz/currAlt depuis les compteurs de pas, sans les effets de bord de updatePos().
static void axesFromSteps() {
  noInterrupts();
  long aP = azPos, lP = altPos;
  interrupts();
  aP -= pecOffsetSteps(aP);   // angle vrai de l'axe 1 (PEC)
  currAz=(double)aP/AZ_PPD;
  while(currAz<0)currAz+=360.0; while(currAz>=360)currAz-=360.0;
  currAlt=(double)lP/ALT_PPD;
  if (mountType == 0) {
    if(currAlt < -90.0) currAlt = -90.0;
    if(currAlt >  90.0) currAlt =  90.0;
  } else if (mountType == 2) {
    // Allemande : [-90, 270[, comme les cibles (180 - dec du cote retourne).
    // Ramene a +-180, une dec negative retournee (191 deg pour -11) devenait
    // -169 : :GD# renvoyait +349 deg et la synchro enregistrait 360 deg d'ecart.
    while(currAlt < -90.0) currAlt += 360.0;
    while(currAlt >= 270.0) currAlt -= 360.0;
  } else {
    while(currAlt < -180.0) currAlt += 360.0;
    while(currAlt >  180.0) currAlt -= 360.0;
  }
}

static void updatePos() {
  axesFromSteps();
  mach2rd(currAlt,currAz,&currRA,&currDEC);
  formatRaDec(currRA, currDEC);

  double physAlt = getPhysicalAlt();
  if (physAlt < ALT_MIN || keyholeOver(currAlt, physAlt) > 0.0) {
    if (physAlt < ALT_MIN) {
      if (tracking) {
        tracking = false;
        alarmActive = false;
        slewToAA(homeAlt(mountType), homeAz(mountType));
        alarmActive = true;
        parked = true;
        enableMotors(false);
        saveStateToEEPROM();
      }
    }
    if (tracking) {
      tracking = false;
    }
    limitHit = true;
  } else {
    limitHit = false;
  }
}

// Changement de mecanique (pas moteur, micro-pas, rapports) : les compteurs de
// pas sont convertis pour que la monture garde le meme angle. Sans cela, l'angle
// lu changeait dans le rapport des PPD (90 deg devenaient 5273 deg en passant de
// 750:1 en 1/125 a 100:1 en 1/16) et le GoTo ou le parking suivant faisait faire
// des tours a l'axe.
static void changeMechanics() {
  double oldAzPPD = AZ_PPD, oldAltPPD = ALT_PPD;
  recalculatePPD();
  if (AZ_PPD != oldAzPPD || ALT_PPD != oldAltPPD) { pmClear(); pecClear(); }   // mesures faites avec l'ancienne mecanique
  noInterrupts();
  azPos  = lround((double)azPos  * AZ_PPD  / oldAzPPD);
  altPos = lround((double)altPos * ALT_PPD / oldAltPPD);
  interrupts();
  updatePos();
}

// ======================== PARSER OUT INLINE PENDANT SLEW ===

static void processCmd(const char* cmd, uint8_t ci, Print& out);

// Lit tout ce qui est arrive, mais traite AU PLUS UNE commande par appel : une
// commande coute quelques dizaines de microsecondes, a ne pas cumuler entre deux
// pas. Le reste attend dans le tampon du port l'appel suivant. Avant, un seul
// caractere etait lu par appel : ":GX96#" attendait 6 appels (~95 ms en GoTo, bien
// plus en debut de rampe), au-dela des 100 ms du driver INDI ("Communication error").
static void slewServeOne(Stream& in, Print& out, char* buf, uint8_t& bi) {
  while(in.available()) {
    char c = in.read();
    if(c==' '||c=='\r') continue;
    if(c==6) {
      if (mountType == 2) out.write('G');
      else if (mountType == 1) out.write('P');
      else out.write('A');
      continue;
    }
    if(c=='#'||c=='\n') {
      buf[bi]='\0';
      bool isCmd = (bi>0 && buf[0]==':');
      if(isCmd) {
        if(buf[1]=='Q' || buf[1]=='K') {
          slewAbort = true;
        }
        processCmd(buf, bi, out);
      }
      bi=0;
      if(isCmd) return;
      continue;
    }
    if(bi<CMD_MAX-1) buf[bi++]=c; else bi=0;
  }
}

// ======================== SLEW =============================

// === PLAGE DE L'AXE 1 : le passe-cable interne de la monture ne doit pas vriller ===
// azPos n'est jamais replie : c'est la vraie position de l'axe, cables compris. currAz, lui, est replie sur 0..360.
// ForkEq   : l'angle horaire d'axe reste dans ]-180, +180] ; un GoTo ne passe jamais par 12 h sous le pole
//            (ni trajet sous l'horizon, ni tour de cables qui s'accumule d'un GoTo a l'autre).
// AltAlt   : pareil ; le ciel visible tient dans -90..+90 sur l'axe 1.
// AltAz    : plus court chemin, sauf s'il emmene l'axe au-dela de +/-AZ_WRAP_MAX : on repart dans l'autre sens.
// GermanEq : inchange (plus court chemin, le retournement au meridien gere la plage).
static double wrap180(double a) {
  a = fmod(a, 360.0);
  if (a > 180.0) a -= 360.0;
  if (a <= -180.0) a += 360.0;
  return a;
}

static double azAxisDeg() {
  long p = azPos;
  return (double)(p - pecOffsetSteps(p)) / AZ_PPD;
}

// Angle reel de l'axe 2 (sans le ramener a +-180), voir slewToAA().
static double altAxisDeg() {
  noInterrupts();
  long p = altPos;
  interrupts();
  return (double)p / ALT_PPD;
}

static double azSlewDelta(double tAz) {
  // AltAlt comme la fourche : axe 1 dans ]-180, +180], jamais par 180 (tube sous l'horizon).
  if (mountType == 1 || mountType == 3) return wrap180(tAz) - azAxisDeg();
  double azD = tAz - currAz;
  if (azD > 180.0) azD -= 360.0;
  if (azD < -180.0) azD += 360.0;
  if (mountType == 0) {
    double fin = azAxisDeg() + azD;
    if (fin > AZ_WRAP_MAX) azD -= 360.0;
    else if (fin < -AZ_WRAP_MAX) azD += 360.0;
  }
  return azD;
}

// Recalage (sync) : l'axe n'a pas bouge, on garde le representant de az le plus proche de sa position reelle.
static long azPosFromAz(double az) {
  if (mountType == 2) return (long)(az * AZ_PPD);
  double cur = azAxisDeg();
  return (long)((cur + wrap180(az - cur)) * AZ_PPD);
}

static void clk();

// Rampe du GoTo (frequences de pas de depart et de croisiere, pas d'acceleration),
// partagee par slewToAA() et estimateSlewSec().
static void slewRampParams(unsigned long maxS, double *fs, double *ft, unsigned long *accel) {
  double f_start = 1.0e6 / MAX_DELAY;
  double f_target = 1.0e6 / stepDelaySlew;
  // Depart de rampe plafonne en vitesse d'axe : 2 kHz font 0,04 deg/s a 53 333 pas/deg (750:1 en 1/128), mais
  // 1,6 deg/s d'un coup a 1 280 pas/deg (144:1 en 1/16), un a-coup qui charge les dentures. Sans effet si PPD > 4 444.
  double ppdMin = (AZ_PPD < ALT_PPD) ? AZ_PPD : ALT_PPD;
  double f_soft = RAMP_START_DEG_S * ppdMin;
  if (f_soft < f_start) f_start = (f_soft < 20.0) ? 20.0 : f_soft;
  if (f_start > f_target) f_start = f_target;
  unsigned long a = (unsigned long)(0.5 * (f_start + f_target) * 5.0);
  if (2 * a > maxS) a = maxS / 2;
  *fs = f_start; *ft = f_target; *accel = a;
}

// GoTo anticipe : le ciel tourne de 15"/s, et un GoTo de 30 s arrivait 7,5' a
// cote, rattrape ensuite par le suivi. On vise donc la ou sera l'objet a
// l'arrivee. Duree estimee d'apres la rampe, corrigee par un facteur appris sur
// les GoTo precedents (boucle de service, pas par pas des deux axes).
static double slewTimeFactor = 1.0;
static double slewEstSec = 0.0;     // estimation du GoTo qui demarre, lue par slewToAA()

static double estimateSlewSec(double tAlt, double tAz) {
  axesFromSteps();
  double azD = azSlewDelta(tAz);
  unsigned long aAS = labs((long)(azD * AZ_PPD));
  unsigned long aLS = labs((long)((tAlt - altAxisDeg()) * ALT_PPD));
  unsigned long maxS = max(aAS, aLS);
  if (maxS == 0) return 0.0;
  double fs, ft; unsigned long acc;
  slewRampParams(maxS, &fs, &ft, &acc);
  double tAcc = (ft > fs * 1.0001) ? (double)acc * log(ft / fs) / (ft - fs) : (double)acc / ft;
  return 2.0 * tAcc + (double)(maxS - 2 * acc) / ft;
}

static int slewToAA(double tAlt, double tAz) {
  double estSec = slewEstSec;   // propre a ce GoTo : remis a zero tout de suite
  slewEstSec = 0.0;
  if (alarmActive || slewing) return 0;
  double startPhysAlt = getPhysicalAlt();
  double targetAlt = tAlt;
  if (mountType == 1 || mountType == 2) {
    double hr = tAz * DEG_TO_RAD;
    double dr = tAlt * DEG_TO_RAD;
    double lr = siteLat * DEG_TO_RAD;
    double sa = sin(dr) * sin(lr) + cos(dr) * cos(lr) * cos(hr);
    targetAlt = asin(constrain(sa, -1.0, 1.0)) * RAD_TO_DEG;
  } else if (mountType == 3) {
    targetAlt = axesAlt(tAlt, tAz);
  }
  double targetPhysAlt = targetAlt;
  if (targetAlt < ALT_MIN - 0.01 || keyholeOver(tAlt, targetAlt) > 0.01) {
    limitHit = true;
    return 0;
  }
  limitHit=false;
  // currAz/currAlt datent du dernier updatePos(), jusqu'a 200 ms de suivi plus tot, et
  // plus du tout rafraichis apres :Td. Le trajet doit partir de la position reelle.
  axesFromSteps();
  const double startE = currAlt;
  double azD=azSlewDelta(tAz);
  long azS=(long)(azD*AZ_PPD);
  // Depuis l'angle reel de l'axe, pas depuis currAlt ramene a +-180 : en
  // allemande retournee, une dec negative donne 180 - dec > 180 (191 deg pour
  // -11 deg), lu -169 dans currAlt. Le GoTo suivant faisait alors tourner l'axe
  // de 290 deg dans le mauvais sens, tube sous l'horizon, puis alarme et parking.
  long altS=(long)((tAlt-altAxisDeg())*ALT_PPD);
  unsigned long aAS=abs(azS),aLS=abs(altS);
  unsigned long maxS=max(aAS,aLS);
  if(maxS==0)return 1;

  long startRA=currRA, startDEC=currDEC;
  long endRA, endDEC;
  mach2rd(tAlt, tAz, &endRA, &endDEC);
  long deltaRA=endRA-startRA;
  if(deltaRA>43200) deltaRA-=86400;
  if(deltaRA<-43200) deltaRA+=86400;
  long deltaDEC=endDEC-startDEC;

  long azStart=azPos, altStart=altPos;
  slewAbort=false;
  enableMotors(true); slewing=true;
  // DIR pose apres slewing=true : tant que le drapeau n'est pas leve, l'ISR
  // de suivi peut encore emettre un pas et reprendre la main sur la broche.
  setDirAz(azS >= 0 ? 1 : -1);
  setDirAlt(altS >= 0 ? 1 : -1);
  digitalWrite(LED_BUILTIN,HIGH);

  unsigned long minDelay = stepDelaySlew;
  double f_start, f_target;
  unsigned long accel;
  slewRampParams(maxS, &f_start, &f_target, &accel);
  unsigned long slewT0 = millis();

  uint16_t ramp_table[100];
  if (accel > 0) {
    for (int j = 0; j < 100; j++) {
      double f = f_start + (f_target - f_start) * j / 99.0;
      ramp_table[j] = (uint16_t)(1.0e6 / f);
    }
  }

  unsigned long dl;
  unsigned long lastUpdTime=millis();
  bool interrupted=false;
  bool interrupting=false;

  static char sbUsb[CMD_MAX]; static uint8_t sbiUsb=0;
  static char sbRj [CMD_MAX]; static uint8_t sbiRj=0;
  static char sbPc[CMD_MAX];  static uint8_t sbiPc=0;
  sbiUsb=0; sbiRj=0; sbiPc=0;

  // maxS raccourcit en cas d'abandon ; le rapport entre les axes, lui, ne doit pas
  // changer : bresS reste le denominateur. azCnt/altCnt comptent les impulsions
  // reellement emises, seule source de la position a l'arrivee comme a l'abandon.
  const unsigned long bresS = maxS;
  unsigned long azCnt = 0, altCnt = 0;
  unsigned long err = bresS / 2;
  bool azIsMajor = (aAS >= aLS);

  // Sert les ports et traite une demande d'arret ; true = sortir tout de suite.
  unsigned long lastServeUs = micros();
  auto slewServe = [&](unsigned long i) -> bool {
    slewServeOne(Serial,  Serial,  sbUsb, sbiUsb);
    slewServeOne(Serial3, Serial3, sbRj,  sbiRj);
    slewServeOne(Serial6, Serial6, sbPc,  sbiPc);
    lastServeUs = micros();
    if(slewAbort && !interrupting) {
      interrupting = true;
      interrupted = true;
      unsigned long remaining_slew = maxS - i;
      unsigned long decelSteps = (i < accel) ? i : accel;
      if (decelSteps > remaining_slew) decelSteps = remaining_slew;
      if (decelSteps > 0) maxS = i + decelSteps;
      else return true;
    }
    return false;
  };

  for(unsigned long i=0;i<maxS;i++){
    unsigned long loopStart = micros();

    if(accel == 0) {
      dl = minDelay;
    } else if(interrupting) {
      // Avant le test de l'acceleration : un abandon en debut de rampe doit freiner.
      unsigned long remaining = maxS - 1 - i;
      int idx = (int)((remaining * 99UL) / accel);
      dl = ramp_table[idx];
    } else if(i < accel) {
      int idx = (int)((i * 99UL) / accel);
      dl = ramp_table[idx];
    } else if(i >= maxS - accel) {
      unsigned long remaining = maxS - 1 - i;
      int idx = (int)((remaining * 99UL) / accel);
      dl = ramp_table[idx];
    } else {
      dl = minDelay;
    }

    if (azIsMajor) {
      stepPulse(AZ_STEP); azCnt++;
      err += aLS;
      if (err >= bresS) {
        err -= bresS;
        stepPulse(ALT_STEP); altCnt++;
      }
    } else {
      stepPulse(ALT_STEP); altCnt++;
      err += aAS;
      if (err >= bresS) {
        err -= bresS;
        stepPulse(AZ_STEP); azCnt++;
      }
    }

    if ((i & 31) == 0) {
      updateBuzzer();
    }

    unsigned long nowMs = millis();
    if(i == 0 || i == maxS - 1 || nowMs - lastUpdTime >= 200){
      lastUpdTime = nowMs;
      long azLive  = azStart  + ((azS  >= 0) ? (long)azCnt  : -(long)azCnt);
      long altLive = altStart + ((altS >= 0) ? (long)altCnt : -(long)altCnt);
      currAz = (double)azLive / AZ_PPD;
      while(currAz<0)currAz+=360.0; while(currAz>=360)currAz-=360.0;
      currAlt = (double)altLive / ALT_PPD;
      long iRA=startRA+(long)((double)deltaRA*i/bresS);
      long iDEC=startDEC+(long)((double)deltaDEC*i/bresS);
      formatRaDec(iRA, iDEC);

      double physAlt = getPhysicalAlt();
      if (physAlt < ALT_MIN || keyholeOver(currAlt, physAlt) > 0.0) {
        bool triggerLower = (physAlt < ALT_MIN && targetPhysAlt < startPhysAlt);
        // Trou : on n'arrete que si le GoTo s'y enfonce (AltAz : vers le zenith ;
        // AltAlt : |axe 2| qui grandit).
        bool triggerUpper = (keyholeOver(currAlt, physAlt) > 0.0) &&
                            ((mountType == 0) ? (targetPhysAlt > startPhysAlt) : (fabs(tAlt) > fabs(startE)));
        if (triggerLower || triggerUpper) {
          limitHit = true;
          if (triggerLower) {
            alarmActive = true;
            if (!parked) {
              parked = true;
              enableMotors(false);
              saveStateToEEPROM();
            }
          }
          slewing = false;
          interrupted = true;
          break;
        }
      }
    }

    if ((i & 31) == 0) {
      if (slewServe(i)) break;
    }

    // Attente du pas suivant. Quand elle est longue (debut et fin de rampe, jusqu'a
    // 50 ms par pas au depart doux), les ports sont servis pendant l'attente, au moins
    // toutes les millisecondes : sinon une commande, et meme un Stop, attendait
    // 32 pas, soit plus d'une seconde. SLEW_SERVE_MARGIN_US laisse le temps de
    // traiter une commande sans retarder le pas.
    bool stopNow = false;
    for (;;) {
      unsigned long elapsed = micros() - loopStart;
      if (elapsed >= dl) break;
      unsigned long left = dl - elapsed;
      if (left <= SLEW_SERVE_MARGIN_US) { delayMicroseconds(left); break; }
      if (micros() - lastServeUs >= 1000UL) {
        if (slewServe(i)) { stopNow = true; break; }
        continue;
      }
      unsigned long w = left - SLEW_SERVE_MARGIN_US;
      delayMicroseconds(w < 100 ? w : 100);
    }
    if (stopNow) break;
  }

  long azDelta  = (azS  >= 0) ?  (long)azCnt  : -(long)azCnt;
  long altDelta = (altS >= 0) ?  (long)altCnt : -(long)altCnt;
  azPos  = azStart  + azDelta;
  altPos = altStart + altDelta;

  digitalWrite(LED_BUILTIN,LOW);
  // L'horloge ne tourne que dans loop() : sans ce rattrapage, l'AD lue ici serait
  // en retard de toute la duree du trajet.
  clk();
  trackRestartAfterSlew();
  slewAbort=false; slewing=false; updatePos();
  if (!interrupted && estSec > 1.0) {
    double r = (millis() - slewT0) / 1000.0 / estSec;
    r = constrain(r, 0.5, 3.0);
    slewTimeFactor = 0.6 * slewTimeFactor + 0.4 * r;
  }
  // Abandon : le suivi repart d'ici, pas de la cible precedente, que :MS ne remplace
  // qu'en cas d'arrivee.
  if (interrupted && tracking) force_tracking_rebase = true;
  saveStateToEEPROM();
  if(!interrupted && maxS > 0) playArrivalMelody();
  return interrupted ? 0 : 1;
}

// ======================== SUIVI (ISR IntervalTimer @ 10 kHz) ============================
static volatile long az_accum = 0;
static volatile long alt_accum = 0;
// Increment signe ajoute a l'accumulateur a chaque tick, en ppm de pas.
// Precalcule dans doTrack() : l'ISR ne fait plus qu'une addition. La paire
// magnitude/sens d'origine imposait un produit 32 bits par +-1 a chaque tick,
// soit un appel a __mulsi3 sur AVR, 10 000 fois par seconde et par axe, pour
// des operandes qui ne changent que toutes les 200 ms.
static volatile long az_add_s  = 0;
static volatile long alt_add_s = 0;

// ---------------------- GUIDAGE IMPULSIONNEL (non bloquant) ----------------
// Le guidage n'ecrit plus jamais directement sur les broches : il injecte un
// increment signe dans l'accumulateur de l'ISR. Plus de course sur DIR, plus
// de boucle bloquante, et la vitesse est derivee du sideral et des pas/degre.
#define ISR_HZ             10000UL      // doit correspondre a trackingTimer.begin()
#define SIDEREAL_ARCSEC_S  15.0410686   // vitesse siderale

static double guideRate = 0.5;          // x sideral (0.5 = standard PHD2/Ekos)

static volatile long   guideTicksAz  = 0;   // ticks ISR restants
static volatile long   guideTicksAlt = 0;
static volatile long   guideAddAz    = 0;   // increment signe, ppm de pas / tick
static volatile long   guideAddAlt   = 0;
static volatile bool   guidePendingRebase = false;


void doTrackingISR() {
  inISR = true;
  if (pendingBacklashAz > 0) {
    digitalWriteFast(AZ_STEP, HIGH); delayMicroseconds(STEP_PULSE_US); digitalWriteFast(AZ_STEP, LOW);
    pendingBacklashAz--;
  }
  if (pendingBacklashAlt > 0) {
    digitalWriteFast(ALT_STEP, HIGH); delayMicroseconds(STEP_PULSE_US); digitalWriteFast(ALT_STEP, LOW);
    pendingBacklashAlt--;
  }
  if (pendingBacklashAz > 0 || pendingBacklashAlt > 0) {
    inISR = false;
    return;
  }
  const bool motionOK = tracking && !slewing && !alarmActive;

  // Le decompte du guidage court quoi qu'il arrive. Si l'etat change en cours
  // d'impulsion (suivi coupe, alarme levee, bouton de direction tenu), les
  // ticks doivent quand meme s'ecouler : autrement ils restent armes
  // indefiniment et l'impulsion repart au prochain changement d'etat. Seule
  // la CONTRIBUTION au mouvement est conditionnee par motionOK.
  long guideNetAz = 0, guideNetAlt = 0;
  if (guideTicksAz > 0) {
    if (motionOK && azMove == 0) { guideNetAz = guideAddAz; guideSumAz += guideNetAz; }
    if (--guideTicksAz == 0) guideAddAz = 0;
  }
  if (guideTicksAlt > 0) {
    if (motionOK && altMove == 0) { guideNetAlt = guideAddAlt; guideSumAlt += guideNetAlt; }
    if (--guideTicksAlt == 0) guideAddAlt = 0;
  }
  // Fin d'impulsion : guiding retombe ici et non dans doTrack(), qui sort en
  // amont des que le suivi est coupe et ne le verrait donc jamais.
  if (guiding && guideTicksAz == 0 && guideTicksAlt == 0) {
    guiding = false;
    guidePendingRebase = true;
  }

  // ---------------------------- Axe AZ / AD ---------------------------------
  if (azMove == 0) {
    long net = guideNetAz;
    if (motionOK) net += az_add_s;
    if (net != 0) {
      az_accum += net;
      if (az_accum >= 1000000L) {
        az_accum -= 1000000L;
        stepAxisAz(1);
        azPos += 1;
      } else if (az_accum <= -1000000L) {
        az_accum += 1000000L;
        stepAxisAz(-1);
        azPos -= 1;
      }
    }
  }

  // --------------------------- Axe ALT / DEC --------------------------------
  if (altMove == 0) {
    long net = guideNetAlt;
    if (motionOK) net += alt_add_s;
    if (net != 0) {
      alt_accum += net;
      int8_t d = 0;
      if (alt_accum >= 1000000L)       { alt_accum -= 1000000L; d =  1; }
      else if (alt_accum <= -1000000L) { alt_accum += 1000000L; d = -1; }
      if (d != 0) {
        long nextAlt = altPos + d;
        double nA = (double)nextAlt / ALT_PPD;
        if ((mountType == 0 && (nA < ALT_MIN || nA > ALT_MAX)) ||
            (mountType == 3 && fabs(nA) > ALT_MAX)) {
          limitHit = true;
          tracking = false;
          // Butee : on avorte l'impulsion sur LES DEUX axes et on fait
          // retomber guiding ici. tracking vient de passer a false, donc
          // doTrack() sortira en amont et ne traitera pas le rebase ; on
          // desarme aussi guidePendingRebase, il n'y a plus rien a recaler
          // (la reprise du suivi repassera par trkStartLST == 0).
          guideTicksAz  = 0; guideAddAz  = 0;
          guideTicksAlt = 0; guideAddAlt = 0;
          guiding = false;
          guidePendingRebase = false;
          guideSumAz = 0; guideSumAlt = 0;
        } else {
          stepAxisAlt(d);
          altPos = nextAlt;
        }
      }
    }
  }
  inISR = false;
}

// ======================== PEC (erreur periodique de la vis) ========================
// Une vis sans fin un peu voilee ou decentree fait avancer la roue trop vite puis
// trop lentement, a chaque tour de vis : l'etoile oscille de quelques secondes a
// quelques dizaines de secondes d'arc, toujours de la meme facon. On l'enregistre
// une fois, pendant un tour de vis guide (PHD2, Ekos, Guidage de la carte du
// ciel) : toutes les 50 ms, l'ecart entre l'axe 1 et la position qu'il aurait
// avec le seul suivi (l'etoile du depart, sans guidage) est note, case par case
// du tour de vis. C'est la correction reellement appliquee, quelle qu'en soit
// la source : compter les impulsions :Mg ne suffisait pas, le suivi en defait
// une partie pendant l'impulsion (banc d'essai : courbe 15 % trop grande et en
// retard). Rejouee ensuite, la courbe corrige d'avance.
//
// Equatoriales seulement (l'axe 1 suit seul le ciel), et il faut connaitre le
// nombre de dents de la roue de l'axe 1 (:XPW<n>#, 0 = pas de PEC) : un tour de
// vis = 360 / dents degres d'axe. Sans capteur de repere, la position dans le
// tour de vis est tiree du compteur de pas : elle reste juste tant que la
// monture est eteinte parquee, comme le modele de pointage. Un :CS# (synchro qui
// recale le compteur) deplace aussi l'origine pecRef, pour ne pas la perdre.
//
// Rejouer la courbe ne touche pas a la vitesse de l'ISR : elle corrige la lecture
// de l'axe (angle vrai = (pas - courbe) / PPD), et le suivi, qui asservit cet
// angle sur la cible, fait le reste. Positions, synchros et GoTo lisent ainsi le
// meme angle corrige.
//
// Commandes OnStep (pilote INDI lx200_OnStep, onglet PEC), sans reponse :
//   :$QZ+# lecture   :$QZ-# arret   :$QZ/# enregistrer   :$QZZ# effacer
//   :$QZ!# ecrire en EEPROM ; :$QZ?# -> I/p/P/r/R# ; etat aussi dans :GU#.
// Extensions GotoAndrivet : :XPW[n]# dents de la roue, :GXPE# bilan.
#define PEC_BINS 256
enum { PEC_OFF, PEC_PLAY, PEC_READY_REC, PEC_REC };
static int16_t pecTable[PEC_BINS];      // correction en pas, au centre de chaque case
static bool pecValid = false;           // courbe enregistree
static bool pecPlayWanted = false;      // lecture demandee
static uint8_t pecState = PEC_OFF;
static long pecRef = 0;                 // pas de l'axe 1 au debut d'un tour de vis
static double pecAcc[PEC_BINS];         // enregistrement : somme des ecarts (pas) par case
static uint16_t pecCnt[PEC_BINS];       // nombre de mesures par case
static long pecRecStart = 0;            // compteur de pas au debut de l'enregistrement
static double pecRecRA = 0.0, pecRecDec = 0.0;   // etoile du depart (h, deg)
static uint8_t pecRecProgress = 0;      // %
static unsigned long pecLastMs = 0;

static bool pecUsable() { return isEqMount() && wormTeeth > 0; }
static long pecWormSteps() {
  if (!pecUsable()) return 0;
  return lround(AZ_PPD * 360.0 / (double)wormTeeth);
}
static bool pecActive() { return pecUsable() && pecValid && pecState == PEC_PLAY; }

// Changement d'etat. Quand la courbe se met a jouer (ou s'arrete), la lecture de
// l'axe change d'un coup de la valeur de la courbe : le suivi repart de la
// position ainsi relue. Sinon il gardait la cible recalee pendant
// l'enregistrement guide, decalee de l'erreur de la vis a ce moment-la, et la
// monture visait a cote d'autant (banc d'essai : 9").
static void pecSetState(uint8_t st) {
  bool was = pecActive();
  pecState = st;
  if (pecActive() != was && tracking) force_tracking_rebase = true;
}

// Position dans le tour de vis, en cases (0 .. PEC_BINS), a virgule.
static double pecPhaseBins(long raw) {
  long W = pecWormSteps();
  if (W <= 0) return 0.0;
  long p = (raw - pecRef) % W;
  if (p < 0) p += W;
  return (double)p * PEC_BINS / (double)W;
}

// Correction (pas) a la position brute raw : interpolee entre les centres de case.
static long pecOffsetSteps(long raw) {
  if (!pecActive()) return 0;
  double x = pecPhaseBins(raw) - 0.5;
  int i = (int)floor(x);
  double f = x - i;
  i = ((i % PEC_BINS) + PEC_BINS) % PEC_BINS;
  int j = (i + 1) % PEC_BINS;
  return lround(pecTable[i] + f * (pecTable[j] - pecTable[i]));
}

// Pente de la courbe (pas de correction par pas d'axe) : anticipation du suivi.
static double pecSlope(long raw) {
  if (!pecActive()) return 0.0;
  long W = pecWormSteps();
  double x = pecPhaseBins(raw) - 0.5;
  int i = (int)floor(x);
  i = ((i % PEC_BINS) + PEC_BINS) % PEC_BINS;
  int j = (i + 1) % PEC_BINS;
  return (double)(pecTable[j] - pecTable[i]) * PEC_BINS / (double)W;
}

static double pecAmplitudeArcsec() {
  if (!pecValid) return 0.0;
  int lo = pecTable[0], hi = pecTable[0];
  for (int i = 1; i < PEC_BINS; i++) { if (pecTable[i] < lo) lo = pecTable[i]; if (pecTable[i] > hi) hi = pecTable[i]; }
  return (double)(hi - lo) * 3600.0 / AZ_PPD;
}

static void pecSave() {
  EEPROM.update(EEPROM_ADDR_PEC, 0);              // invalide pendant l'ecriture
  eepromWrite(EEPROM_ADDR_PEC + 1, (int32_t)pecRef);   // 4 octets quelle que soit la taille de long
  EEPROM.update(EEPROM_ADDR_PEC + 5, pecValid ? 1 : 0);
  EEPROM.update(EEPROM_ADDR_PEC + 6, pecPlayWanted ? 1 : 0);
  for (int i = 0; i < PEC_BINS; i++) eepromWrite(EEPROM_ADDR_PEC + 8 + 2 * i, pecTable[i]);
  EEPROM.update(EEPROM_ADDR_PEC, EEPROM_PEC_MAGIC);
}

static void pecLoad(bool wasParked) {
  pecValid = false; pecPlayWanted = false; pecState = PEC_OFF; pecRef = 0;
  for (int i = 0; i < PEC_BINS; i++) pecTable[i] = 0;
  if (EEPROM.read(EEPROM_ADDR_PEC) != EEPROM_PEC_MAGIC) return;
  int32_t ref = 0;
  eepromRead(EEPROM_ADDR_PEC + 1, ref);
  pecRef = ref;
  pecValid = (EEPROM.read(EEPROM_ADDR_PEC + 5) == 1);
  for (int i = 0; i < PEC_BINS; i++) eepromRead(EEPROM_ADDR_PEC + 8 + 2 * i, pecTable[i]);
  // Eteinte en marche, la monture ne sait plus ou elle en est dans le tour de
  // vis : la courbe est gardee, mais la lecture attend un nouvel enregistrement
  // ou un :$QZ+# explicite.
  pecPlayWanted = wasParked && pecValid && (EEPROM.read(EEPROM_ADDR_PEC + 6) == 1);
  if (pecPlayWanted && pecUsable()) pecState = PEC_PLAY;
}

// Mecanique changee (rapports, micro-pas, sens, type, dents) : courbe perdue.
static void pecClear() {
  for (int i = 0; i < PEC_BINS; i++) pecTable[i] = 0;
  pecSetState(PEC_OFF); pecValid = false; pecPlayWanted = false; pecRecProgress = 0;
  pecSave();
}

// Fin d'enregistrement : moyenne par case, derive lineaire retiree (mise en
// station, vitesse : droite ajustee dans l'ordre parcouru), moyenne nulle,
// lissage sur 5 cases. Une case sans mesure prend la valeur de ses voisines.
static void pecFinishRecording(int dir) {
  int b0 = (int)pecPhaseBins(pecRecStart);
  double y[PEC_BINS];
  for (int i = 0; i < PEC_BINS; i++) y[i] = pecCnt[i] ? pecAcc[i] / pecCnt[i] : NAN;
  for (int i = 0; i < PEC_BINS; i++) {
    if (!isnan(y[i])) continue;
    int l = i, r = i;
    for (int d = 1; d < PEC_BINS; d++) { l = (i - d + PEC_BINS) % PEC_BINS; if (pecCnt[l]) break; }
    for (int d = 1; d < PEC_BINS; d++) { r = (i + d) % PEC_BINS; if (pecCnt[r]) break; }
    y[i] = (pecCnt[l] && pecCnt[r]) ? 0.5 * (pecAcc[l] / pecCnt[l] + pecAcc[r] / pecCnt[r]) : 0.0;
  }
  double sk = 0.0, sy = 0.0, skk = 0.0, sky = 0.0;
  for (int k = 0; k < PEC_BINS; k++) {
    int b = ((b0 + dir * k) % PEC_BINS + PEC_BINS) % PEC_BINS;
    sk += k; sy += y[b]; skk += (double)k * k; sky += k * y[b];
  }
  double n = PEC_BINS;
  double m = (n * sky - sk * sy) / (n * skk - sk * sk);
  double c0 = (sy - m * sk) / n;
  double cum[PEC_BINS];
  for (int k = 0; k < PEC_BINS; k++) {
    int b = ((b0 + dir * k) % PEC_BINS + PEC_BINS) % PEC_BINS;
    cum[b] = y[b] - (c0 + m * k);
  }
  long lim = 32000;
  for (int i = 0; i < PEC_BINS; i++) {
    double s = 0.0;
    for (int d = -2; d <= 2; d++) s += cum[((i + d) % PEC_BINS + PEC_BINS) % PEC_BINS];
    long v = lround(s / 5.0);
    if (v > lim) v = lim;
    if (v < -lim) v = -lim;
    pecTable[i] = (int16_t)v;
  }
  pecValid = true;
  pecPlayWanted = true;
  pecSetState(PEC_PLAY);
  pecRecProgress = 100;
  pecSave();
}

// Boucle principale : enregistrement (toutes les 50 ms).
static void pecService() {
  if (millis() - pecLastMs < 50) return;
  pecLastMs = millis();
  if (!pecUsable()) {
    if (pecState != PEC_OFF) pecSetState(PEC_OFF);
    return;
  }
  noInterrupts();
  long raw = azPos;
  interrupts();
  // Suivi sideral seulement : la Lune et le Soleil bougent, l'etoile de
  // reference ne servirait plus de repere.
  bool ok = tracking && !slewing && !alarmActive && trackRate == 0;
  if (pecState == PEC_READY_REC) {
    if (ok) {
      for (int i = 0; i < PEC_BINS; i++) { pecAcc[i] = 0.0; pecCnt[i] = 0; }
      pecRecStart = raw; pecRecProgress = 0;
      axesFromSteps();
      mach2rd_d(currAlt, currAz, &pecRecRA, &pecRecDec);
      pecSetState(PEC_REC);
    }
    return;
  }
  if (pecState != PEC_REC) return;
  if (!ok) {                       // GoTo, arret du suivi : enregistrement abandonne
    pecSetState((pecValid && pecPlayWanted) ? PEC_PLAY : PEC_OFF);
    pecRecProgress = 0;
    return;
  }
  // Ou serait l'axe avec le seul suivi de l'etoile du depart ; l'ecart, c'est la
  // correction apportee par le guidage (pas de courbe jouee pendant l'enregistrement).
  double eAlt, eAz;
  rd2mach_at(pecRecRA, pecRecDec, &eAlt, &eAz, 0.0);
  double d = pmWrap((double)raw / AZ_PPD - eAz) * AZ_PPD;
  int b = (int)pecPhaseBins(raw) % PEC_BINS;
  pecAcc[b] += d;
  if (pecCnt[b] < 65000) pecCnt[b]++;
  long W = pecWormSteps();
  long done = labs(raw - pecRecStart);
  pecRecProgress = (uint8_t)((done >= W) ? 100 : (100 * done) / W);
  if (done >= W) pecFinishRecording(raw >= pecRecStart ? 1 : -1);
}

// Etat pour :$QZ?# (OnStep : I ignore, p pret a lire, P lecture, r pret a
// enregistrer, R enregistrement) et pour :GU# (caracteres OnStep).
static char pecStatusQZ() {
  if (!pecUsable()) return 'I';
  switch (pecState) {
    case PEC_PLAY:      return (tracking && !slewing) ? 'P' : 'p';
    case PEC_READY_REC: return 'r';
    case PEC_REC:       return 'R';
    default:            return 'I';
  }
}
static char pecStatusGU() {
  switch (pecStatusQZ()) {
    case 'p': return ',';
    case 'P': return '~';
    case 'r': return ';';
    case 'R': return '^';
    default:  return '/';
  }
}

// :GXPE# -> "etat,dents,progression,amplitude#" : etat :$QZ?, dents de la roue,
// avancement de l'enregistrement (%), amplitude crete a crete de la courbe (").
static void pecReport(Print& out) {
  out.write(pecStatusQZ()); out.write(',');
  out.print((unsigned)wormTeeth); out.write(',');
  out.print((int)pecRecProgress); out.write(',');
  out.print(pecAmplitudeArcsec(), 1); out.write(',');
  out.write(pecValid ? '1' : '0');
  out.write('#');
}

// :$QZ<op>#
static void pecCommand(char op, Print& out) {
  switch (op) {
    case '+':
      pecPlayWanted = true;
      if (pecUsable() && pecValid && pecState != PEC_REC && pecState != PEC_READY_REC) pecSetState(PEC_PLAY);
      pecSave();
      break;
    case '-':
      pecPlayWanted = false;
      if (pecState == PEC_PLAY) pecSetState(PEC_OFF);
      pecSave();
      break;
    case '/':
      if (pecUsable()) { pecSetState(PEC_READY_REC); pecRecProgress = 0; }
      break;
    case 'Z':
      pecClear();
      break;
    case '!':
      pecSave();
      break;
    case '?':
      out.write(pecStatusQZ()); out.write('#');
      break;
  }
}

// Fin de GoTo : le suivi repart de zero sur la nouvelle cible. doTrack() ne
// tourne pas pendant le GoTo (boucle bloquante) : il gardait sinon jusqu'a 5 s
// la base de calcul de l'ancienne cible, et l'ISR sa vitesse jusqu'a 200 ms,
// d'ou une derive visible quand les GoTo s'enchainent (alignement).
static void trackRestartAfterSlew() {
  noInterrupts(); az_add_s = 0; alt_add_s = 0; az_accum = 0; alt_accum = 0; interrupts();
  trkStartLST = 0.0;
  lastTrkMs = millis() - 200;
}

static void doTrack() {
  static double smooth_speed_az = 0.0;
  static double smooth_speed_alt = 0.0;

  if (alarmActive) {
    tracking = false;
    trkStartLST = 0.0;
    noInterrupts(); az_add_s = 0; alt_add_s = 0; interrupts();
    azStepInterval = 0; altStepInterval = 0;
    azStepsLeft = 0; altStepsLeft = 0;
    smooth_speed_az = 0.0;
    smooth_speed_alt = 0.0;
    return;
  }

  if(!tracking||slewing){ 
    trkStartLST = 0.0; 
    // Sinon l'ISR reprenait l'ancienne vitesse a la fin d'un GoTo, jusqu'au
    // prochain calcul (200 ms) : ecart de quelques pas, ou bien plus si l'on
    // suivait pres du pole ou pres du zenith en alt-az.
    noInterrupts(); az_add_s = 0; alt_add_s = 0; interrupts();
    azStepInterval = 0; altStepInterval = 0;
    azStepsLeft = 0; altStepsLeft = 0;
    smooth_speed_az = 0.0;
    smooth_speed_alt = 0.0;
    return; 
  }
  
  static double trk_base_lst = 0.0;
  static double trk_base_az = 0.0;
  static double trk_base_alt = 0.0;
  static double trk_speed_az = 0.0; 
  static double trk_speed_alt = 0.0; 
  static unsigned long last_full_trig_ms = 0;

  if(trkStartLST == 0.0 || force_tracking_rebase) {
    if (force_tracking_rebase) {
      trkHere();
    }
    trkStartLST = lst();
    lastAzStepUs = micros();
    lastAltStepUs = micros();
    last_full_trig_ms = 0; 
    smooth_speed_az = 0.0;
    smooth_speed_alt = 0.0;
    force_tracking_rebase = false;
  }
  if(millis()-lastTrkMs<200)return;
  lastTrkMs=millis();

  // Fin d'impulsion : la cible celeste est recalee sur la position atteinte
  // (setTrk remet guideSum a zero), sans purger le filtre de lissage
  // (contrairement a force_tracking_rebase). Pendant l'impulsion, la cible est
  // decalee de guideSum plus bas, pour que le servo ne la combatte pas.
  if (guidePendingRebase) {
    noInterrupts();
    bool busy = (guideTicksAz > 0 || guideTicksAlt > 0);
    if (!busy) guidePendingRebase = false;
    interrupts();
    if (!busy) {
      guiding = false;
      updatePos();
      trkHere();
      last_full_trig_ms = 0;   // force le recalcul de trk_base / trk_speed
    }
  }

  double physAlt = getPhysicalAlt();
  if (physAlt < ALT_MIN || keyholeOver(currAlt, physAlt) > 0.0) {
    tracking=false; limitHit=true; trkStartLST=0.0;
    if (physAlt < ALT_MIN) {
      alarmActive = true;
      if (!parked) {
        parked = true;
        enableMotors(false);
        saveStateToEEPROM();
      }
    }
    azStepInterval = 0; altStepInterval = 0;
    azStepsLeft = 0; altStepsLeft = 0;
    smooth_speed_az = 0.0;
    smooth_speed_alt = 0.0;
    return;
  }
  
  if(last_full_trig_ms == 0 || millis() - last_full_trig_ms >= 5000) {
    double current_lst = lst();
    double tA, tZ, tRA, tDec;
    trackTargetAt(0.0, &tRA, &tDec);
    rd2mach_at(tRA, tDec, &tA, &tZ, 0.0);
    double targetAlt = (mountType == 0) ? tA : getAstronomicalAlt(tRA, tDec);
    if(targetAlt < ALT_MIN){
      tracking=false; limitHit=true; alarmActive=true; trkStartLST=0.0;
      if (!parked) {
        parked = true;
        enableMotors(false);
        saveStateToEEPROM();
      }
      azStepInterval = 0; altStepInterval = 0;
      azStepsLeft = 0; altStepsLeft = 0;
      smooth_speed_az = 0.0;
      smooth_speed_alt = 0.0;
      return;
    }
    
    double tA_next, tZ_next;
    trackTargetAt(10.0, &tRA, &tDec);
    rd2mach_at(tRA, tDec, &tA_next, &tZ_next, 10.0);
    
    double speed_az = tZ_next - tZ;
    if(speed_az > 180.0) speed_az -= 360.0;
    if(speed_az < -180.0) speed_az += 360.0;
    
    double speed_alt = tA_next - tA;
    if(speed_alt > 180.0) speed_alt -= 360.0;
    if(speed_alt < -180.0) speed_alt += 360.0;
    
    trk_speed_az = speed_az * 360.0;
    trk_speed_alt = speed_alt * 360.0;
    
    trk_base_lst = current_lst;
    trk_base_az = tZ;
    trk_base_alt = tA;
    last_full_trig_ms = millis();
  }

  double current_lst = lst();
  double elapsed_lst = current_lst - trk_base_lst;
  if (elapsed_lst < -12.0) elapsed_lst += 24.0;
  if (elapsed_lst > 12.0)  elapsed_lst -= 24.0;
  
  double tZ = trk_base_az + trk_speed_az * elapsed_lst;
  double tA = trk_base_alt + trk_speed_alt * elapsed_lst;
  noInterrupts();
  const int64_t gAz = guideSumAz, gAlt = guideSumAlt;
  interrupts();
  tZ += (double)gAz  / 1e6 / AZ_PPD;
  tA += (double)gAlt / 1e6 / ALT_PPD;
  
  double steps_per_sec_az = (trk_speed_az * AZ_PPD) / 3600.0;
  double steps_per_sec_alt = (trk_speed_alt * ALT_PPD) / 3600.0;
  
  long rawAz = azPos;
  double liveAz = (double)(rawAz - pecOffsetSteps(rawAz)) / AZ_PPD;   // angle vrai (PEC)
  double liveAlt = (double)altPos / ALT_PPD;
  // PEC : la courbe varie avec la position, la vitesse d'axe aussi (anticipation).
  steps_per_sec_az *= 1.0 + pecSlope(rawAz);
  
  double azD = tZ - liveAz;
  if(azD>180.0)azD-=360.0; if(azD<-180.0)azD+=360.0;
  
  double altD = tA - liveAlt;
  if(altD>180.0)altD-=360.0; if(altD<-180.0)altD+=360.0;
  
  double error_az_steps = azD * AZ_PPD;
  double error_alt_steps = altD * ALT_PPD;
  
  double Kp = 0.3;
  double corr_speed_az = steps_per_sec_az + Kp * error_az_steps;
  double corr_speed_alt = steps_per_sec_alt + Kp * error_alt_steps;
  
  double max_tracking_speed = 1000.0;
  if (corr_speed_az > max_tracking_speed) corr_speed_az = max_tracking_speed;
  if (corr_speed_az < -max_tracking_speed) corr_speed_az = -max_tracking_speed;
  if (corr_speed_alt > max_tracking_speed) corr_speed_alt = max_tracking_speed;
  if (corr_speed_alt < -max_tracking_speed) corr_speed_alt = -max_tracking_speed;
  
  double alpha = 0.2;
  if (smooth_speed_az == 0.0) smooth_speed_az = corr_speed_az;
  else smooth_speed_az = alpha * corr_speed_az + (1.0 - alpha) * smooth_speed_az;
  
  if (smooth_speed_alt == 0.0) smooth_speed_alt = corr_speed_alt;
  else smooth_speed_alt = alpha * corr_speed_alt + (1.0 - alpha) * smooth_speed_alt;
  
  noInterrupts();
  if (smooth_speed_az > 0.05 || smooth_speed_az < -0.05) {
    az_add_s = (long)(smooth_speed_az * 100.0);
  } else {
    az_add_s = 0;
    az_accum = 0;
  }
  
  if (smooth_speed_alt > 0.05 || smooth_speed_alt < -0.05) {
    alt_add_s = (long)(smooth_speed_alt * 100.0);
  } else {
    alt_add_s = 0;
    alt_accum = 0;
  }
  interrupts();
  
  updatePos();
}

// ======================== HORLOGE ==========================

static void clk() {
  unsigned long n=millis(),e=n-lastClkMs;
  if(e>=1000){
    dt_s += e/1000; lastClkMs = n - (e%1000);
    while(dt_s>=60){ dt_s-=60; dt_mi++; }
    while(dt_mi>=60){ dt_mi-=60; dt_h++; }
    while(dt_h>=24){
      dt_h -= 24; dt_d++;
      if(dt_d > daysInMonth(dt_m, dt_y)) {
        dt_d = 1; dt_m++;
        if(dt_m > 12) { dt_m = 1; dt_y++; }
      }
    }
  }
}

// ======================== :GU# ==============================

// Index de vitesse de guidage attendu par le driver INDI : 0 = 0,25x,
// 1 = 0,5x, 2 = 1x. On rend le plus proche de guideRate.
static char guGuideRateIndex() {
  if (guideRate < 0.375) return '0';
  if (guideRate < 0.75)  return '1';
  return '2';
}

// Index de vitesse de slew attendu par le driver :
// 0=0,25x 1=0,5x 2=1x 3=2x 4=4x 5=8x 6=20x 7=48x 8=Half-Max 9=Max.
// slowSpeed est un multiple du sideral (2/4/8/16 via :RG/:RC/:RM/:RS, ou 2n
// via :Rn). On rend l'index dont la vitesse est la plus proche.
static char guSlewRateIndex() {
  if (slowSpeed <= 1)  return '2';
  if (slowSpeed <= 3)  return '3';
  if (slowSpeed <= 6)  return '4';
  if (slowSpeed <= 13) return '5';
  if (slowSpeed <= 33) return '6';
  return '7';
}

// Chaine de statut OnStep.
//
// ATTENTION : le driver INDI lx200_OnStep cherche ces lettres par strstr()
// sur toute la chaine. Chaque caractere emis ici est donc interprete selon SA
// convention, ou qu'il se trouve. En particulier 'P' = parque et 'F' = echec
// de parking : c'est pourquoi les lettres de type de monture sont 'E'/'K'/'A'
// et pas 'G'/'P'/'A', et pourquoi l'heure non reglee est signalee par '?'.
//
// Les TROIS DERNIERS caracteres avant '#' sont lus positionnellement depuis
// la fin : [-3] index de vitesse de guidage, [-2] index de vitesse de slew,
// [-1] code d'erreur. Ne rien ajouter apres eux.
static void sendGU(Print& out) {
  if(!tracking) out.write('n');
  if(!slewing)  out.write('N');
  out.write(parked?'P':'p');
  if(atHome)    out.write('H');
  // Pas de 'S' pour "synchronise" : chez OnStep, 'S' = signal PPS/GPS recu, et
  // Ekos affichait "PPS / GPS Sync Ok". L'etat synchronise reste lu par :GW#.
  if(guiding)   out.write('G');

  // Type de monture, convention du driver : E = GEM, K = fourche, A = AltAz.
  if (mountType == 2)      out.write('E');
  else if (mountType == 1) out.write('K');
  else                     out.write('A');
  
  if (mountType == 2) {
    // Cote du pilier comme OnStep : 'T' = est, 'W' = ouest ('e'/'w' avant ; pour
    // OnStep 'e' signifie "sync sur codeurs seulement" et 'w' "attente au zero").
    if (currAlt >= -90.0 && currAlt <= 90.0) out.write('T');
    else out.write('W');
  } else {
    out.write('o'); 
  }
  // 't' = compensation complete (refraction) pour le driver INDI, qui l'affiche.
  if (refractionOn) out.write('t');
  // PEC, caracteres OnStep (equatoriales) : '/' ignore, ',' pret a lire, '~'
  // lecture, ';' pret a enregistrer, '^' enregistrement, 'R' courbe enregistree.
  // Le driver INDI y lit l'etat de son onglet PEC.
  if (isEqMount()) {
    out.write(pecStatusGU());
    if (pecValid) out.write('R');
  }
  // Extension GotoAndrivet : heure non reglee. Volontairement hors convention
  // OnStep (le driver l'ignore) et place AVANT les chiffres de queue, pour ne
  // pas etre relu comme code d'erreur. goto_andrivet.py cherche ce caractere.
  if(!timeSet) out.write('?');

  out.write(guGuideRateIndex());
  out.write(guSlewRateIndex());
  out.write('0');                  // code d'erreur : ERR_NONE

  out.write('#');
}

// ======================== :GX## =============================

static void handleGX(const char* cmd, Print& out) {
  char g1=cmd[3], g2=cmd[4];
  if(g1=='4'&&g2=='0'){ out.print(currAz,1); out.write('#'); return; }
  if(g1=='4'&&g2=='1'){ out.print(currAlt,1); out.write('#'); return; }
  if(g1=='4'&&g2=='2'){ out.print(currAz,1); out.write('#'); return; }
  if(g1=='4'&&g2=='3'){ out.print(currAlt,1); out.write('#'); return; }
  if(g1=='8'&&g2=='0'){
    int uy,um,ud,uh,umi,us; getUTC(&uy,&um,&ud,&uh,&umi,&us);
    double utcH = uh + umi/60.0 + us/3600.0;
    out.print(utcH,2); out.write('#'); return;
  }
  if(g1=='8'&&g2=='1'){
    int uy,um,ud,uh,umi,us; getUTC(&uy,&um,&ud,&uh,&umi,&us);
    char b[12]; sprintf(b,"%02d/%02d/%02d#", um, ud, uy%100);
    out.print(b); return;
  }
  // Le driver lit :GX90# comme vitesse de guidage impulsionnel et l'affiche
  // dans GuideRate. Il renvoyait 15.0 (30x la valeur reelle).
  if(g1=='9'&&g2=='0'){ out.print(guideRate,2); out.write('#'); return; }
  if(g1=='9'&&g2=='1'){ out.print(guideRate,2); out.write('#'); return; }
  if(g1=='9'&&g2=='2'){ out.print((int)maxSlewRate); out.write('#'); return; }
  if(g1=='9'&&g2=='3'){ out.print((int)maxSlewRate); out.write('#'); return; }
  if(g1=='9'&&g2=='4'){ out.print(F("A#")); return; }
  if(g1=='9'&&(g2=='5'||g2=='6')){ out.print(F("0#")); return; }
  // Plage :GX9A-9E : le driver INDI y lit la METEO, pas des limites d'axes.
  //   :GX9A# -> WEATHER_TEMPERATURE  (plage declaree -40..85)
  //   :GX9C# -> WEATHER_HUMIDITY     (plage declaree   0..100)
  //   :GX9B# -> WEATHER_BAROMETER    (plage declaree   0..1500)
  //   :GX9E# -> WEATHER_DEWPOINT     (plage declaree   0..100)
  // On renvoyait 89 et -360, qui ressemblaient a des limites d'axes. -360 en
  // humidite sort de la plage declaree, ce qui fait passer le parametre INDI
  // en ALERT : le planificateur d'Ekos peut interrompre une session sur une
  // alerte meteo. Ce n'etait donc pas seulement cosmetique.
  //
  // Il n'existe aucun moyen de declarer "pas de capteur" : le driver enregistre
  // WEATHER_INTERFACE et lit ces quatre commandes a chaque cycle, sans garde.
  // On renvoie donc 0, dans la plage pour ne pas declencher d'alerte, et
  // suffisamment absurde (0 hPa) pour qu'un humain voie qu'il n'y a pas de
  // mesure, plutot que des valeurs plausibles qui feraient croire a des vraies.
  //
  // Les vraies limites d'axes ne passent pas par ici : elles sont servies par
  // :Gh# et :Go#, que le driver interroge effectivement. Rien dans le projet
  // n'interrogeait :GX9B/9C/9D, ces valeurs n'etaient donc lues que par Ekos.
  // Une fois donnees par :SX9A/9B/9C, ce sont ces valeurs qui sont rendues.
  if(g1=='9'&&g2=='A'){ if(weatherTSet){ out.print(refrTempC,1); out.write('#'); } else out.print(F("0#")); return; }
  if(g1=='9'&&g2=='B'){ if(weatherPSet){ out.print(refrPressHpa,1); out.write('#'); } else out.print(F("0#")); return; }
  if(g1=='9'&&g2=='C'){ if(weatherHSet){ out.print(weatherHum,0); out.write('#'); } else out.print(F("0#")); return; }
  if(g1=='9'&&g2=='D'){ out.print(F("0#"));   return; }   // inutilise du driver
  if(g1=='9'&&g2=='E'){                                     // point de rosee (Magnus)
    if(weatherTSet && weatherHSet && weatherHum > 0.0){
      double g = log(weatherHum / 100.0) + 17.62 * refrTempC / (243.12 + refrTempC);
      double dp = 243.12 * g / (17.62 - g);
      if (dp < 0.0) dp = 0.0;                             // plage declaree du driver : 0..100
      out.print(dp,1); out.write('#');
    } else out.print(F("0#"));
    return;
  }
  // :GX9F# -> WEATHER_CPU_TEMPERATURE. Le driver documente -274 comme valeur
  // "non lue" ; on renvoyait maxSlewRate, affiche tel quel en degres.
  if(g1=='9'&&g2=='F'){ out.print(F("-274#")); return; }
  // :GXEM# : type de monture, interroge par le driver INDI a la connexion.
  // Doit passer AVANT le fourre-tout g1=='E' ci-dessous, qui l'avalait et
  // repondait "0#" : le driver tombait alors sur son cas par defaut (GEM)
  // quel que soit le type reellement configure.
  if(g1=='E'&&g2=='M'){
    if (mountType == 2)      out.print(F("E#"));   // German Equatorial
    else if (mountType == 1) out.print(F("K#"));   // Fork Equatorial
    else                     out.print(F("A#"));   // AltAz
    return;
  }
  // :GXEE# : systeme de coordonnees, comme OnStep (0 = lieu observe, 1 = topocentrique
  // avec refraction). UN SEUL caractere, SANS "#" : le pilote ASCOM OnStep lit un
  // caractere ; un "#" en trop restait dans son tampon et decalait toutes les
  // reponses suivantes ("Le format de la chaine d'entree est incorrect").
  if(g1=='E'&&g2=='E'){ out.write(refractionOn ? '1' : '0'); return; }
  // :GXEF# : bras tangent en declinaison, meme forme (1 caractere sans "#").
  if(g1=='E'&&g2=='F'){ out.write('0'); return; }
  // :GXE6# : pas par seconde de l'axe 1 au suivi sideral (lu par le pilote ASCOM).
  if(g1=='E'&&g2=='6'){ out.print(AZ_PPD * 15.041067 / 3600.0, 6); out.write('#'); return; }
  // :GXMS# (extension GotoAndrivet) : bilan du modele de pointage, voir pmReport().
  if(g1=='M'&&g2=='S'){ pmReport(out); return; }
  // :GXPE# (extension GotoAndrivet) : etat du PEC, voir pecReport().
  if(g1=='P'&&g2=='E'){ pecReport(out); return; }
  if(g1=='E'){ out.print(F("0#")); return; }
  if(g1=='F'){ out.print(F("20.0#")); return; }
  out.print(F("0#"));
}

// ======================== :GBE# =============================

static void handleGBE(Print& out) {
  out.print(tracking?1:0);         out.write(',');
  out.print(slewing?1:0);          out.write(',');
  out.print(limitHit?1:0);         out.write(',');
  out.print((int)(maxSlewRate*10)); out.write(',');
  out.print(currAlt,3);            out.write(',');
  out.print(currAz,3);             out.write(',');
  out.print(parked?1:0);           out.write(',');
  out.print(synced?1:0);
  out.write('#');
}

// ======================== HELPERS PARSING ===================

static long parseSdec(const char* s, uint8_t len) {
  if(len < 4) return 0;
  uint8_t i = 0; int8_t sg = 1;
  if(s[i] == '+') { i++; }
  else if(s[i] == '-') { sg = -1; i++; }
  long d=0, m=0, sec=0;
  while(i < len && s[i] >= '0' && s[i] <= '9') { d = d*10 + (s[i]-'0'); i++; }
  if(i < len && (s[i]=='*' || s[i]==':' || s[i]=='\xDF')) i++;
  while(i < len && s[i] >= '0' && s[i] <= '9') { m = m*10 + (s[i]-'0'); i++; }
  if(i < len && (s[i]==':' || s[i]=='\'' || s[i]=='*')) {
    i++;
    while(i < len && s[i] >= '0' && s[i] <= '9') { sec = sec*10 + (s[i]-'0'); i++; }
  }
  return sg * (d*3600 + m*60 + sec);
}

static long parseSaz(const char* s, uint8_t len) {
  if(len < 4) return 0;
  uint8_t i = 0; long d=0, m=0, sec=0;
  while(i < len && s[i] >= '0' && s[i] <= '9') { d = d*10 + (s[i]-'0'); i++; }
  if(i < len && (s[i]=='*' || s[i]==':')) i++;
  while(i < len && s[i] >= '0' && s[i] <= '9') { m = m*10 + (s[i]-'0'); i++; }
  if(i < len && (s[i]==':' || s[i]=='\'' || s[i]=='*')) {
    i++;
    while(i < len && s[i] >= '0' && s[i] <= '9') { sec = sec*10 + (s[i]-'0'); i++; }
  }
  return d*3600 + m*60 + sec;
}

static long parseSrSeconds(const char* s, uint8_t len) {
  if(len < 5) return -1;
  long h=0, m=0, sec=0;
  if(!(s[0]>='0'&&s[0]<='9' && s[1]>='0'&&s[1]<='9')) return -1;
  h = (s[0]-'0')*10 + (s[1]-'0');
  if(len < 5 || (s[2]!=':' && s[2]!='*')) return -1;
  if(!(s[3]>='0'&&s[3]<='9' && s[4]>='0'&&s[4]<='9')) return -1;
  m = (s[3]-'0')*10 + (s[4]-'0');
  if(len >= 8 && s[5]==':') {
    if(s[6]>='0'&&s[6]<='9' && s[7]>='0'&&s[7]<='9')
      sec = (s[6]-'0')*10 + (s[7]-'0');
  } else if(len >= 7 && s[5]=='.') {
    if(s[6]>='0'&&s[6]<='9') sec = (s[6]-'0')*6;       
  }
  return h*3600 + m*60 + sec;
}

// ======================== PROCESSCMD =======================

// Hauteur et azimut reels (nord = 0, est = 90) de la position courante. En AltAz ce
// sont les axes ; en equatoriale, les axes portent l'angle horaire et la declinaison :
// :GA#/:GZ# renvoyaient alors ces angles d'axes (90/90 au parking GEM) au lieu de la
// position dans le ciel, que lisent le pilote ASCOM OnStep, NINA et INDI.
static void horizNow(double *alt, double *az) {
  if (mountType == 0) { *alt = currAlt; *az = currAz; return; }
  long rs, ds;
  mach2rd(currAlt, currAz, &rs, &ds);
  double ha = (lst() - rs / 3600.0) * 15.0 * DEG_TO_RAD;
  double dr = (ds / 3600.0) * DEG_TO_RAD, lr = siteLat * DEG_TO_RAD;
  double sa = sin(dr) * sin(lr) + cos(dr) * cos(lr) * cos(ha);
  *alt = asin(constrain(sa, -1.0, 1.0)) * RAD_TO_DEG;
  double z = atan2(-cos(dr) * sin(ha), sin(dr) * cos(lr) - cos(dr) * cos(ha) * sin(lr)) * RAD_TO_DEG;
  if (z < 0.0) z += 360.0;
  if (z >= 360.0) z -= 360.0;
  *az = z;
}

// Synchro pres du pole (montures equatoriales), comme OnStepX (SYNC_POLE_LIMIT,
// 85 deg par defaut) : refusee. Pres du pole, l'AD ne dit plus ou est l'axe AD,
// tous les AD s'y rejoignent. Or des logiciels proposent par defaut DEC 90 et
// AD = heure siderale, monture parquee. Pris tel quel, cet AD (angle horaire 0)
// faisait tourner l'axe AD de 6 h dans la memoire de la monture (allemande parquee
// contrepoids en bas = angle horaire 6 h, comme OnStepX) : tous les GoTo suivants
// tombaient 90 deg a cote. La monture garde donc sa position, :CM# repond E6#
// (hors limites, meme code qu'OnStepX) et :CS# ne fait rien.
#define SYNC_POLE_LIMIT 85.0
static bool syncNearPole(double dec_d) {
  return isEqMount() && fabs(dec_d) > SYNC_POLE_LIMIT;
}

static void processCmd(const char* cmd, uint8_t ci, Print& out) {
  if(ci < 2) { out.print(F("0#")); return; }
  char c1=cmd[1], c2=cmd[2], c3 = (ci>3) ? cmd[3] : '\0';
  char buf[16];

  // ============ GET COMMANDS ============
  if(c1=='D' && ci==2){ out.print(slewing ? "|#" : "#"); return; }
  // Monture a l'arret (parquee ou suivi coupe) : la position n'est recalculee
  // par personne, alors que son AD avance avec le TSL. On la recalcule a la
  // lecture (sans updatePos() et ses effets de bord sur les butees).
  if(c1=='G'&&(c2=='R'||c2=='D')&&!tracking&&!slewing){
    mach2rd(currAlt,currAz,&currRA,&currDEC);
    formatRaDec(currRA, currDEC);
  }
  if(c1=='G'&&c2=='R'){ out.print(lxRA); return; }
  if(c1=='G'&&c2=='D'){ out.print(lxDEC); return; }
  if(c1=='G'&&c2=='A'){
    double hAlt, hAz; horizNow(&hAlt, &hAz);
    long t = lround(fabs(hAlt) * 3600.0);
    sprintf(buf,"%c%02d*%02d:%02d#",hAlt>=0?'+':'-',(int)(t/3600),(int)((t/60)%60),(int)(t%60));
    out.print(buf); return;
  }
  if(c1=='G'&&(c2=='Z'||c2=='z')){
    double hAlt, hAz; horizNow(&hAlt, &hAz);
    long t = lround(hAz * 3600.0) % (360L*3600L);
    sprintf(buf,"%03d*%02d:%02d#",(int)(t/3600),(int)((t/60)%60),(int)(t%60));
    out.print(buf); return;
  }
  if(c1=='G'&&c2=='U'){ sendGU(out); return; }
  if(c1=='G'&&c2=='B'&&c3=='E'){ handleGBE(out); return; }
  if(c1=='G'&&c2=='r'){
    long r=inRA; if(r<0)r+=86400; if(r>=86400)r-=86400;
    sprintf(buf,"%02d:%02d:%02d#",(int)(r/3600),(int)((r%3600)/60),(int)(r%60));
    out.print(buf); return;
  }
  if(c1=='G'&&c2=='d'){
    long ad=abs(inDEC);
    sprintf(buf,"%c%02d*%02d:%02d#",inDEC>=0?'+':'-',
            (int)(ad/3600),(int)((ad%3600)/60),(int)(ad%60));
    out.print(buf); return;
  }
  if(c1=='G'&&c2=='m'){
    if (mountType == 2) {
      if (currAlt >= -90.0 && currAlt <= 90.0) {
        out.print(F("E#"));
      } else {
        out.print(F("W#"));
      }
    } else {
      out.print(F("N#"));
    }
    return;
  }
  // Limites d'altitude, au format OnStep : :Gh# = horizon (sDD*), :Go# = zenith (DD*).
  // Elles valaient "+89*" et "+00*" (inversees) : le pilote ASCOM OnStep refusait
  // alors ses reglages ("Overhead Limit is invalid, use a number between 60 and 90").
  if(c1=='G'&&c2=='h'){ sprintf(buf,"%+02d*#",(int)ALT_MIN); out.print(buf); return; }
  if(c1=='G'&&c2=='o'){ sprintf(buf,"%02d*#",(int)ALT_MAX); out.print(buf); return; }
  if(c1=='G'&&c2=='W'){
    if (mountType == 2) out.write('G');
    else if (mountType == 1) out.write('P');
    else out.write('A');
    out.write(tracking?'T':'N');
    out.write(synced?'1':'0'); out.write('#'); return;
  }
  if(c1=='G'&&c2=='X'){ handleGX(cmd, out); return; }
  if(c1=='G'&&c2=='c'){ out.print(F("24#")); return; }
  if(c1=='G'&&c2=='a'){ sprintf(buf,"%02d:%02d:%02d#", (dt_h%12==0)?12:(dt_h%12), dt_mi, dt_s); out.print(buf); return; }
  if(c1=='G'&&c2=='L'){ sprintf(buf,"%02d:%02d:%02d#", dt_h, dt_mi, dt_s); out.print(buf); return; }
  if(c1=='G'&&c2=='C'){ sprintf(buf,"%02d/%02d/%02d#", dt_m, dt_d, dt_y%100); out.print(buf); return; }
  if(c1=='G'&&c2=='S'&&(c3=='\0'||c3=='#')){
    double l = lst(); int h = (int)l;
    double mm = (l - h) * 60.0; int m = (int)mm;
    int s = (int)((mm - m) * 60.0 + 0.5);
    if(s >= 60) { s -= 60; m++; }
    if(m >= 60) { m -= 60; h++; }
    if(h >= 24) { h -= 24; }
    sprintf(buf,"%02d:%02d:%02d#", h, m, s);
    out.print(buf); return;
  }
  // :GT# : frequence de suivi "60 Hz" comme OnStep : 60,16427 = sideral, 60,0 = solaire,
  // 57,9 = lunaire, 0 suivi coupe. "60.0000" fixe faisait lire "suivi solaire"
  // au pilote ASCOM OnStep (NINA affichait Tracking : Solar).
  if(c1=='G'&&c2=='T'){
    double f = 0.0;
    if (tracking || slewing) {
      f = 60.0 * 1.00273790935;
      // Lunaire : 57,9 comme OnStep, valeur que le pilote ASCOM OnStep reconnait (a
      // 0,001 pres). Indicatif : le suivi lunaire calcule la position de la Lune.
      if (trackRate == 1) f = 57.9;
      else if (trackRate == 2) f = 60.0;            // solaire
    }
    out.print(f, 5); out.write('#'); return;
  }
  if(c1=='G'&&c2=='M'){
    if (mountType == 0) out.print(F("AltAz#"));
    else if (mountType == 1) out.print(F("ForkEq#"));
    else if (mountType == 2) out.print(F("GermanEq#"));
    else if (mountType == 3) out.print(F("AltAlt#"));
    return;
  }
  if(c1=='G'&&c2=='N'){ out.print(F("Observatory#")); return; }
  if(c1=='G'&&c2=='O'){ out.print(F("Site2#")); return; }
  if(c1=='G'&&c2=='P'){ out.print(F("Site3#")); return; }
  // "On-Step", avec le tiret : reponse d'un vrai OnStep, exigee telle quelle par
  // le pilote ASCOM OnStep (NINA...) et lue par le driver INDI lx200_OnStep.
  if(c1=='G'&&c2=='V'&&c3=='P'){ out.print(F("On-Step#")); return; }
  if(c1=='G'&&c2=='V'&&c3=='N'){ out.print(F("4.24#")); return; }
  if(c1=='G'&&c2=='V'&&(c3=='D'||c3=='F')){ out.print(F("May 26 2026#")); return; }
  if(c1=='G'&&c2=='V'&&c3=='T'){ out.print(F("00:00:00#")); return; }
  if(c1=='G'&&c2=='t'){
    double a = fabs(siteLat); int d = (int)a;
    double mm = (a - d) * 60.0; int m = (int)mm;
    int s = (int)((mm - m) * 60.0 + 0.5);
    if(s >= 60) { s -= 60; m++; }
    if(m >= 60) { m -= 60; d++; }
    sprintf(buf,"%c%02d*%02d:%02d#", siteLat>=0?'+':'-', d, m, s);
    out.print(buf); return;
  }
  if(c1=='G'&&c2=='g'){
    double a = fabs(siteLon); int d = (int)a;
    double mm = (a - d) * 60.0; int m = (int)mm;
    int s = (int)((mm - m) * 60.0 + 0.5);
    if(s >= 60) { s -= 60; m++; }
    if(m >= 60) { m -= 60; d++; }
    sprintf(buf,"%c%03d*%02d:%02d#", siteLon>=0?'-':'+', d, m, s);
    out.print(buf); return;
  }
  if(c1=='G'&&c2=='G'&&(c3=='#'||c3=='\0')){
    double ho = utcOff;
    if(ho == (int)ho) sprintf(buf,"%+03d#",(int)ho);
    else {
      char sgn = ho>=0?'+':'-'; double a = fabs(ho);
      int h = (int)a; int t = (int)((a - h) * 10.0 + 0.5);
      sprintf(buf,"%c%02d.%d#", sgn, h, t);
    }
    out.print(buf); return;
  }

  if(c1=='G'&&c2=='S'&&c3=='p'){ out.print(motorStepsPerRev); out.write('#'); return; }
  if(c1=='G'&&c2=='S'&&c3=='m'){ out.print(microstep); out.write('#'); return; }
  if(c1=='G'&&c2=='G'&&c3=='a'){ out.print(gearRatioAZ); out.write('#'); return; }
  if(c1=='G'&&c2=='G'&&c3=='e'){ out.print(gearRatioALT); out.write('#'); return; }
  if(c1=='G'&&c2=='Q'&&c3=='a'){ out.print(parkAlt); out.write('#'); return; }
  if(c1=='G'&&c2=='Q'&&c3=='z'){ out.print(parkAz); out.write('#'); return; }

  // ============ SET TARGET ============
  if(c1=='S'&&c2=='r'){
    long secs = parseSrSeconds(cmd+3, ci-3);
    if(secs < 0) { out.write('0'); return; }
    inRA = secs; haveAltAzTarget=false;
    out.write('1'); return;
  }
  if(c1=='S'&&c2=='d'){
    long dec = parseSdec(cmd+3, ci-3);
    if(dec > 90L*3600L || dec < -90L*3600L) { out.write('0'); return; }
    inDEC = dec;
    haveAltAzTarget=false;
    out.write('1'); return;
  }
  if(c1=='S'&&c2=='a'){
    inAlt = parseSdec(cmd+3, ci-3) / 3600.0;
    haveAltAzTarget=true;
    out.write('1'); return;
  }
  if(c1=='S'&&c2=='z'){
    inAz = parseSaz(cmd+3, ci-3) / 3600.0;
    while(inAz < 0)    inAz += 360.0;
    while(inAz >= 360) inAz -= 360.0;
    haveAltAzTarget=true;
    out.write('1'); return;
  }

  // ============ SLEW / MOVE ============
  if(c1=='M'&&c2=='S'){
    if (alarmActive) { out.write('1'); return; }
    if (slewing) { out.write('1'); return; }
    if(!timeSet) { out.print(F("5Time not set#")); return; }
    double ra_h=inRA/3600.0, dec_d=inDEC/3600.0, tA, tZ;
    rd2mach(ra_h,dec_d,&tA,&tZ);
    double targetAlt = (mountType == 0) ? tA : getAstronomicalAlt(ra_h, dec_d);
    if(targetAlt < ALT_MIN - 0.01){ limitHit=true; out.print(F("1Below horizon#")); return; }
    // AltAlt : trou des points nord et sud de l'horizon (code OnStep 6, hors limites).
    if(mountType == 3 && keyholeOver(tA, targetAlt) > 0.01){ limitHit=true; out.print(F("6Outside limits#")); return; }
    // Reference de l'astre suivi (Lune, Soleil) a l'instant de la commande, puis
    // cible anticipee a l'arrivee (deux passes : la duree depend du trajet).
    uint8_t rate0 = trackRate;
    double eR = 0.0, eD = 0.0;
    bodyAt(rate0, 0.0, &eR, &eD);
    for (int k = 0; k < 2; k++) {
      double T = estimateSlewSec(tA, tZ) * slewTimeFactor;
      if (T > 600.0) T = 600.0;
      double raT, decT;
      movingTarget(ra_h, dec_d, rate0, eR, eD, T, &raT, &decT);
      rd2mach_at(raT, decT, &tA, &tZ, T);
    }
    out.write('0');
    slewEstSec = estimateSlewSec(tA, tZ);
    if(slewToAA(tA,tZ)){
      if (trackRate == rate0) setTrkRef(ra_h, dec_d, rate0, eR, eD);
      else { double r, d; movingTarget(ra_h, dec_d, rate0, eR, eD, 0.0, &r, &d); setTrk(r, d); }
      tracking=true; parked=false;
    }
    return;
  }
  if(c1=='M'&&c2=='A'){
    if (alarmActive) { out.write('1'); return; }
    if (slewing) { out.write('1'); return; }
    if(!haveAltAzTarget){ out.write('2'); return; }
    double targetAlt = inAlt;
    // Alt-alt : :Sa/:Sz donnent la hauteur et l'azimut (comme OnStep, ce que
    // demandent NINA/ASCOM), convertis ici en positions des deux axes.
    double mAlt = inAlt, mAz = inAz;
    if (mountType == 3) hz2altalt(inAlt, inAz, &mAlt, &mAz);
    if (mountType == 1 || mountType == 2) {
      double hr = inAz * DEG_TO_RAD;
      double dr = inAlt * DEG_TO_RAD;
      double lr = siteLat * DEG_TO_RAD;
      double sa = sin(dr) * sin(lr) + cos(dr) * cos(lr) * cos(hr);
      targetAlt = asin(constrain(sa, -1.0, 1.0)) * RAD_TO_DEG;
    }
    if (targetAlt < ALT_MIN - 0.01 || (mountType != 3 && keyholeOver(mAlt, targetAlt) > 0.01)) {
      limitHit=true; out.print(F("1Below horizon#")); return;
    }
    if (mountType == 3 && keyholeOver(mAlt, targetAlt) > 0.01) {
      limitHit=true; out.print(F("6Outside limits#")); return;
    }
    out.write('0');
    if(slewToAA(mAlt, mAz)){
      long rs, ds; ideal_aa2rd(mAlt, mAz, &rs, &ds);
      setTrk(rs/3600.0, ds/3600.0); parked = false;
    }
    return;
  }

  if(c1=='M'){
    if(c2=='D'){
      enableMotors(false);
      out.write('1'); return;
    }
    if(c2=='E'){
      enableMotors(true);
      out.write('1'); return;
    }
    // Allemande cote ouest (axe dec au-dela de 90) : l'axe de declinaison tourne a
    // l'envers. Nord/sud (guidage :Mg/:MG et boutons :Mn/:Ms) sont inverses pour
    // aller vers le pole celeste nord quel que soit le cote, comme OnStep : sans cela
    // "nord" faisait descendre la declinaison apres un retournement.
    const bool decRev = (mountType == 2 && currAlt > 90.0);
    // :Mg<d><ms># guidage sans reponse ; :MG<d><ms># idem mais repond 1 (ou 0 si
    // refuse), comme OnStep : c'est la forme qu'envoie le pilote ASCOM OnStep.
    if((c2=='g'||c2=='G') && ci>=4){
      const bool rep = (c2=='G');
      // Refuse hors suivi : l'ISR ne fait avancer le guidage que sous
      // motionOK, une impulsion armee suivi coupe n'aurait aucun effet utile
      // et PHD2/Ekos ne guident de toute facon jamais moteurs a l'arret.
      if (alarmActive || slewing || !tracking) { if(rep) out.write('0'); return; }
      char dir=cmd[3]; unsigned long ms=0;
      for(uint8_t i=4;i<ci;i++) if(cmd[i]>='0'&&cmd[i]<='9') ms=ms*10+(cmd[i]-'0');
      if(ms>5000)ms=5000; if(ms==0){ if(rep) out.write('1'); return; }
      enableMotors(true);

      // Duree -> ticks ISR ; vitesse -> increment ppm derive du rapport reel.
      long ticks  = (long)((ms * ISR_HZ) / 1000UL);
      long addAz  = (long)(guideRate * SIDEREAL_ARCSEC_S * AZ_PPD  / 3600.0 * 100.0);
      long addAlt = (long)(guideRate * SIDEREAL_ARCSEC_S * ALT_PPD / 3600.0 * 100.0);
      if (addAz  < 1) addAz  = 1;
      if (addAlt < 1) addAlt = 1;

      // Butees d'altitude : l'ancien handler clampait le nombre de pas contre
      // ALT_MIN/ALT_MAX pour TOUS les types de monture. C'etait un non-sens en
      // equatorial, ou l'axe "alt" porte la declinaison : on bornait une DEC
      // avec des limites d'horizon. Le controle est desormais celui de l'ISR,
      // volontairement restreint a mountType == 0 (AltAz), seul cas ou l'axe
      // represente reellement une hauteur. En equatorial, la protection est
      // assuree en amont par la surveillance de l'altitude physique dans
      // doTrack(), qui coupe le suivi sous ALT_MIN.
      noInterrupts();
      switch(dir){
        case 'n': guideAddAlt = decRev ? -addAlt :  addAlt; guideTicksAlt = ticks; break;
        case 's': guideAddAlt = decRev ?  addAlt : -addAlt; guideTicksAlt = ticks; break;
        case 'w': guideAddAz  =  addAz;  guideTicksAz  = ticks; break;
        case 'e': guideAddAz  = -addAz;  guideTicksAz  = ticks; break;
        default:  interrupts(); if(rep) out.write('0'); return;
      }
      guiding = true;
      interrupts();
      if(rep) out.write('1');
      return;   // rend la main immediatement : l'ISR fait le travail
    }
    if (alarmActive) return;
    enableMotors(true); parked=false; spiralActive=false;
    switch(c2){
      case 'n':altMove= decRev ? -1 :  1; break; case 's':altMove= decRev ?  1 : -1; break;
      case 'e':azMove =-1; break; case 'w':azMove = 1; break;
    }
    return;
  }

  if(c1=='Q'){
    spiralActive = false;
    if(c2=='n'||c2=='s')altMove=0;
    else if(c2=='e'||c2=='w')azMove=0;
    else { azMove=0; altMove=0; }
    return;
  }

  if(c1=='C'&&c2=='M'&&c3=='L'){
    if (slewing) { out.print(F("0#")); return; }
    pmClear();
    out.print(F("Model Cleared#")); return;
  }
  // :CMU# (extension GotoAndrivet) : retire la derniere synchro du modele, par
  // exemple apres avoir centre la mauvaise etoile. La monture ne bouge pas : sa
  // position se relit avec le modele sans ce point. "1#" retire, "0#" plus rien.
  if(c1=='C'&&c2=='M'&&c3=='U'){
    if (numSyncPoints == 0 || slewing) { out.print(F("0#")); return; }
    pmRemoveAt(numSyncPoints - 1);
    pmFromMemory = false; pmSuspectArmed = false;
    pmFit();
    pmSave();
    updatePos();
    trkHere();
    if (tracking) force_tracking_rebase = true;
    out.print(F("1#")); return;
  }
  if(c1=='C'&&c2=='M'){
    // Reponse OnStep (driver INDI lx200_OnStep) : "N/A#" = sync faite,
    // "E<chiffre>#" = refus. Toute autre reponse donne dans Ekos
    // "Unexpected return on sync call!" et fait echouer l'alignement.
    if(!timeSet) { out.print(F("E9#")); return; }   // 9 = erreur non precisee (heure non reglee)
    // Pendant un GoTo (commande servie par la boucle du GoTo), la monture est
    // entre deux positions : le point serait faux. Refus comme OnStep (E5).
    if(slewing) { out.print(F("E5#")); return; }
    double ra_h=inRA/3600.0, dec_d=inDEC/3600.0;
    if (syncNearPole(dec_d)) { out.print(F("E6#")); return; }
    
    // MODELE N-ETOILES
    double ideal_alt, ideal_az;
    ideal_rd2aa_at(ra_h, dec_d, &ideal_alt, &ideal_az, 0.0);
    
    double mach_az_norm = fmod(currAz, 360.0);
    if(mach_az_norm < 0) mach_az_norm += 360.0;

    // Ecart entre la position de la monture et celle que le modele attend pour
    // cette etoile (deg, sur le ciel).
    double da, de;
    pmCorr(ideal_az, ideal_alt, &da, &de);
    double ea = pmWrap(mach_az_norm - ideal_az - da) * cos(currAlt * DEG_TO_RAD);
    double ee = pmWrap(currAlt - ideal_alt - de);
    double err = sqrt(ea * ea + ee * ee);
    if (numSyncPoints == 0) err = 0.0;

    // Premier sync apres un redemarrage, avec le modele garde en memoire : s'il
    // s'en ecarte de plus de PM_REUSE_MAX, la monture a ete remontee, deplacee
    // ou a perdu sa position. L'ancien modele est efface avant d'ajouter ce point.
    if (pmFromMemory) {
      pmFromMemory = false;
      if (err > PM_REUSE_MAX) { pmClear(); err = 0.0; }
    }

    int foundIdx = -1;
    for(int i=0; i<numSyncPoints; i++) {
        if (pmDist(ideal_az, ideal_alt, syncPoints[i].ideal_az, syncPoints[i].ideal_alt) < 0.01) {
            foundIdx = i;
            break;
        }
    }

    // Synchro suspecte : le modele (3 points ou plus) attendait la monture
    // ailleurs, de beaucoup plus que son ecart habituel. Le plus souvent, ce
    // n'est pas l'etoile demandee qui est centree : refusee, rien ne change.
    // Refaite au meme endroit, c'est que la monture a bouge (choc, embrayage) :
    // l'ancien modele est efface et l'on repart de cette etoile.
    if (foundIdx < 0 && numSyncPoints >= 3) {
      double lim = PM_OUTLIER_MIN;
      if (pmRms > 0.0 && 5.0 * pmRms > lim) lim = 5.0 * pmRms;
      if (err > lim) {
        if (pmSuspectArmed && pmDist(ideal_az, ideal_alt, pmSuspectAz, pmSuspectAlt) < PM_OUTLIER_SAME) {
          pmClear();
        } else {
          pmSuspectArmed = true; pmSuspectAz = ideal_az; pmSuspectAlt = ideal_alt;
          pmLastErr = err;
          // E9 pour INDI ("Unspecified Error") ; apres la virgule, l'ecart en deg
          // pour les applis GotoAndrivet (carte du ciel, raquette).
          out.print(F("E9,")); out.print(err, 1); out.write('#');
          return;
        }
      }
    }
    pmSuspectArmed = false;
    pmLastErr = err;

    // Meme etoile qu'un point existant : il est remplace et devient le plus recent.
    if (foundIdx >= 0) pmRemoveAt(foundIdx);
    pmAppend(ideal_az, ideal_alt, mach_az_norm, currAlt);
    
    pmFit();
    pmSave();
    currRA=inRA; currDEC=inDEC;
    setTrk(ra_h, dec_d);
    synced=true; updatePos();
    if (tracking) force_tracking_rebase = true;
    saveStateToEEPROM();
    out.print(F("N/A#")); return;
  }
  // :CS# : sync SANS reponse, comme OnStep ("Sync's fail silently"). Le pilote ASCOM
  // OnStep synchronise par :CS# et ne lit rien : le "N/A#" renvoye restait dans son
  // tampon et decalait les reponses suivantes. :CM# repond toujours "N/A#".
  if(c1=='C'&&c2=='S'){
    if(!timeSet || slewing) return;
    double ra_h=inRA/3600.0, dec_d=inDEC/3600.0;
    if (syncNearPole(dec_d)) return;
    // Position machine AVEC le modele de pointage, comme le suivi (rd2mach) : avec
    // ideal_rd2aa_at (sans modele), le suivi visait ensuite une autre position et la
    // monture glissait de l'ecart du modele juste apres la synchronisation.
    rd2mach(ra_h,dec_d,&currAlt,&currAz);
    {
      // Le compteur de l'axe 1 est recale : l'origine du tour de vis (PEC) le suit,
      // la vis, elle, n'a pas tourne.
      long oldRaw = azPos;
      long newRaw = azPosFromAz(currAz) + pecOffsetSteps(oldRaw);
      pecRef += newRaw - oldRaw;
      azPos = newRaw;
    }
    altPos=(long)(currAlt*ALT_PPD);
    currRA=inRA; currDEC=inDEC;
    setTrk(ra_h, dec_d);
    synced=true; updatePos();
    // Comme :CM : sans ce recalage, le suivi gardait jusqu'a 5 s sa base d'avant
    // le sync et la monture s'ecartait de ~1,5' avant de revenir (vu avec NINA).
    if (tracking) force_tracking_rebase = true;
    saveStateToEEPROM();
    return;
  }

  
  if(c1=='X'&&c2=='S'){
    if(c3=='1') { 
        spiralActive = true; 
        spiralDirection = 0;
        spiralSegmentLength = 1;
        spiralCurrentStep = 0;
        spiralNextMs = millis();
        out.write('1'); return; 
    }
    if(c3=='0') { 
        spiralActive = false;
        azMove = 0; altMove = 0;
        out.write('1'); return; 
    }
  }
  
  // :XPW[n]# (extension GotoAndrivet) : dents de la roue de l'axe 1, pour le PEC
  // (0 = pas de PEC, jusqu'a 2000). Lecture sans valeur. Changer la valeur efface
  // la courbe enregistree.
  if(c1=='X'&&c2=='P'&&c3=='W'){
    if(ci==4) { out.print((unsigned)wormTeeth); out.write('#'); return; }
    long v = atol(cmd+4);
    if(v < 0 || v > 2000) { out.print(F("0#")); return; }
    if((uint16_t)v != wormTeeth) { wormTeeth = (uint16_t)v; pecClear(); }
    saveStateToEEPROM();
    out.print(F("1#")); return;
  }
  if(c1=='X'&&c2=='B'){
    if(c3=='z') { backlashAz=atoi(cmd+4); saveStateToEEPROM(); out.write('1'); return; }
    if(c3=='a') { backlashAlt=atoi(cmd+4); saveStateToEEPROM(); out.write('1'); return; }
  }
  if(c1=='G'&&c2=='B'&&c3=='z') { out.print(backlashAz); out.write('#'); return; }
  if(c1=='G'&&c2=='B'&&c3=='a') { out.print(backlashAlt); out.write('#'); return; }

  // Commands for Derotator and Focus
  if(c1=='X'&&c2=='D'){
    if(c3=='e') { derotEnabled=(cmd[4]=='1'); saveStateToEEPROM(); out.write('1'); return; }
    if(c3=='p') { derotPPD=atof(cmd+4); saveStateToEEPROM(); out.write('1'); return; }
    if(c3=='a') { derotTarget=atof(cmd+4); out.write('1'); return; }
  }
  if(c1=='X'&&c2=='F'){
    if(c3=='e') { focusEnabled=(cmd[4]=='1'); saveStateToEEPROM(); out.write('1'); return; }
    if(c3=='S') {
      if(ci==4) { out.write(useSpiDrivers ? '1' : '0'); out.write('#'); return; }
      useSpiDrivers=(cmd[4]=='1'); saveStateToEEPROM(); tmcService(true); out.print(F("1#")); return;
    }
    if(c3=='s') { focusSpeed=1000; out.write('1'); return; } // Slow
    if(c3=='f') { focusSpeed=200; out.write('1'); return; } // Fast
    if(c3=='+') { focusMove=1; digitalWrite(FOCUS_EN,LOW); out.write('1'); return; }
    if(c3=='-') { focusMove=-1; digitalWrite(FOCUS_EN,LOW); out.write('1'); return; }
    if(c3=='Q') { focusMove=0; digitalWrite(FOCUS_EN,HIGH); out.write('1'); return; }
  }

  // TMC5160 (SPI1). Axe : a = AZ, e = ALT, d = DEROT, f = FOCUS (comme :BGa/:BGe).
  // Les reglages repondent "1#" ou "0#" (valeur refusee).
  //   :XTS#            etat "<spi>,<az>,<alt>,<derot>,<focus>#" (codes de tmcState)
  //   :XTI<axe>[mA]#   courant de marche en mA RMS (100..3000), lecture sans valeur
  //   :XTH[pct]#       courant de maintien en % du courant de marche (0..100)
  //   :XTP[0|1]#       stealthChop a basse vitesse
  //   :XTM<d|f>[n]#    micro-pas du derotateur / focuseur (AZ/ALT : :BSm)
  //   :XTC#            reconfigure tous les drivers
  if(c1=='X'&&c2=='T'){
    int axi = -1;
    if(ci>=5) { const char* p = strchr("aedf", cmd[4]); if(p && cmd[4]) axi = p - "aedf"; }
    if(c3=='S') {
      out.write(useSpiDrivers ? '1' : '0');
      for(int i=0;i<4;i++) { out.write(','); out.write(tmcState[i]); }
      out.write('#'); return;
    }
    if(c3=='I' && axi>=0) {
      if(ci==5) { out.print(tmcCurrent[axi]); out.write('#'); return; }
      long v = atol(cmd+5);
      if(v < 100 || v > 3000) { out.print(F("0#")); return; }
      tmcCurrent[axi] = (uint16_t)v; saveStateToEEPROM(); tmcService(true); out.print(F("1#")); return;
    }
    if(c3=='H') {
      if(ci==4) { out.print(tmcHoldPct); out.write('#'); return; }
      long v = atol(cmd+4);
      if(v < 0 || v > 100) { out.print(F("0#")); return; }
      tmcHoldPct = (uint8_t)v; saveStateToEEPROM(); tmcService(true); out.print(F("1#")); return;
    }
    if(c3=='P') {
      if(ci==4) { out.write(tmcStealth ? '1' : '0'); out.write('#'); return; }
      tmcStealth = (cmd[4]=='1'); saveStateToEEPROM(); tmcService(true); out.print(F("1#")); return;
    }
    if(c3=='M' && (axi==2 || axi==3)) {
      uint16_t& ms = (axi==2) ? tmcMicroDerot : tmcMicroFocus;
      if(ci==5) { out.print(ms); out.write('#'); return; }
      long v = atol(cmd+5);
      if(tmcMres((uint16_t)v) < 0 || v > 256) { out.print(F("0#")); return; }
      ms = (uint16_t)v; saveStateToEEPROM(); tmcService(true); out.print(F("1#")); return;
    }
    if(c3=='C') { tmcService(true); out.print(F("1#")); return; }
    out.print(F("0#")); return;
  }

  if(c1=='D'){ if(slewing)out.write(127); out.write('#'); return; }

  if(c1=='T'&&c2=='e'){
    // Suivi arrete (parking, :Td, demarrage) : on suit la ou pointe la
    // monture. trkRA/trkDec gardaient sinon l'ancienne cible (dernier objet
    // avant :hP, ou TSL du demarrage calcule avant le reglage de l'heure) et
    // la correction de doTrack() y ramenait la monture. Pendant un GoTo,
    // trkRA est la cible du GoTo : on n'y touche pas.
    if (!tracking && !slewing) {
      updatePos();
      trkHere();
    }
    tracking=true; parked=false; enableMotors(true);
    out.write('1'); return;
  }
  if(c1=='T'&&c2=='d'){ tracking=false; out.write('1'); return; }
  // Vitesses de suivi SANS reponse, comme OnStep (pilote ASCOM OnStep : un "1" en
  // trop decalait ses lectures). INDI les envoie sans attendre de reponse.
  if(c1=='T'&&c2=='Q'){ setTrackRate(0); return; }
  if(c1=='T'&&c2=='L'){ setTrackRate(1); return; }
  if(c1=='T'&&c2=='S'){ setTrackRate(2); return; }
  // Compensation (driver INDI : "Full Compensation" = :To#, "Refraction" = :Tr#,
  // "Off" = :Tn#). Ici les deux premieres reviennent au meme : la refraction est
  // corrigee au pointage et au suivi, sur les deux axes. '1' = accepte.
  if(c1=='T'&&(c2=='o'||c2=='r')){ setRefraction(true);  out.write('1'); return; }
  if(c1=='T'&&c2=='n'){ setRefraction(false); out.write('1'); return; }
  // Commandes de suivi acquittees sans effet. Attention a la convention du
  // driver INDI : sendOnStepCommand() renvoie (reponse == '0') et l'appelant
  // teste !sendOnStepCommand(), donc c'est '1' qui fait passer l'interrupteur
  // en OK. Une ABSENCE de reponse y arrive aussi, mais apres 2 s de timeout
  // et un warning "Check connection" trompeur : d'ou ces bouchons.
  //
  // :T1#/:T2# (suivi mono-axe / bi-axes) : rien a selectionner ici, le nombre
  // d'axes suivis decoule de la geometrie (les deux en AltAz, l'axe horaire
  // seul en fourche equatoriale). Acquitter est donc exact.
  if(c1=='T'&&(c2=='R'||c2=='K'||c2=='+'||c2=='-')){ return; }   // OnStep : rien
  if(c1=='T'&&(c2=='1'||c2=='2')){ out.write('1'); return; }
  if(c1=='A'&&c2=='P'){
    // Suivi arrete (parking, :Td, demarrage) : on suit la ou pointe la
    // monture. trkRA/trkDec gardaient sinon l'ancienne cible (dernier objet
    // avant :hP, ou TSL du demarrage calcule avant le reglage de l'heure) et
    // la correction de doTrack() y ramenait la monture. Pendant un GoTo,
    // trkRA est la cible du GoTo : on n'y touche pas.
    if (!tracking && !slewing) {
      updatePos();
      trkHere();
    }
    tracking=true; parked=false; enableMotors(true);
    saveStateToEEPROM(); return;
  }
  if(c1=='A'&&c2=='L'){ tracking=false; saveStateToEEPROM(); return; }

  if(c1=='R'){
    // Extension GotoAndrivet : :Rg<x.xx># regle la vitesse de guidage
    // impulsionnel, en multiple du sideral. Hors OnStep standard, ou la
    // famille :R ne porte que les vitesses de slew et ne repond rien. Sans
    // risque de desynchronisation : le driver INDI n'emet jamais cette
    // commande (GuideRate y est declare IP_RO, donc en lecture seule), et
    // le 'g' minuscule ne collisionne avec aucun :RG/:RC/:RM/:RS/:Rn.
    // La valeur est relue par :GX90# et par la queue de :GU#, et prise en
    // compte des l'impulsion :Mg suivante.
    if(c2=='g'){
      double r = atof(cmd+3);
      if(r < 0.1 || r > 1.0){ out.write('0'); return; }
      guideRate = r;
      out.write('1'); return;
    }
    switch(c2){
      case 'G':slowSpeed=2;break; case 'C':slowSpeed=4;break;
      case 'M':slowSpeed=8;break; case 'S':slowSpeed=16;break;
      default:
        if(c2>='1'&&c2<='9') slowSpeed=2*(c2-'0');
        break;
    }
    return;
  }

  if(c1=='B' && (c2=='V'||c2=='v')){
    if(c2=='v'){
      out.print((int)(maxSlewRate*10)); out.write('#'); return;
    }
    uint8_t i = 3;
    while(i<ci && (cmd[i]==' '||cmd[i]=='\t')) i++;
    long n = 0; bool hasNum = false;
    while(i<ci && cmd[i]>='0' && cmd[i]<='9'){ n = n*10 + (cmd[i]-'0'); i++; hasNum=true; }
    if(!hasNum){ out.write('0'); return; }
    double rate = n / 10.0;
    if(rate < 0.5) rate = 0.5;
    if(rate > 25.0) rate = 25.0;
    maxSlewRate = rate;
    double d = 1.0e6 / (AZ_PPD * rate);
    if(d < (double)STEP_DELAY_FAST) d = STEP_DELAY_FAST;
    if(d > (double)MAX_DELAY)       d = MAX_DELAY;
    stepDelaySlew = (unsigned long)d;
    saveStateToEEPROM(); 
    out.print(F("1#")); return;
  }
  
  if(c1=='B' && c2=='b'){
    if(ci>=4) {
      if(cmd[3] == '0') { buzzerEnabled = false; saveStateToEEPROM(); }
      else if(cmd[3] == '1') { buzzerEnabled = true; saveStateToEEPROM(); }
      else if(cmd[3] == 'p') {
        if(buzzerEnabled) {
          tone(BUZZER_PIN, BUZZ_FREQ);
          delay(80);
          noTone(BUZZER_PIN);
          digitalWrite(BUZZER_PIN, LOW);
        }
      }
    }
    out.write(buzzerEnabled ? '1' : '0'); 
    out.write('#');
    return;
  }
  
  if(c1=='B' && c2=='M'){
    if(ci>=4) {
      uint8_t newType = mountType;
      if(c3=='a') newType = 0;
      else if(c3=='e') newType = 1;
      else if(c3=='g') newType = 2;
      else if(c3=='l') newType = 3;      // AltAlt
      // Position de parking par defaut : horizon nord en AltAz, pole en equatorial,
      // zenith en AltAlt.
      // Laissee au defaut de l'ancien type, elle suit le nouveau. Sinon, d'equatorial
      // en AltAz, le parking visait 90 deg, au-dessus de ALT_MAX : la monture se
      // declarait parquee sans avoir bouge.
      // (az = 0 reste accepte en allemande : c'etait son defaut avant az = 90.)
      if (newType != mountType && parkAlt == homeAlt(mountType)
          && (parkAz == homeAz(mountType) || parkAz == 0.0)) {
        parkAlt = homeAlt(newType);
        parkAz  = homeAz(newType);
      }
      if (newType != mountType) { mountType = newType; pmClear(); pecClear(); }
      saveStateToEEPROM();
      out.print(F("1#")); return;
    } else {
      out.print(mountType); out.write('#'); return;
    }
  }
  
  if(c1=='B' && c2=='G'){
    if(ci>=5) {
      double ratio = atof(cmd+4);
      if(ratio > 1.0) {
        if (slewing) { out.print(F("0#")); return; }   // le slew en cours compte ses pas avec l'ancien PPD
        if(c3=='a') gearRatioAZ = ratio;
        else if(c3=='e') gearRatioALT = ratio;
        changeMechanics();
        saveStateToEEPROM();
      }
      out.print(F("1#")); return;
    } else if (ci==4) {
      if(c3=='a') out.print(gearRatioAZ);
      else if(c3=='e') out.print(gearRatioALT);
      out.write('#'); return;
    }
  }
  
  if(c1=='B' && c2=='R'){
    if(ci>=5) {
      bool rev = (cmd[4]=='1');
      bool &r = (c3=='a') ? azReversed : altReversed;
      if ((c3=='a' || c3=='e') && rev != r) { r = rev; pmClear(); if (c3=='a') pecClear(); }
      saveStateToEEPROM();
      out.print(F("1#")); return;
    } else {
      if(c3=='a') out.print(azReversed ? F("1#") : F("0#"));
      else if(c3=='e') out.print(altReversed ? F("1#") : F("0#"));
      return;
    }
  }
  
  if(c1=='b' && c2=='g') {
    if(ci >= 4) {
      if(cmd[3] == '0') { gpsEnabled = false; gpsSearchStart = 0; saveStateToEEPROM(); }
      else if(cmd[3] == '1') { gpsEnabled = true; gpsSearchStart = 0; gpsHasFixedOnce = false; saveStateToEEPROM(); }
    }
    out.write(gpsEnabled ? '1' : '0');
    out.write('#');
    return;
  }

  
  if(c1=='B' && c2=='S'){
    if(ci>=5) {
      long val = atol(cmd+4);
      if(val > 0) {
        if (slewing) { out.print(F("0#")); return; }   // le slew en cours compte ses pas avec l'ancien PPD
        if(c3=='p') motorStepsPerRev = val;
        else if(c3=='m') microstep = (uint16_t)val;
        changeMechanics();
        saveStateToEEPROM();
        if(c3=='m') tmcService(true);   // MRES des TMC5160 AZ/ALT
      }
    }
    out.print(F("1#")); return;
  }

  if(c1=='B' && c2=='P'){
    double val = atof(cmd+4);
    if(c3=='a') parkAlt = val;
    if(c3=='z') parkAz = val;
    saveStateToEEPROM();
    out.print(F("1#")); return;
  }

  if(c1=='h'&&c2=='P'){
    if (slewing) { out.write('0'); return; }
    out.write('1'); 
    tracking=false;
    bool arrived = true;
    if (!alarmActive) {
      double pAlt = parkAlt;
      double pAz = parkAz;
      long pRA, pDEC;
      mach2rd(pAlt, pAz, &pRA, &pDEC);
      inRA = pRA;
      inDEC = pDEC;
      arrived = (slewToAA(pAlt, pAz) != 0);
    }
    // Arret (:Q#) pendant le trajet : la monture n'est pas au parking et ne doit
    // pas se dire parquee (au redemarrage, elle se croirait au parking). La
    // butee basse, elle, la parque deja dans slewToAA (alarmActive).
    if (arrived || alarmActive) { parked=true; enableMotors(false); }
    saveStateToEEPROM();
    return;
  }
  if(c1=='h'&&c2=='R'){
    if (alarmActive) { out.write('0'); return; }
    parked=false; enableMotors(true); saveStateToEEPROM(); out.write('1'); return;
  }
  if(c1=='P'&&c2=='O'){
    if (alarmActive) { out.write('0'); return; }
    parked=false; enableMotors(true); saveStateToEEPROM(); out.write('1'); return;
  }
  // :hQ# (OnStep) : la position courante devient la position de parking.
  // C'est ce qu'envoie Ekos/INDI ("Set current as park", SetCurrentPark()) et
  // il attend '1'. Repondait l'etat parque, sans rien enregistrer : Ekos
  // croyait le parking defini. Refuse en mouvement, et du cote retourne de
  // l'allemande (Dec moteur hors -90..90, que loadStateFromEEPROM() rejette).
  if(c1=='h'&&c2=='Q'){
    noInterrupts();
    long aP = azPos, lP = altPos;
    interrupts();
    aP -= pecOffsetSteps(aP);
    double pAz  = fmod((double)aP / AZ_PPD, 360.0);
    if (pAz < 0.0) pAz += 360.0;
    double pAlt = (double)lP / ALT_PPD;
    if (slewing || pAlt < -90.0 || pAlt > 90.0) { out.write('0'); return; }
    parkAz = pAz; parkAlt = pAlt;
    saveStateToEEPROM();
    out.write('1'); return;
  }
  // :hC# (retour au zero) et :hF# : sans reponse, comme OnStep.
  if(c1=='h'&&c2=='C'){
    if (slewing) return;
    double pAlt = homeAlt(mountType);
    double pAz = homeAz(mountType);
    long pRA, pDEC;
    mach2rd(pAlt, pAz, &pRA, &pDEC);
    inRA = pRA;
    inDEC = pDEC;
    slewToAA(pAlt, pAz); atHome=true;
    saveStateToEEPROM();
    return;
  }
  if(c1=='h'&&c2=='F'){ return; }

  if(c1=='S' && (c2=='t' || c2=='g') && ci>=6){
    uint8_t i=3; int8_t sg=1;
    while(i<ci && cmd[i]==' ') i++;
    if(i<ci && cmd[i]=='+') { sg=1; i++; }
    else if(i<ci && cmd[i]=='-') { sg=-1; i++; }
    while(i<ci && cmd[i]==' ') i++;
    int d=0, m=0, s=0;
    while(i<ci && cmd[i]>='0' && cmd[i]<='9'){ d = d*10 + (cmd[i]-'0'); i++; }
    if(i<ci && (cmd[i]=='*' || cmd[i]==':' || (unsigned char)cmd[i]==0xDF || cmd[i]=='\xDF' || cmd[i]==' ')){
      i++;
      while(i<ci && cmd[i]>='0' && cmd[i]<='9'){ m = m*10 + (cmd[i]-'0'); i++; }
      if(i<ci && (cmd[i]==':'||cmd[i]=='\''||cmd[i]=='*')){
        i++;
        while(i<ci && cmd[i]>='0' && cmd[i]<='9'){ s = s*10 + (cmd[i]-'0'); i++; }
      }
    }
    double val = sg * (d + m/60.0 + s/3600.0);
    // Valeur hors plage refusee ("0", comme le LX200). Sans ce garde-fou, une
    // latitude absurde etait acceptee puis reformatee par :Gt dans buf[16] :
    // a partir de 8 chiffres de degres, sprintf deborde sur la pile.
    if(fabs(val) > (c2=='t' ? 90.0 : 360.0)) { out.write('0'); return; }
    if(c2=='t') siteLat = val;
    else {
      siteLon = -val;
      while(siteLon <= -180.0) siteLon += 360.0;
      while(siteLon >   180.0) siteLon -= 360.0;
    }
    saveStateToEEPROM(); 
    out.write('1'); return;
  }
  if(c1=='S'&&c2=='G' && ci>=4){
    // Convention LX200/OnStep, celle du driver INDI : UTC+2 -> :SG-02#. INDI
    // envoie "sHH:MM", d'ou la lecture des minutes. Avant, le firmware prenait
    // le signe inverse : avec Ekos, l'heure UTC etait fausse de deux fois le
    // decalage (4 h en ete), et l'heure siderale avec.
    double h = atof(cmd+3);
    const char* colon = strchr(cmd+3, ':');
    if (colon) { double mn = atof(colon+1) / 60.0; h += (cmd[3]=='-') ? -mn : mn; }
    if (fabs(h) > 14.0) { out.write('0'); return; }
    utcOff = h; out.write('1'); return;
  }
  if(c1=='S'&&c2=='L' && ci>=11){
    dt_h =(cmd[3]-'0')*10+(cmd[4]-'0');
    dt_mi=(cmd[6]-'0')*10+(cmd[7]-'0');
    dt_s =(cmd[9]-'0')*10+(cmd[10]-'0');
    lastClkMs=millis();
    timeSet = true;
    out.write('1'); return;
  }
  if(c1=='S'&&c2=='C' && ci>=11){
    dt_m=(cmd[3]-'0')*10+(cmd[4]-'0');
    dt_d=(cmd[6]-'0')*10+(cmd[7]-'0');
    dt_y=2000+(cmd[9]-'0')*10+(cmd[10]-'0');
    timeSet = true;
    // "1" seul, comme OnStep (pilote ASCOM OnStep, driver INDI lx200_OnStep). La
    // reponse longue du LX200 ("1Updating#...#") laissait deux "#" dans le tampon
    // du pilote ASCOM, qui ne le vide pas : toutes les reponses suivantes etaient
    // decalees. Les applis GotoAndrivet acceptent les deux formes.
    out.write('1'); return;
  }
  // :SX9A,<t># temperature (deg C), :SX9B,<p># pression (hPa), :SX9C,<h>#
  // humidite (%), comme OnStep. '1' = accepte, '0' = hors plage. Le pilote INDI
  // les envoie sans lire la reponse et vide le tampon ensuite.
  if(c1=='S'&&c2=='X'&&cmd[3]=='9'&&ci>=7&&cmd[5]==','){
    double v = atof(cmd+6);
    if(cmd[4]=='A'){ if(v<-60.0||v>60.0){ out.write('0'); return; } refrTempC=v; weatherTSet=true; out.write('1'); return; }
    if(cmd[4]=='B'){ if(v<500.0||v>1100.0){ out.write('0'); return; } refrPressHpa=v; weatherPSet=true; out.write('1'); return; }
    if(cmd[4]=='C'){ if(v<0.0||v>100.0){ out.write('0'); return; } weatherHum=v; weatherHSet=true; out.write('1'); return; }
  }
  if(c1=='S'&&c2=='X'){ out.write('1'); return; }
  if(c1=='S'&&(c2=='h'||c2=='o')){ out.write('1'); return; }
  if(c1=='S'&&(c2=='M'||c2=='N'||c2=='O'||c2=='P')){ out.write('1'); return; }
  if(c1=='S'&&c2=='B'){ out.write('0'); return; }

  if(c1=='A'&&c2=='?'){ out.print(F("300#")); return; }
  if(c1=='A'&&((c2>='0'&&c2<='9')||c2=='W'||c2=='+'||c2=='-')){
    out.write('1'); return;
  }

  if(c1=='F' || c1=='f'){ out.print(F("0#")); return; }
  // Jeu (backlash) au format OnStep, en secondes d'arc (0 a 3600), converti en pas :
  //   :%BR# / :%BD#      lecture  -> n#
  //   :$BRn# / :$BDn#    reglage  -> 1 (ou 0 si n hors plage)
  // R = axe 1 (AD/azimut), D = axe 2 (dec/hauteur). Le pilote ASCOM OnStep et le
  // driver INDI envoient :$BRn# sans virgule ; l'ancienne lecture attendait une
  // virgule, repondait "0#" (echec) et la lecture renvoyait toujours 0.
  // Plafond de 10000 pas : au-dela, le chargement de l'EEPROM remet le jeu a 0.
  if((c1=='$'||c1=='%') && c2=='B' && (c3=='R'||c3=='D')){
    double ppd = (c3=='R') ? AZ_PPD : ALT_PPD;
    if(c1=='%'){
      uint16_t steps = (c3=='R') ? backlashAz : backlashAlt;
      long sec = lround((double)steps * 3600.0 / ppd);
      if(sec > 3600) sec = 3600;
      out.print(sec); out.write('#'); return;
    }
    if(ci < 5){ out.write('0'); return; }
    long sec = atol(cmd+4);
    if(sec < 0 || sec > 3600){ out.write('0'); return; }
    long steps = lround((double)sec * ppd / 3600.0);
    if(steps > 10000) steps = 10000;
    if(c3=='R') backlashAz = (uint16_t)steps; else backlashAlt = (uint16_t)steps;
    saveStateToEEPROM();
    out.write('1'); return;
  }
  // PEC, commandes OnStep : voir pecCommand(). Sans reponse, sauf :$QZ?#.
  if(c1=='$' && c2=='Q' && c3=='Z' && ci>=5){ pecCommand(cmd[4], out); return; }
  if(c1=='$'||c1=='%'){ out.print(F("0#")); return; }
  if(c1=='B'&&(c2=='+'||c2=='-')){ return; }
  if(c1=='U'&&ci==2){ return; }

  if(c1>='0'&&c1<='9'){ out.write('1'); return; }

  out.print(F("0#"));
}

// ======================== BUZZER ===========================

#define NOTE_C5  523
#define NOTE_E5  659
#define NOTE_G5  784
#define NOTE_C6  1047

void playStartupMelody() {
  if(!buzzerEnabled) return;
  tone(BUZZER_PIN, NOTE_C5); delay(150);
  tone(BUZZER_PIN, NOTE_E5); delay(150);
  tone(BUZZER_PIN, NOTE_G5); delay(150);
  tone(BUZZER_PIN, NOTE_C6); delay(300);
  noTone(BUZZER_PIN);
}

void playArrivalMelody() {
  if(!buzzerEnabled) return;
  tone(BUZZER_PIN, NOTE_G5); delay(150);
  tone(BUZZER_PIN, NOTE_C6); delay(300);
  noTone(BUZZER_PIN);
}

static bool firstCmdReceived  = false;
static bool connectBeepActive = false;
static uint8_t connectBeepStep = 0;
static unsigned long connectBeepNext = 0;

static bool slewBuzzActive = false;
static bool slewBuzzState  = false;
static unsigned long slewBuzzNext = 0;

void triggerConnectBeep(){
  if(!buzzerEnabled) return;
  connectBeepActive = true;
  connectBeepStep   = 0;
  connectBeepNext   = millis();
}

static bool gpsFixBeepActive = false;
static uint8_t gpsFixBeepStep = 0;
static unsigned long gpsFixBeepNext = 0;

void triggerGpsFixBeep(){
  if (!buzzerEnabled) return;
  gpsFixBeepActive = true;
  gpsFixBeepStep   = 0;
  gpsFixBeepNext   = millis();
}

void updateBuzzer(){
  unsigned long now = millis();

  static bool alarmBuzzActive = false;
  static bool alarmBuzzState = false;
  static unsigned long alarmBuzzNext = 0;

  if (alarmActive && buzzerEnabled) {
    if (!alarmBuzzActive) {
      alarmBuzzActive = true;
      alarmBuzzState = true;
      alarmBuzzNext = now + 150;
      tone(BUZZER_PIN, 1500);
    } else if (now >= alarmBuzzNext) {
      if (alarmBuzzState) {
        noTone(BUZZER_PIN);
        digitalWrite(BUZZER_PIN, LOW);
        alarmBuzzState = false;
        alarmBuzzNext = now + 150;
      } else {
        tone(BUZZER_PIN, 1500);
        alarmBuzzState = true;
        alarmBuzzNext = now + 150;
      }
    }
    return;
  } else if (alarmBuzzActive) {
    noTone(BUZZER_PIN);
    digitalWrite(BUZZER_PIN, LOW);
    alarmBuzzActive = false;
  }
  
  static bool limitBuzzActive = false;
  bool tryingForbiddenMove = false;
  if (mountType == 0 && altMove != 0) {
    double nA = (double)(altPos + altMove)/ALT_PPD;
    if (nA < ALT_MIN || nA > ALT_MAX) {
      tryingForbiddenMove = true;
    }
  }
  if (mountType == 3 && altMove != 0) {
    double nA = (double)(altPos + altMove)/ALT_PPD;
    if (fabs(nA) > ALT_MAX && fabs(nA) > fabs((double)altPos/ALT_PPD)) tryingForbiddenMove = true;
  }

  if (tryingForbiddenMove && buzzerEnabled) {
    if (!limitBuzzActive) {
      tone(BUZZER_PIN, BUZZ_FREQ);
      limitBuzzActive = true;
    }
    return;
  } else if (limitBuzzActive) {
    noTone(BUZZER_PIN);
    digitalWrite(BUZZER_PIN, LOW);
    limitBuzzActive = false;
  }

  if(connectBeepActive){
    if(now < connectBeepNext) return;
    switch(connectBeepStep){
      case 0: case 2: case 4:
        tone(BUZZER_PIN, BUZZ_FREQ);
        connectBeepNext = now + 80; break;
      case 1: case 3:
        noTone(BUZZER_PIN);
        connectBeepNext = now + 120; break;
      case 5:
        noTone(BUZZER_PIN);
        digitalWrite(BUZZER_PIN, LOW);
        connectBeepActive = false; return;
    }
    connectBeepStep++;
    return;
  }

  if(gpsFixBeepActive){
    if(now < gpsFixBeepNext) return;
    switch(gpsFixBeepStep){
      case 0:
        tone(BUZZER_PIN, 261); gpsFixBeepNext = now + 200; break; // C4
      case 1:
        tone(BUZZER_PIN, 329); gpsFixBeepNext = now + 200; break; // E4
      case 2:
        tone(BUZZER_PIN, 392); gpsFixBeepNext = now + 400; break; // G4
      case 3:
        noTone(BUZZER_PIN);
        digitalWrite(BUZZER_PIN, LOW);
        gpsFixBeepActive = false; return;
    }
    gpsFixBeepStep++;
    return;
  }

  static unsigned long slowMoveStartMs = 0;
  bool currentlyMovingSlow = (azMove != 0 || altMove != 0);
  if (currentlyMovingSlow) {
    if (slowMoveStartMs == 0) {
      slowMoveStartMs = now;
    }
  } else {
    slowMoveStartMs = 0;
  }

  bool shouldBuzz = (slewing && buzzerEnabled) || 
                    (currentlyMovingSlow && (now - slowMoveStartMs >= 2000) && buzzerEnabled);

  if(shouldBuzz && !slewBuzzActive){
    slewBuzzActive = true; slewBuzzState  = true;
    slewBuzzNext   = now + 80;
    tone(BUZZER_PIN, BUZZ_FREQ); return;
  }
  if(!shouldBuzz && slewBuzzActive){
    slewBuzzActive = false; slewBuzzState  = false;
    noTone(BUZZER_PIN);
    digitalWrite(BUZZER_PIN, LOW); return;
  }
  if(!slewBuzzActive) return;
  if(now < slewBuzzNext) return;
  if(slewBuzzState){
    noTone(BUZZER_PIN);
    slewBuzzState = false; slewBuzzNext  = now + 920;
  } else {
    tone(BUZZER_PIN, BUZZ_FREQ);
    slewBuzzState = true;  slewBuzzNext  = now + 80;
  }
}

// ======================== SETUP/LOOP =======================

void setup() {
  Serial.begin(38400);                    
  Serial3.begin(38400);
  Serial6.begin(38400);   // Port Serie PC
  Serial4.begin(9600);   // [FIX] Port GPS sur Serial4 (Pin 16 RX4, Pin 17 TX4)

  pinMode(AZ_STEP,OUTPUT); pinMode(AZ_DIR,OUTPUT); pinMode(AZ_EN,OUTPUT);
  pinMode(ALT_STEP,OUTPUT);pinMode(ALT_DIR,OUTPUT);pinMode(ALT_EN,OUTPUT);
  pinMode(DEROT_STEP,OUTPUT); pinMode(DEROT_DIR,OUTPUT); pinMode(DEROT_EN,OUTPUT);
  pinMode(FOCUS_STEP,OUTPUT); pinMode(FOCUS_DIR,OUTPUT); pinMode(FOCUS_EN,OUTPUT);
  digitalWrite(DEROT_EN, HIGH);
  digitalWrite(FOCUS_EN, HIGH);
  digitalWrite(AZ_STEP,LOW); digitalWrite(ALT_STEP,LOW);
  enableMotors(false);
  for (int i = 0; i < 4; i++) { pinMode(TMC_CS[i], OUTPUT); digitalWrite(TMC_CS[i], HIGH); }
  pinMode(LED_BUILTIN,OUTPUT);
  digitalWrite(LED_BUILTIN,HIGH); delay(300); digitalWrite(LED_BUILTIN,LOW);
  pinMode(BUZZER_PIN,OUTPUT);
  digitalWrite(BUZZER_PIN,LOW);
  azPos=0; altPos=0;
  loadStateFromEEPROM();
  tmcService(true);
  if (!parked) {
    enableMotors(true);
  }
  lastClkMs=millis(); lastTrkMs=millis();
  updatePos();
  Serial.println(F("GotoAndrivet v9.2 - OnStep ready (Teensy 4.1 Version)"));
  Serial.println(F("Site: Default (0.0000N / 0.0000E)"));
  Serial.println(F("USB:38400 + DIN4(Serial3):38400"));
  Serial3.println(F("GotoAndrivet Teensy v9.2 ready"));
  
  trackingTimer.begin(doTrackingISR, 100); // 100 microseconds = 10 kHz
  
  playStartupMelody();
  delay(100);
  while(Serial.available() > 0) Serial.read();
  while(Serial3.available() > 0) Serial3.read();
  while(Serial6.available() > 0) Serial6.read();
}

static void serveStream(Stream& in, Print& out, char* buf, uint8_t& bi) {
  while(in.available()){
    char c=in.read();
    if(c==' '||c=='\r') continue;
    if(c==6){
      if (mountType == 2) out.write('G');
      else if (mountType == 1) out.write('P');
      else out.write('A');
      if(!firstCmdReceived){ firstCmdReceived=true; triggerConnectBeep(); }
      continue;
    }
    if(c=='#'||c=='\n'){
      buf[bi]='\0';
      if(bi>0 && buf[0]==':'){
        if(!firstCmdReceived){ firstCmdReceived=true; triggerConnectBeep(); }
        processCmd(buf, bi, out);
      }
      bi=0;
    } else {
      if(bi<CMD_MAX-1) buf[bi++]=c; else bi=0;
    }
  }
}

void loop() {
  clk();
  handleGPS(); // [ADD] On ecoute le GPS et on met a l'heure
  tmcService(false);

  // === SPIRAL SEARCH LOGIC ===
  if (spiralActive) {
    if (millis() >= spiralNextMs) {
      azMove = 0; altMove = 0;
      if (spiralDirection == 0) azMove = -1; // East / Right
      else if (spiralDirection == 1) altMove = 1; // North / Up
      else if (spiralDirection == 2) azMove = 1;  // West / Left
      else if (spiralDirection == 3) altMove = -1; // South / Down
      
      unsigned long duration = spiralSegmentLength * 1000UL; // 1s per segment unit
      spiralNextMs = millis() + duration;
      
      spiralDirection = (spiralDirection + 1) % 4;
      spiralCurrentStep++;
      if (spiralCurrentStep >= 2) {
        spiralCurrentStep = 0;
        spiralSegmentLength++;
      }
    }
  }

  // Mouvement lent (boutons E/W/N/S)
  if(!slewing && !parked){
    static int8_t azActiveMove = 0;
    static float azFrequency = 0.0;
    float f_min = 1.0e6 / MAX_DELAY;
    
    if (azMove != 0) {
      azActiveMove = azMove;
      azFrequency = f_min;
    } else {
      azActiveMove = 0;
      azFrequency = 0.0;
    }
    
    static int8_t altActiveMove = 0;
    static float altFrequency = 0.0;
    
    if (altMove != 0) {
      altActiveMove = altMove;
      altFrequency = f_min;
    } else {
      altActiveMove = 0;
      altFrequency = 0.0;
    }
    
    if (azActiveMove != 0 || altActiveMove != 0) {
        unsigned long delayAz = azActiveMove ? (unsigned long)(1.0e6 / azFrequency) : 0xFFFFFFFF;
        unsigned long delayAlt = altActiveMove ? (unsigned long)(1.0e6 / altFrequency) : 0xFFFFFFFF;
        if (delayAz < 5) delayAz = 5;
        if (delayAlt < 5) delayAlt = 5;
        
        while (true) {
            unsigned long nowUs = micros();
            bool azReady = azActiveMove && (nowUs - lastSlowAz >= delayAz);
            bool altReady = altActiveMove && (nowUs - lastSlowAlt >= delayAlt);
            
            if (azReady || altReady) {
                if (azReady) {
                    lastSlowAz = nowUs;
                    setDirAz(azActiveMove);
                    stepPulse(AZ_STEP); azPos+=azActiveMove;
                }
                if (altReady) {
                    lastSlowAlt = nowUs;
                    double nA=(double)(altPos+altActiveMove)/ALT_PPD;
                    bool allowed = false;
                    if (nA >= ALT_MIN && nA <= ALT_MAX) allowed = true;
                    else if (nA < ALT_MIN && altActiveMove > 0) allowed = true;
                    else if (nA > ALT_MAX && altActiveMove < 0) allowed = true;
                    
                    // AltAlt : l'axe 2 n'est pas une hauteur (l'horizon est surveille par
                    // updatePos) ; seul le trou des points nord et sud l'arrete.
                    if (mountType == 3) allowed = (fabs(nA) <= ALT_MAX) || (nA * altActiveMove < 0);
                    if(isEqMount() || allowed){
                        setDirAlt(altActiveMove);
                        stepPulse(ALT_STEP); altPos+=altActiveMove;
                    } else {
                        limitHit=true;
                        altActiveMove = 0;
                        altFrequency = 0.0;
                    }
                }
                break;
            }
            if (Serial3.available() > 0 || Serial.available() > 0 || Serial6.available() > 0) {
                break;
            }
        }
    }
    
    static bool wasMovingSlow = false;
    bool currentlyMovingSlow = (azMove != 0 || altMove != 0 || azActiveMove != 0 || altActiveMove != 0);
    if (currentlyMovingSlow) {
      static unsigned long lastManualUpdMs = 0;
      if (millis() - lastManualUpdMs >= 200) {
        lastManualUpdMs = millis();
        updatePos();
      }
      wasMovingSlow = true;
    } else if (wasMovingSlow) {
      updatePos();
      if (tracking) {
        force_tracking_rebase = true;
      }
      saveStateToEEPROM();
      wasMovingSlow = false;
    }
  }

  
  doTrack();
  pecService();
  updateBuzzer();

  // Handle Derotator
  // L'axe suit l'angle :XDa quel que soit le type de monture : le PC y envoie la compensation de
  // rotation de champ en AltAz, et en equatoriale l'angle de cadrage choisi (rotateur simple).
  if(derotEnabled) {
    long stepsPerRev = (long)(360.0 * derotPPD);
    long targetPos = (long)(derotTarget * derotPPD);
    long diff = targetPos - derotPos;
    if (stepsPerRev > 0) {
      while (diff > stepsPerRev / 2) diff -= stepsPerRev;
      while (diff < -stepsPerRev / 2) diff += stepsPerRev;
    }
    if(abs(diff) > 0) {
      digitalWrite(DEROT_EN, LOW);
      digitalWrite(DEROT_DIR, diff > 0 ? HIGH : LOW);
      digitalWrite(DEROT_STEP, HIGH);
      delayMicroseconds(10);
      digitalWrite(DEROT_STEP, LOW);
      derotPos += (diff > 0 ? 1 : -1);
      delayMicroseconds(200);
    } else {
      digitalWrite(DEROT_EN, HIGH);
    }
  }

  // Handle Focus
  if(focusEnabled && focusMove != 0) {
    digitalWrite(FOCUS_DIR, focusMove > 0 ? HIGH : LOW);
    digitalWrite(FOCUS_STEP, HIGH);
    delayMicroseconds(10);
    digitalWrite(FOCUS_STEP, LOW);
    delayMicroseconds(focusSpeed);
  }

  serveStream(Serial,  Serial,  cmdUsb, ciUsb);

  serveStream(Serial3, Serial3, cmdRj,  ciRj);
  serveStream(Serial6, Serial6, cmdPc,  ciPc);
}
