#include <bluefruit.h>
#include <Adafruit_LittleFS.h>
#include <InternalFileSystem.h>
#include <PDM.h>
#include <LSM6DS3.h>
#include <Wire.h>
#include <math.h>

// ===== BLE Service & Characteristic =====
BLEService audioService("fff0");
BLECharacteristic audioChar("fff1", BLERead | BLENotify, 200);

// ===== PDM buffer =====
short sampleBuffer[256];
short pdmBuffer[256];

volatile int samplesRead = 0;
volatile bool dataReady = false;

// ===== BLE buffer =====
uint8_t bleBuffer[200];
int bleIndex = 0;

// ===== DC removal =====
float dc = 0;

// ===== ADPCM state =====
int16_t predictor = 0;
int stepIndex = 0;

// ===== IMU shake toggle state =====
LSM6DS3 myIMU(I2C_MODE, 0x6A);
bool redModeEnabled = false;
bool bleRadioEnabled = false;
bool wasAboveShakeThreshold = false;
int shakeCount = 0;
unsigned long firstShakeMs = 0;
unsigned long lastShakeMs = 0;

const float shakeDeltaThreshold = 0.65f;     // | |a| - 1g |
const unsigned long shakeDebounceMs = 150;   // ignore very close peaks
const unsigned long shakeWindowMs = 900;     // gesture must finish in this window
const unsigned long imuDebugIntervalMs = 20;
unsigned long lastImuDebugMs = 0;
const unsigned long blueBlinkIntervalMs = 220;
unsigned long lastBlueBlinkMs = 0;
bool blueBlinkOn = false;

#if defined(LEDR)
const int RED_LED_PIN = LEDR;
#elif defined(LED_RED)
const int RED_LED_PIN = LED_RED;
#else
const int RED_LED_PIN = LED_BUILTIN;
#endif

#if defined(LEDB)
const int BLUE_LED_PIN = LEDB;
#elif defined(LED_BLUE)
const int BLUE_LED_PIN = LED_BLUE;
#else
const int BLUE_LED_PIN = LED_BUILTIN;
#endif

const bool LED_ACTIVE_LOW = true;

// ===== ADPCM tables =====
const int stepTable[89] = {
  7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,
  34,37,41,45,50,55,60,66,73,80,88,97,107,118,
  130,143,157,173,190,209,230,253,279,307,337,
  371,408,449,494,544,598,658,724,796,876,963,
  1060,1166,1282,1411,1552,1707,1878,2066,2272,
  2499,2749,3024,3327,3660,4026,4428,4871,5358,
  5894,6484,7132,7845,8630,9493,10442,11487,
  12635,13899,15289,16818,18500,20350,22385,
  24623,27086,29794,32767
};

const int indexTable[16] = {
  -1,-1,-1,-1,2,4,6,8,
  -1,-1,-1,-1,2,4,6,8
};

// ===== ADPCM encode =====
uint8_t adpcm_encode(int16_t sample) {

  int step = stepTable[stepIndex];
  int diff = sample - predictor;
  int code = 0;

  if (diff < 0) {
    code = 8;
    diff = -diff;
  }

  int tempStep = step;

  if (diff >= tempStep) {
    code |= 4;
    diff -= tempStep;
  }
  tempStep >>= 1;

  if (diff >= tempStep) {
    code |= 2;
    diff -= tempStep;
  }
  tempStep >>= 1;

  if (diff >= tempStep) {
    code |= 1;
  }

  int delta = step >> 3;
  if (code & 4) delta += step;
  if (code & 2) delta += step >> 1;
  if (code & 1) delta += step >> 2;

  if (code & 8)
    predictor -= delta;
  else
    predictor += delta;

  if (predictor > 32767) predictor = 32767;
  if (predictor < -32768) predictor = -32768;

  stepIndex += indexTable[code];
  if (stepIndex < 0) stepIndex = 0;
  if (stepIndex > 88) stepIndex = 88;

  return code & 0x0F;
}

// ===== PDM ISR =====
void onPDMdata() {
  int bytesAvailable = PDM.available();
  PDM.read(sampleBuffer, bytesAvailable);
  memcpy(pdmBuffer, sampleBuffer, bytesAvailable);
  samplesRead = bytesAvailable / 2;
  dataReady = true;
}

// ===== BLE connection callback =====
void connect_callback(uint16_t conn_handle) {
  BLEConnection* connection = Bluefruit.Connection(conn_handle);
  char central_name[32] = { 0 };
  connection->getPeerName(central_name, sizeof(central_name));
  Serial.print("Connected to ");
  Serial.println(central_name);
}

