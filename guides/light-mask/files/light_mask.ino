/*
  Light Mask firmware
  ESP32 DevKit + 2x WS2812B 12-LED rings + INMP441 I2S mic + EC11 rotary encoder

  Needs:
    - Arduino IDE 2.x with "esp32 by Espressif Systems" board package 3.x
      (Board: "ESP32 Dev Module")
    - Library: FastLED (3.7 or newer)

  Rotary encoder module (power it from 3V3, NOT 5V):
    S1 -> GPIO 18, S2 -> GPIO 19, KEY -> GPIO 21, 5V pin -> 3V3, GND -> GND
    Idle:    turn = choose session 1-5 (shown as 1-5 dim LEDs per ring;
             1-4 blue, 5 amber)
             click = start session
    Running: turn = brightness (5 levels)
             click = fade out and stop
    If turning feels backwards, swap the S1 and S2 wires.
    If one click of the knob moves two steps, set ENC_STEPS_PER_DETENT to 2.

  Sessions:
    1 Deep visuals  1 min at 12 Hz, then 10 Hz. 17 min total.
    2 Relax ramp    12 > 11 > 10 > 9 > 8 Hz, 3 min each. 16 min total.
    3 Explore       2 min each at 8, 10, 12, 10 Hz. 9 min total.
    4 Live sound    fixed 10 Hz. Sound changes only brightness and colour. 20 min.
    5 Soothe        no flicker. A slow breathing glow (in 4 s, out 6 s) that drifts
                    from warm amber to soft peach and rose. Breathe along. 12 min.

  SAFETY: flicker can trigger seizures in photosensitive people. Do not use
  with epilepsy, a seizure history, migraines, or a bad reaction to strobes.
  Frequency is hard-limited to 8-12 Hz below. Use sitting or lying down only.
*/

#include <FastLED.h>
#include <ESP_I2S.h>

// ---------- Pins ----------
const int LED_PIN    = 16;
const int ENC_A      = 18;  // S1
const int ENC_B      = 19;  // S2
const int ENC_KEY    = 21;  // push switch
const int ENC_STEPS_PER_DETENT = 4;
const int MIC_SCK    = 26;
const int MIC_WS     = 25;
const int MIC_SD     = 33;

// ---------- Settings ----------
const int      LEDS_PER_RING = 12;
const int      NUM_LEDS      = LEDS_PER_RING * 2;
const float    MIN_HZ        = 8.0f;    // safety clamp, do not widen
const float    MAX_HZ        = 12.0f;   // safety clamp, do not widen
const float    DUTY          = 0.30f;   // fraction of each cycle the light is on
const uint16_t MAX_MA        = 500;     // LED current cap (ESP32 board limit)
const uint8_t  BRIGHT_LEVELS[] = {40, 80, 130, 190, 255};
const int      NUM_BRIGHT    = sizeof(BRIGHT_LEVELS);
const float    FADE_IN_S     = 10.0f;
const float    FADE_OUT_S    = 60.0f;
const float    STOP_FADE_S   = 3.0f;    // fade when START is pressed mid-session
const CRGB     WARM_WHITE    = CRGB(255, 219, 186);  // about 4500 K
const float    MIC_NOISE_FLOOR = 0.002f; // raise if live mode reacts to room hiss

const int      NUM_MODES     = 5;
const int      SOOTHE        = 4;       // mode index of the no-flicker session
const float    SOOTHE_IN_S   = 4.0f;    // breathe in (glow rises)
const float    SOOTHE_OUT_S  = 6.0f;    // breathe out (glow falls)

// ---------- State ----------
CRGB leds[NUM_LEDS];
I2SClass i2s;
bool micOk = false;

int  mode = 0;            // 0..4
int  brightIdx = 1;
bool running = false;
bool stopping = false;
uint32_t sessionStartMs = 0;
uint32_t stopStartMs = 0;
uint32_t cycleStartUs = 0;
uint32_t periodUs = 100000;
bool ledOn = false;
bool idleDirty = true;

// Rotary encoder, decoded in an interrupt so no step is missed.
volatile int32_t encCount = 0;
volatile uint8_t encState = 0;
int32_t encLast = 0;

void IRAM_ATTR encISR() {
  static const int8_t table[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  encState = ((encState << 2) | (digitalRead(ENC_A) << 1) | digitalRead(ENC_B)) & 0x0F;
  encCount += table[encState];
}

// Returns whole detents turned since the last call (+ clockwise, - anticlockwise).
int encoderDetents() {
  int32_t diff = encCount - encLast;
  int d = diff / ENC_STEPS_PER_DETENT;
  encLast += d * ENC_STEPS_PER_DETENT;
  return d;
}

// Audio features written by the audio task (core 0), read by the main loop.
volatile float gLevel = 0, gLow = 0.33f, gMid = 0.33f, gHigh = 0.33f;

// ---------- Sessions ----------
float sessionLengthS(int m) {
  switch (m) {
    case 0: return 17 * 60;
    case 1: return 16 * 60;
    case 2: return 9 * 60;
    case 4: return 12 * 60;
    default: return 20 * 60;
  }
}

float sessionHz(int m, float t) {
  float hz = 10.0f;
  switch (m) {
    case 0: hz = (t < 60) ? 12.0f : 10.0f; break;
    case 1: {
      int step = (int)(t / 180.0f);            // 3 min steps
      if (step > 4) step = 4;
      hz = 12.0f - step;                       // 12,11,10,9,8
      break;
    }
    case 2: {
      const float blocks[] = {8, 10, 12, 10};
      int b = (int)(t / 120.0f);               // 2 min blocks
      if (b > 3) b = 3;
      hz = blocks[b];
      break;
    }
    default: hz = 10.0f; break;                // live mode: fixed
  }
  return constrain(hz, MIN_HZ, MAX_HZ);
}

// 0..1 envelope: fade in, fade out at the end, and the manual stop fade.
float envelope(float t, float len) {
  float e = 1.0f;
  if (t < FADE_IN_S) e = t / FADE_IN_S;
  float left = len - t;
  if (left < FADE_OUT_S) e = min(e, max(0.0f, left / FADE_OUT_S));
  if (stopping) {
    float s = (millis() - stopStartMs) / 1000.0f;
    e = min(e, max(0.0f, 1.0f - s / STOP_FADE_S));
  }
  return e;
}

// ---------- Audio (runs on core 0 so it never disturbs flicker timing) ----------
void audioTask(void *) {
  static int32_t buf[256];
  const float SR = 16000.0f;
  const float aLow = 1.0f - expf(-2.0f * PI * 200.0f / SR);   // ~200 Hz split
  const float aHigh = 1.0f - expf(-2.0f * PI * 2000.0f / SR); // ~2 kHz split
  float dc = 0, lp200 = 0, lp2k = 0, peak = MIC_NOISE_FLOOR;
  float sLow = 0.33f, sMid = 0.33f, sHigh = 0.33f, sLevel = 0;

  for (;;) {
    size_t n = i2s.readBytes((char *)buf, sizeof(buf)) / sizeof(int32_t);
    if (n == 0) { vTaskDelay(1); continue; }

    float eL = 0, eM = 0, eH = 0;
    for (size_t i = 0; i < n; i++) {
      float x = (float)(buf[i] >> 8) / 8388608.0f;  // 24-bit sample to -1..1
      dc += 0.001f * (x - dc);
      x -= dc;
      lp200 += aLow * (x - lp200);
      lp2k  += aHigh * (x - lp2k);
      float lo = lp200, mid = lp2k - lp200, hi = x - lp2k;
      eL += lo * lo; eM += mid * mid; eH += hi * hi;
    }
    eL = sqrtf(eL / n); eM = sqrtf(eM / n); eH = sqrtf(eH / n);
    float total = eL + eM + eH;

    // Automatic gain: follow the recent peak, never below the noise floor.
    peak = max(total, peak * 0.995f);
    if (peak < MIC_NOISE_FLOOR) peak = MIC_NOISE_FLOOR;
    float lvl = min(1.0f, total / peak);
    if (total < MIC_NOISE_FLOOR) lvl = 0;

    // Fast attack, slow release, so brightness swells instead of jittering.
    sLevel += (lvl > sLevel ? 0.5f : 0.05f) * (lvl - sLevel);
    if (total > MIC_NOISE_FLOOR) {
      sLow  += 0.1f * (eL / total - sLow);
      sMid  += 0.1f * (eM / total - sMid);
      sHigh += 0.1f * (eH / total - sHigh);
    }
    gLevel = sLevel; gLow = sLow; gMid = sMid; gHigh = sHigh;
  }
}

// ---------- LEDs ----------
CRGB currentColor(float env) {
  CRGB c;
  float scale = env;
  if (mode == 3) {
    // Bass = red, mids = green, treble = blue, mixed with some white.
    float l = gLow, m = gMid, h = gHigh;
    float mx = max(l, max(m, h));
    if (mx < 0.01f) mx = 0.01f;
    c = CRGB(255 * (0.25f + 0.75f * l / mx),
             255 * (0.25f + 0.75f * m / mx),
             255 * (0.25f + 0.75f * h / mx));
    scale *= 0.35f + 0.65f * gLevel;  // never fully dark: the flicker keeps going
  } else {
    c = WARM_WHITE;
  }
  c.nscale8_video((uint8_t)(255 * constrain(scale, 0.0f, 1.0f)));
  return c;
}

void showIdle() {
  // Steady dim LEDs (no flicker): count = session number.
  fill_solid(leds, NUM_LEDS, CRGB::Black);
  int count = mode + 1;
  CRGB col = (mode == SOOTHE) ? CRGB(30, 12, 0) : CRGB(0, 10, 30);
  for (int i = 0; i < count; i++) {
    leds[i] = col;
    leds[LEDS_PER_RING + i] = col;
  }
  FastLED.setBrightness(255);
  FastLED.show();
}

void startSession() {
  running = true;
  stopping = false;
  sessionStartMs = millis();
  cycleStartUs = micros();
  periodUs = (uint32_t)(1e6f / sessionHz(mode, 0));
  ledOn = false;
}

void endSession() {
  running = false;
  stopping = false;
  idleDirty = true;
}

// ---------- Soothe: slow breathing glow, no flicker ----------
uint32_t lastSootheMs = 0;
void showSoothe(float t, float env) {
  if (millis() - lastSootheMs < 20) return;   // 50 updates a second is plenty
  lastSootheMs = millis();
  // Breath: smooth rise over SOOTHE_IN_S, smooth fall over SOOTHE_OUT_S.
  float cyc = SOOTHE_IN_S + SOOTHE_OUT_S;
  float p = fmodf(t, cyc);
  float b = (p < SOOTHE_IN_S) ? 0.5f - 0.5f * cosf(PI * p / SOOTHE_IN_S)
                              : 0.5f + 0.5f * cosf(PI * (p - SOOTHE_IN_S) / SOOTHE_OUT_S);
  float level = 0.12f + 0.88f * b;            // never fully dark between breaths
  // Colour drifts slowly: amber -> peach -> rose -> back, about 3 min per loop.
  float h = 0.5f - 0.5f * cosf(2 * PI * t / 180.0f);
  CRGB amber(255, 120, 20), rose(255, 70, 60);
  CRGB c = amber.lerp8(rose, (uint8_t)(255 * h));
  // Ring 2 runs a touch behind ring 1 so the light seems to move gently.
  float p2 = fmodf(t + 0.6f, cyc);
  float b2 = (p2 < SOOTHE_IN_S) ? 0.5f - 0.5f * cosf(PI * p2 / SOOTHE_IN_S)
                                : 0.5f + 0.5f * cosf(PI * (p2 - SOOTHE_IN_S) / SOOTHE_OUT_S);
  float level2 = 0.12f + 0.88f * b2;
  CRGB c1 = c, c2 = c;
  c1.nscale8_video((uint8_t)(255 * constrain(level * env * 0.6f, 0.0f, 1.0f)));
  c2.nscale8_video((uint8_t)(255 * constrain(level2 * env * 0.6f, 0.0f, 1.0f)));
  fill_solid(leds, LEDS_PER_RING, c1);
  fill_solid(leds + LEDS_PER_RING, LEDS_PER_RING, c2);
  FastLED.setBrightness(BRIGHT_LEVELS[brightIdx]);
  FastLED.show();
}

// ---------- Encoder push switch ----------
// Plain globals (no struct) so Arduino's auto-generated prototypes and
// FastLED's own fl::Button class can't clash with it.
bool keyLast = true;
uint32_t keyChangedMs = 0;

bool keyPressed() {
  bool v = digitalRead(ENC_KEY);        // LOW = pressed (pull-up)
  uint32_t now = millis();
  if (v != keyLast && now - keyChangedMs > 40) {
    keyChangedMs = now;
    keyLast = v;
    return v == LOW;
  }
  return false;
}

// ---------- Setup / loop ----------
void setup() {
  Serial.begin(115200);
  pinMode(ENC_A, INPUT_PULLUP);
  pinMode(ENC_B, INPUT_PULLUP);
  pinMode(ENC_KEY, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(ENC_A), encISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(ENC_B), encISR, CHANGE);

  FastLED.addLeds<WS2812B, LED_PIN, GRB>(leds, NUM_LEDS);
  FastLED.setMaxPowerInVoltsAndMilliamps(5, MAX_MA);
  FastLED.clear(true);

  i2s.setPins(MIC_SCK, MIC_WS, -1, MIC_SD);
  micOk = i2s.begin(I2S_MODE_STD, 16000, I2S_DATA_BIT_WIDTH_32BIT,
                    I2S_SLOT_MODE_MONO, I2S_STD_SLOT_LEFT);
  if (micOk) {
    xTaskCreatePinnedToCore(audioTask, "audio", 4096, nullptr, 1, nullptr, 0);
  } else {
    Serial.println("Mic not found: live mode will use fixed brightness and colour.");
  }
}

void loop() {
  int turn = encoderDetents();
  if (turn != 0) {
    if (running) {
      brightIdx = constrain(brightIdx + turn, 0, NUM_BRIGHT - 1);
    } else {
      mode = ((mode + turn) % NUM_MODES + NUM_MODES) % NUM_MODES;
      idleDirty = true;
    }
  }
  if (keyPressed()) {
    if (!running) startSession();
    else if (!stopping) { stopping = true; stopStartMs = millis(); }
  }

  if (!running) {
    if (idleDirty) {
      showIdle();
      idleDirty = false;
    }
    return;
  }

  float t = (millis() - sessionStartMs) / 1000.0f;
  float len = sessionLengthS(mode);
  if (t >= len || (stopping && millis() - stopStartMs > STOP_FADE_S * 1000)) {
    endSession();
    return;
  }

  if (mode == SOOTHE) {          // no flicker in this session
    showSoothe(t, envelope(t, len));
    return;
  }

  // ---- Running: exact, regular flicker ----

  uint32_t now = micros();
  if (now - cycleStartUs >= periodUs) {
    cycleStartUs += periodUs;
    if (now - cycleStartUs >= periodUs) cycleStartUs = now;  // fell behind: resync
    periodUs = (uint32_t)(1e6f / sessionHz(mode, t));        // change only on cycle edges
  }
  bool on = (now - cycleStartUs) < (uint32_t)(periodUs * DUTY);
  if (on != ledOn) {
    ledOn = on;
    if (on) fill_solid(leds, NUM_LEDS, currentColor(envelope(t, len)));
    else    fill_solid(leds, NUM_LEDS, CRGB::Black);
    FastLED.setBrightness(BRIGHT_LEVELS[brightIdx]);
    FastLED.show();
  }
}