// ===== BLE disconnect callback =====
void disconnect_callback(uint16_t conn_handle, uint8_t reason) {
  (void) conn_handle;
  (void) reason;
  Serial.println();
  Serial.print("Disconnected, reason = 0x");
  Serial.println(reason, HEX);
}

// ===== Start advertising =====
void startAdv(void) {
  static bool advConfigured = false;
  if (!advConfigured) {
    // Advertising packet
    Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
    Bluefruit.Advertising.addTxPower();

    // Include audio service 128-bit uuid
    Bluefruit.Advertising.addService(audioService);

    // Secondary Scan Response packet (optional)
    // Since there is no room for 'Name' in Advertising packet
    Bluefruit.ScanResponse.addName();
    advConfigured = true;
  }
  
  // Start Advertising
  Bluefruit.Advertising.restartOnDisconnect(true);
  Bluefruit.Advertising.setInterval(32, 244);    // in unit of 0.625 ms
  Bluefruit.Advertising.setFastTimeout(30);      // number of seconds in fast mode
  Bluefruit.Advertising.start(0);                // 0 = Don't stop advertising after n seconds  
}

void stopBleModel() {
  Bluefruit.Advertising.stop();
  bleIndex = 0;
  predictor = 0;
  stepIndex = 0;
}

void writeLed(int pin, bool on) {
  if (LED_ACTIVE_LOW) {
    digitalWrite(pin, on ? LOW : HIGH);
  } else {
    digitalWrite(pin, on ? HIGH : LOW);
  }
}

void resetGestureState() {
  shakeCount = 0;
  firstShakeMs = 0;
}

void setBleRadio(bool enable) {
  if (bleRadioEnabled == enable) {
    return;
  }

  bleRadioEnabled = enable;
  if (bleRadioEnabled) {
    startAdv();
    Serial.println("Double shake detected: BLE ON (blue blink until connected)");
  } else {
    stopBleModel();
    Serial.println("Double shake detected: BLE OFF");
  }
}

void updateIndicatorLeds() {
  bool connected = Bluefruit.connected();

  if (!redModeEnabled) {
    writeLed(RED_LED_PIN, false);
    writeLed(BLUE_LED_PIN, false);
    return;
  }

  writeLed(RED_LED_PIN, true);

  if (!bleRadioEnabled) {
    writeLed(BLUE_LED_PIN, false);
  } else if (connected) {
    writeLed(BLUE_LED_PIN, true);
  } else {
    unsigned long now = millis();
    if (now - lastBlueBlinkMs >= blueBlinkIntervalMs) {
      lastBlueBlinkMs = now;
      blueBlinkOn = !blueBlinkOn;
    }
    writeLed(BLUE_LED_PIN, blueBlinkOn);
  }
}

void handleTripleShake() {
  redModeEnabled = !redModeEnabled;

  if (redModeEnabled) {
    setBleRadio(false);
    Serial.println("Triple shake detected: RED ON, BLE OFF");
  } else {
    setBleRadio(false);
    Serial.println("Triple shake detected: RED OFF, BLE OFF");
  }
}

void handleDoubleShake() {
  if (!redModeEnabled) {
    Serial.println("Double shake ignored: RED is OFF");
    return;
  }
  setBleRadio(!bleRadioEnabled);
}

void updateShakeToggle() {
  float ax = myIMU.readFloatAccelX();
  float ay = myIMU.readFloatAccelY();
  float az = myIMU.readFloatAccelZ();

  float aMag = sqrtf(ax * ax + ay * ay + az * az);
  float aDelta = fabsf(aMag - 1.0f);
  bool above = aDelta >= shakeDeltaThreshold;
  unsigned long now = millis();

  if (now - lastImuDebugMs >= imuDebugIntervalMs) {
    lastImuDebugMs = now;
    Serial.print("IMU,");
    Serial.print(ax, 3);
    Serial.print(',');
    Serial.print(ay, 3);
    Serial.print(',');
    Serial.print(az, 3);
    Serial.print(',');
    Serial.print(aMag, 3);
    Serial.print(',');
    Serial.print(aDelta, 3);
    Serial.print(',');
    Serial.print((int)above);
    Serial.print(',');
    Serial.print(shakeCount);
    Serial.print(',');
    Serial.print((int)redModeEnabled);
    Serial.print(',');
    Serial.print((int)bleRadioEnabled);
    Serial.print(',');
    Serial.println((int)Bluefruit.connected());
  }

  if (above && !wasAboveShakeThreshold && (now - lastShakeMs >= shakeDebounceMs)) {
    if (shakeCount == 0) {
      shakeCount = 1;
      firstShakeMs = now;
    } else if (now - firstShakeMs <= shakeWindowMs) {
      shakeCount++;
    } else {
      shakeCount = 1;
      firstShakeMs = now;
    }

    lastShakeMs = now;

    if (shakeCount >= 3) {
      handleTripleShake();
      resetGestureState();
    }
  }

  if (shakeCount > 0 && (now - firstShakeMs > shakeWindowMs)) {
    if (shakeCount == 2) {
      handleDoubleShake();
    }
    resetGestureState();
  }

  wasAboveShakeThreshold = above;
}

// ===== Setup =====
void setup() {
  Serial.begin(115200);

#if CFG_DEBUG
  // Blocking wait for connection when debug mode is enabled via IDE
  while ( !Serial ) yield();
#endif
  
  Serial.println("Bluefruit52 XIAO Audio Example");
  Serial.println("------------------------------\n");
  Serial.println("IMU,ax,ay,az,aMag,aDelta,above,shakeCount,redOn,bleOn,connected");

  pinMode(RED_LED_PIN, OUTPUT);
  pinMode(BLUE_LED_PIN, OUTPUT);
  writeLed(RED_LED_PIN, false);
  writeLed(BLUE_LED_PIN, false);

  // Setup the BLE LED to be enabled on CONNECT
  Bluefruit.autoConnLed(false);

  // Config the peripheral connection with maximum bandwidth 
  // Note: All config***() function must be called before begin()
  Bluefruit.configPrphBandwidth(BANDWIDTH_MAX);

  Bluefruit.begin();
  Bluefruit.setTxPower(4);    // Check bluefruit.h for supported values
  Bluefruit.setName("XIAO-Audio");
  Bluefruit.Periph.setConnectCallback(connect_callback);
  Bluefruit.Periph.setDisconnectCallback(disconnect_callback);

  if (myIMU.begin() != 0) {
    Serial.println("IMU init failed");
  } else {
    Serial.println("IMU ready");
  }

  // Configure and Start Audio Service
  audioService.begin();
  
  audioChar.setProperties(CHR_PROPS_READ | CHR_PROPS_NOTIFY);
  audioChar.setPermission(SECMODE_OPEN, SECMODE_OPEN);
  audioChar.setMaxLen(200);
  audioChar.begin();

  // Start with all off. Triple shake enters red mode.
  stopBleModel();

  // ===== PDM initialization =====
  PDM.onReceive(onPDMdata);

  if (!PDM.begin(1, 16000)) {
    Serial.println("PDM failed!");
    while (1);
  }

  Serial.println("Ready - Initial state: all LEDs OFF, BLE OFF.");
  Serial.println("Gesture: Triple shake -> toggle RED mode.");
  Serial.println("Gesture: In RED mode, double shake -> toggle BLE.");
}

// ===== Main loop =====
void loop() {
  updateShakeToggle();
  updateIndicatorLeds();

  // Check if there's audio data ready and device is connected
  if (bleRadioEnabled && dataReady && Bluefruit.connected()) {
    dataReady = false;

    // ===== Downsample 16k → 8k =====
    for (int i = 0; i < samplesRead - 1; i += 2) {

      int16_t s = (pdmBuffer[i] + pdmBuffer[i+1]) / 2;

      // ===== DC removal =====
      dc = dc * 0.995f + s * 0.005f;
      float x = s - dc;

      // ===== Gain adjustment (configurable) =====
      x *= 10.0f;

      if (x > 32767) x = 32767;
      if (x < -32768) x = -32768;

      int16_t pcm16 = (int16_t)x;

      // ===== ADPCM encode =====
      uint8_t code = adpcm_encode(pcm16);

      // ===== Pack two 4-bit samples into one byte =====
      static uint8_t temp = 0;
      static bool high = false;

      if (!high) {
        temp = code;
        high = true;
      } else {
        bleBuffer[bleIndex++] = (code << 4) | temp;
        high = false;
      }

      // ===== Send via BLE when buffer is full =====
      if (bleIndex >= 200) {
        audioChar.notify(bleBuffer, 200);
        bleIndex = 0;
      }
    }
  }
}
