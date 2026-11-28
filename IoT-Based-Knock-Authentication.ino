#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ESP32Servo.h>

// =====================================================
// PIN CONFIGURATION
// =====================================================
#define PIEZO_PIN   34  // Piezo sensor on ADC1 pin
#define SERVO_PIN   16
#define BUZZER_PIN  25
#define GREEN_LED   26
#define RED_LED     27

// =====================================================
// WIFI & TELEGRAM CONFIGURATION
// =====================================================
const char* WIFI_SSID = "your wifi name";
const char* WIFI_PASSWORD = "your wifi password";

const char* BOT_TOKEN = "TELEGRAM BOT TOKEN";
const char* CHAT_ID   = "YOUR CHAT ID";

// =====================================================
// SERVO SETTINGS
// =====================================================
const int SERVO_LOCK_ANGLE   = 0;   // 0 degrees
const int SERVO_UNLOCK_ANGLE = 85;  // 85 degrees strictly

unsigned long servoOpenDuration = 0; // 0 = manual knock-to-lock

// =====================================================
// BUZZER SETTINGS
// =====================================================
bool buzzerEnabled = true;

// =====================================================
// SENSOR & TIMING SETTINGS
// =====================================================
// Lowered to 150 for better sensitivity to softer taps
const int KNOCK_THRESHOLD          = 150; 
const unsigned long KNOCK_DEBOUNCE = 160;

// Layer 1 Rhythm Engine
const int MAX_PATTERN_GROUPS            = 8;
int patternGroups[MAX_PATTERN_GROUPS]   = {1, 1, 2}; // Default: 1 - 1 - 2
int patternGroupCount                   = 3;
String layer1PatternStr                 = "1-1-2";

const unsigned long QUICK_TAP_MAX          = 500;   // Double-tap speed
const unsigned long GROUP_SETTLE_TIME      = 1000;  // Silence after full pattern before verifying
const unsigned long L1_INTER_GROUP_TIMEOUT = 3000;  // 3s pause allowed between digits
const unsigned long L1_TOTAL_TIMEOUT       = 12000; // 12s total window

// Layer 2 OTP Settings
const unsigned long DIGIT_WINDOW = 800;
const unsigned long OTP_TIMEOUT  = 45000;

const unsigned long LOCK_LISTEN_DELAY = 1200;

// =====================================================
// GLOBAL VARIABLES & STATE
// =====================================================
Servo doorServo;

volatile bool doorUnlocked   = false;
volatile bool layer2Active   = false;
volatile bool lockKnockArmed = false;

unsigned long unlockedAt = 0;

// Layer 1 Tracking
int enteredGroups[MAX_PATTERN_GROUPS];
int enteredGroupCount = 0;
int currentGroupTaps  = 0;
unsigned long lastTapTime = 0;
unsigned long l1StartTime = 0;

// Layer 2 OTP Tracking
String generatedOTP = "";
String enteredOTP   = "";
int otpTapCount     = 0;
unsigned long firstOTPTapTime = 0;
unsigned long otpStartTime    = 0;

unsigned long ledTurnOffTime   = 0;
long lastTelegramUpdateId      = 0;

// Forward declarations
void unlockDoor(String reason = "Authentication SUCCESSFUL");
void lockDoor(String reason = "New knock detected");
void accessDenied();
void resetLayer1();
void layer1Failed();
void startLayer2();
bool setLayer1Pattern(String p);
void handleTelegramCommand(String cmd);
void checkTelegramUpdates();

// =====================================================
// HARDWARE FEEDBACK HELPERS
// =====================================================
void updateLEDs() {
  if (ledTurnOffTime > 0 && millis() >= ledTurnOffTime) {
    if (!doorUnlocked) {
      digitalWrite(GREEN_LED, LOW);
    }
    digitalWrite(RED_LED, LOW);
    ledTurnOffTime = 0;
  }
}

void triggerBeep(int durationMs) {
  if (!buzzerEnabled) return;
  digitalWrite(BUZZER_PIN, HIGH);
  delay(durationMs);
  digitalWrite(BUZZER_PIN, LOW);
}

// =====================================================
// UPGRADED BURST-SAMPLING KNOCK DETECTION
// =====================================================
bool detectKnock() {
  updateLEDs();

  static unsigned long lastKnockTime = 0;
  unsigned long now = millis();

  if (now - lastKnockTime < KNOCK_DEBOUNCE) {
    return false;
  }

  // BURST SAMPLING: Sample pin over a 2.5ms window to catch fast voltage spikes
  int peakValue = 0;
  unsigned long burstStart = micros();
  while (micros() - burstStart < 2500) {
    int sample = analogRead(PIEZO_PIN);
    if (sample > peakValue) {
      peakValue = sample;
    }
  }

  // Check if peak vibration crossed the threshold
  if (peakValue >= KNOCK_THRESHOLD) {
    lastKnockTime = now;
    Serial.printf("Knock captured! Peak: %d (Threshold: %d)\n", peakValue, KNOCK_THRESHOLD);

    digitalWrite(GREEN_LED, HIGH);
    digitalWrite(RED_LED, HIGH);
    ledTurnOffTime = now + 120;

    return true;
  }

  return false;
}

// =====================================================
// TELEGRAM NOTIFICATION SENDER
// =====================================================
void sendTelegram(String message) {
  if (WiFi.status() != WL_CONNECTED) return;

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient https;
  String url = "https://api.telegram.org/bot" + String(BOT_TOKEN) + "/sendMessage?chat_id=" + String(CHAT_ID) + "&text=";

  String encoded = "";
  for (unsigned int i = 0; i < message.length(); i++) {
    char c = message.charAt(i);
    if (c == ' ')       encoded += "%20";
    else if (c == '\n') encoded += "%0A";
    else if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') encoded += c;
    else {
      char hex[4];
      snprintf(hex, sizeof(hex), "%%%02X", (unsigned char)c);
      encoded += hex;
    }
  }

  https.setTimeout(3500);
  if (https.begin(client, url + encoded)) {
    https.GET();
    https.end();
  }
}

// =====================================================
// OTP GENERATOR (Hardware RNG)
// =====================================================
String generateOTP() {
  String otp = "";
  for (int i = 0; i < 3; i++) {
    int digit = (esp_random() % 2) + 1; // Generates 1 or 2
    otp += String(digit);
  }
  return otp;
}

// =====================================================
// LOCK & UNLOCK ACTIONS
// =====================================================
void unlockDoor(String reason) {
  Serial.println("\n>>> DOOR UNLOCKED (85 deg) <<<");

  digitalWrite(GREEN_LED, HIGH);
  digitalWrite(RED_LED, LOW);
  triggerBeep(120);

  doorServo.write(SERVO_UNLOCK_ANGLE);

  doorUnlocked   = true;
  lockKnockArmed = false;
  unlockedAt     = millis();

  String msg = "DOOR UNLOCKED\n\n"
               "Status: UNLOCKED (85°)\n"
               "Trigger: " + reason + "\n\n";

  if (servoOpenDuration > 0) {
    msg += "Auto-lock timer: " + String(servoOpenDuration / 1000) + " seconds.";
  } else {
    msg += "Knock sensor again or send /close to lock.";
  }
  sendTelegram(msg);
}

void lockDoor(String reason) {
  Serial.println("\n>>> DOOR LOCKED (0 deg) <<<");

  doorServo.write(SERVO_LOCK_ANGLE);
  doorUnlocked   = false;
  lockKnockArmed = false;

  digitalWrite(GREEN_LED, LOW);
  digitalWrite(RED_LED, LOW);
  triggerBeep(250);

  sendTelegram(
    "DOOR LOCKED\n\n"
    "Status: LOCKED (0°)\n"
    "Reason: " + reason + "\n"
    "System: Ready for Layer 1"
  );
}

void accessDenied() {
  Serial.println(">>> ACCESS DENIED <<<");

  digitalWrite(RED_LED, HIGH);
  digitalWrite(GREEN_LED, LOW);
  triggerBeep(700);
  digitalWrite(RED_LED, LOW);

  sendTelegram("ACCESS DENIED\n\nLevel 2: FAILED\nDoor: LOCKED");
}

void resetLayer1() {
  enteredGroupCount = 0;
  currentGroupTaps  = 0;
  lastTapTime       = 0;
  l1StartTime       = 0;
}

void layer1Failed() {
  Serial.println(">>> LAYER 1 FAILED <<<");
  digitalWrite(RED_LED, HIGH);
  triggerBeep(300);
  digitalWrite(RED_LED, LOW);
  resetLayer1();
}

bool setLayer1Pattern(String p) {
  p.trim();
  if (p.length() == 0) return false;

  int tempGroups[MAX_PATTERN_GROUPS];
  int count = 0;
  int currentVal = 0;

  for (unsigned int i = 0; i < p.length(); i++) {
    char c = p.charAt(i);
    if (isdigit(c)) {
      currentVal = currentVal * 10 + (c - '0');
    } else if (c == '-' || c == ' ' || c == ',') {
      if (currentVal > 0) {
        if (count >= MAX_PATTERN_GROUPS) return false;
        tempGroups[count++] = currentVal;
        currentVal = 0;
      }
    } else {
      return false;
    }
  }
  if (currentVal > 0) {
    if (count >= MAX_PATTERN_GROUPS) return false;
    tempGroups[count++] = currentVal;
  }

  if (count == 0) return false;

  patternGroupCount = count;
  for (int i = 0; i < count; i++) {
    patternGroups[i] = tempGroups[i];
  }
  layer1PatternStr = p;
  resetLayer1();
  return true;
}

void startLayer2() {
  layer2Active = true;
  generatedOTP = generateOTP();
  enteredOTP   = "";
  otpTapCount  = 0;

  Serial.println("\n>>> LEVEL 1 VERIFIED <<<");
  Serial.printf("Temporary Knock OTP: %s\n", generatedOTP.c_str());

  triggerBeep(80);
  delay(80);
  triggerBeep(80);

  String message = "LEVEL 1 VERIFIED\n"
                   "Knock Pattern (" + layer1PatternStr + ") Accepted\n\n"
                   "TEMPORARY KNOCK OTP: " + generatedOTP + "\n\n"
                   "Guide:\n"
                   "1 tap = 1\n"
                   "2 quick taps = 2\n"
                   "Validity: 45 seconds";
  sendTelegram(message);

  otpStartTime = millis();
}

// =====================================================
// LAYER 1: PATTERN DETECTION
// =====================================================
void processLayer1() {
  if (l1StartTime > 0) {
    unsigned long now = millis();

    if (now - l1StartTime > L1_TOTAL_TIMEOUT) {
      layer1Failed();
      return;
    }

    unsigned long silence = now - lastTapTime;
    int totalGroupsSoFar = enteredGroupCount + (currentGroupTaps > 0 ? 1 : 0);

    if (totalGroupsSoFar >= patternGroupCount) {
      if (silence >= GROUP_SETTLE_TIME) {
        if (currentGroupTaps > 0 && enteredGroupCount < MAX_PATTERN_GROUPS) {
          enteredGroups[enteredGroupCount++] = currentGroupTaps;
          currentGroupTaps = 0;
        }

        bool match = (enteredGroupCount == patternGroupCount);
        for (int i = 0; i < patternGroupCount && match; i++) {
          if (enteredGroups[i] != patternGroups[i]) {
            match = false;
          }
        }

        if (match) {
          resetLayer1();
          startLayer2();
          return;
        } else {
          layer1Failed();
          return;
        }
      }
    } else if (silence >= L1_INTER_GROUP_TIMEOUT) {
      if (enteredGroupCount == 0 && currentGroupTaps == 1) {
        resetLayer1(); // Silent reset on accidental bump
      } else {
        layer1Failed();
      }
      return;
    }
  }

  if (!detectKnock()) return;

  unsigned long now = millis();

  if (l1StartTime == 0) {
    l1StartTime       = now;
    enteredGroupCount = 0;
    currentGroupTaps  = 1;
    lastTapTime       = now;
    return;
  }

  unsigned long interval = now - lastTapTime;
  lastTapTime = now;

  if (interval <= QUICK_TAP_MAX) {
    currentGroupTaps++;
  } else {
    if (enteredGroupCount < MAX_PATTERN_GROUPS) {
      enteredGroups[enteredGroupCount++] = currentGroupTaps;
    }
    currentGroupTaps = 1;
  }
}

// =====================================================
// LAYER 2: OTP DETECTION
// =====================================================
void processLayer2() {
  if (millis() - otpStartTime > OTP_TIMEOUT) {
    Serial.println(">>> OTP EXPIRED <<<");
    layer2Active = false;
    generatedOTP = "";
    enteredOTP   = "";
    otpTapCount  = 0;
    accessDenied();
    return;
  }

  if (otpTapCount == 1 && (millis() - firstOTPTapTime > DIGIT_WINDOW)) {
    enteredOTP += "1";
    otpTapCount = 0;
    Serial.printf("Recorded digit: 1 | OTP entered: %s\n", enteredOTP.c_str());

    if (enteredOTP == generatedOTP) {
      layer2Active = false;
      unlockDoor("Level 2 OTP Verified");
      return;
    } else if (enteredOTP.length() >= generatedOTP.length()) {
      layer2Active = false;
      accessDenied();
      return;
    }
  }

  if (!detectKnock()) return;

  unsigned long now = millis();

  if (otpTapCount == 0) {
    otpTapCount = 1;
    firstOTPTapTime = now;
  } else if (otpTapCount == 1) {
    if (now - firstOTPTapTime <= DIGIT_WINDOW) {
      enteredOTP += "2";
      otpTapCount = 0;
      Serial.printf("Recorded digit: 2 | OTP entered: %s\n", enteredOTP.c_str());

      if (enteredOTP == generatedOTP) {
        layer2Active = false;
        unlockDoor("Level 2 OTP Verified");
        return;
      } else if (enteredOTP.length() >= generatedOTP.length()) {
        layer2Active = false;
        accessDenied();
        return;
      }
    }
  }
}

// =====================================================
// TELEGRAM COMMAND PROCESSOR
// =====================================================
void handleTelegramCommand(String cmd) {
  cmd.trim();
  cmd.replace("\\/", "/");

  int atIdx = cmd.indexOf('@');
  if (atIdx != -1) {
    int spaceIdx = cmd.indexOf(' ');
    if (spaceIdx == -1) cmd = cmd.substring(0, atIdx);
    else cmd = cmd.substring(0, atIdx) + cmd.substring(spaceIdx);
  }

  Serial.println("[Telegram Command] Received: " + cmd);

  if (cmd.startsWith("/open") || cmd.startsWith("/unlock")) {
    int spaceIdx = cmd.indexOf(' ');
    if (spaceIdx != -1) {
      int secs = cmd.substring(spaceIdx + 1).toInt();
      if (secs > 0) {
        servoOpenDuration = (unsigned long)secs * 1000UL;
        unlockDoor("Telegram /open (" + String(secs) + "s)");
        return;
      }
    }
    unlockDoor("Telegram command");
  } else if (cmd.startsWith("/close") || cmd.startsWith("/lock")) {
    if (doorUnlocked) {
      lockDoor("Telegram command");
    } else {
      sendTelegram("Door is already LOCKED (0°).");
    }
  } else if (cmd.startsWith("/buzzeroff") || cmd.startsWith("/mute") || cmd == "/buzzer off") {
    buzzerEnabled = false;
    digitalWrite(BUZZER_PIN, LOW);
    sendTelegram("Buzzer has been TURNED OFF (Silent Mode).");
  } else if (cmd.startsWith("/buzzeron") || cmd.startsWith("/unmute") || cmd == "/buzzer on") {
    buzzerEnabled = true;
    triggerBeep(120);
    sendTelegram("Buzzer has been TURNED ON.");
  } else if (cmd.startsWith("/setpattern") || cmd.startsWith("/pattern")) {
    int spaceIdx = cmd.indexOf(' ');
    if (spaceIdx != -1) {
      String newPattern = cmd.substring(spaceIdx + 1);
      newPattern.trim();
      if (setLayer1Pattern(newPattern)) {
        sendTelegram("Layer 1 knock pattern updated to: " + layer1PatternStr);
      } else {
        sendTelegram("Invalid pattern! Example: /setpattern 1-1-2");
      }
    }
  } else if (cmd.startsWith("/setopentime") || cmd.startsWith("/opentime")) {
    int spaceIdx = cmd.indexOf(' ');
    if (spaceIdx != -1) {
      int secs = cmd.substring(spaceIdx + 1).toInt();
      servoOpenDuration = (unsigned long)secs * 1000UL;
      if (secs == 0) {
        sendTelegram("Auto-lock DISABLED. Manual knock to lock.");
      } else {
        sendTelegram("Servo open timing set to: " + String(secs) + " seconds.");
      }
    }
  } else if (cmd.startsWith("/status")) {
    String statusMsg = "ESP32 DOOR STATUS:\n\n";
    statusMsg += "State: " + String(doorUnlocked ? "UNLOCKED (85°)" : "LOCKED (0°)") + "\n";
    statusMsg += "Buzzer: " + String(buzzerEnabled ? "ON" : "OFF (Silent)") + "\n";
    statusMsg += "Layer 1 Pattern: " + layer1PatternStr + "\n";
    statusMsg += "Open Timing: " + (servoOpenDuration > 0 ? String(servoOpenDuration / 1000) + "s" : "Manual Knock") + "\n";
    statusMsg += "WiFi RSSI: " + String(WiFi.RSSI()) + " dBm";
    sendTelegram(statusMsg);
  } else if (cmd.startsWith("/help") || cmd.startsWith("/start")) {
    String helpMsg = "TELEGRAM CONTROLS:\n\n"
                     "/open [sec] - Unlock door (85°)\n"
                     "/close - Lock door (0°)\n"
                     "/buzzer off - Silence buzzer\n"
                     "/buzzer on - Enable buzzer\n"
                     "/setpattern <p> - Set knock (e.g. 1-1-2)\n"
                     "/setopentime <sec> - Auto-lock time (0=manual)\n"
                     "/status - Check state\n"
                     "/help - Commands";
    sendTelegram(helpMsg);
  }
}

// =====================================================
// TELEGRAM POLLING FUNCTION
// =====================================================
void checkTelegramUpdates() {
  if (WiFi.status() != WL_CONNECTED) return;

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient https;
  String url = "https://api.telegram.org/bot" + String(BOT_TOKEN) +
               "/getUpdates?offset=" + String(lastTelegramUpdateId) +
               "&limit=5&timeout=0";

  https.setTimeout(2500);
  if (https.begin(client, url)) {
    int httpCode = https.GET();
    if (httpCode == 200) {
      String payload = https.getString();

      int updateIdx = 0;
      while ((updateIdx = payload.indexOf("\"update_id\":", updateIdx)) != -1) {
        int idStart = updateIdx + 12;
        int idEnd = payload.indexOf(",", idStart);
        if (idEnd == -1) idEnd = payload.indexOf("}", idStart);

        if (idEnd != -1) {
          long uid = payload.substring(idStart, idEnd).toInt();
          if (uid >= lastTelegramUpdateId) {
            lastTelegramUpdateId = uid + 1;
          }
        }

        int msgIdx = payload.indexOf("\"message\":", updateIdx);
        int nextUpdate = payload.indexOf("\"update_id\":", idStart);

        if (msgIdx != -1 && (nextUpdate == -1 || msgIdx < nextUpdate)) {
          int chatIdx = payload.indexOf("\"chat\":", msgIdx);
          int chatIdIdx = payload.indexOf("\"id\":", chatIdx);
          int chatIdEnd = payload.indexOf(",", chatIdIdx);
          String senderChatId = payload.substring(chatIdIdx + 5, chatIdEnd);
          senderChatId.trim();

          if (senderChatId == CHAT_ID) {
            int textIdx = payload.indexOf("\"text\":\"", msgIdx);
            if (textIdx != -1 && (nextUpdate == -1 || textIdx < nextUpdate)) {
              int textStart = textIdx + 8;
              int textEnd = payload.indexOf("\"", textStart);
              if (textEnd != -1) {
                String cmd = payload.substring(textStart, textEnd);
                handleTelegramCommand(cmd);
              }
            }
          }
        }

        if (nextUpdate == -1) break;
        updateIdx = nextUpdate;
      }
    }
    https.end();
  }
}

// =====================================================
// CORE 0 FREERTOS BACKGROUND TASK FOR TELEGRAM
// =====================================================
void telegramBackgroundTask(void* pvParameters) {
  for (;;) {
    // Only check if not in active knock capture to keep WiFi traffic minimal
    if (!layer2Active && currentGroupTaps == 0) {
      checkTelegramUpdates();
    }
    // Polls every 2 seconds without freezing Core 1 knock detection
    vTaskDelay(pdMS_TO_TICKS(2000));
  }
}

// =====================================================
// SETUP
// =====================================================
void setup() {
  Serial.begin(115200);
  delay(400);

  pinMode(PIEZO_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(GREEN_LED, OUTPUT);
  pinMode(RED_LED, OUTPUT);

  digitalWrite(BUZZER_PIN, LOW);
  digitalWrite(GREEN_LED, LOW);
  digitalWrite(RED_LED, LOW);

  doorServo.setPeriodHertz(50);
  doorServo.attach(SERVO_PIN, 500, 2400);
  doorServo.write(SERVO_LOCK_ANGLE); // 0 degrees

  Serial.println("\nConnecting to WiFi...");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 20) {
    delay(400);
    Serial.print(".");
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi Connected! IP: " + WiFi.localIP().toString());
    sendTelegram(
      "ESP32 LOCK ONLINE\n\n"
      "Dual-Core Background Polling Active.\n"
      "Servo: 85° strictly\n"
      "Pattern: " + layer1PatternStr + "\n"
      "Send /help for commands."
    );

    // Launch Telegram Poller on ESP32 Core 0 (background core)
    xTaskCreatePinnedToCore(
      telegramBackgroundTask,
      "TelegramTask",
      8192,   // Stack size for HTTPS TLS
      NULL,
      1,      // Priority
      NULL,
      0       // Pin strictly to Core 0
    );
  } else {
    Serial.println("\n[WARN] Operating in offline mode.");
  }
}

// =====================================================
// MAIN LOOP (Runs exclusively on Core 1)
// =====================================================
void loop() {
  // ---------------------------------------------------
  // 1. UNLOCKED STATE
  // ---------------------------------------------------
  if (doorUnlocked) {
    if (servoOpenDuration > 0 && (millis() - unlockedAt >= servoOpenDuration)) {
      lockDoor("Auto-relock timer expired");
      return;
    }

    if (!lockKnockArmed) {
      if (millis() - unlockedAt >= LOCK_LISTEN_DELAY && analogRead(PIEZO_PIN) < KNOCK_THRESHOLD) {
        lockKnockArmed = true;
        Serial.println("System armed: Knock sensor to lock.");
      }
      return;
    }

    if (detectKnock()) {
      lockDoor("Manual knock detected");
    }
    return;
  }

  // ---------------------------------------------------
  // 2. LAYER 2 ACTIVE (OTP input)
  // ---------------------------------------------------
  if (layer2Active) {
    processLayer2();
    return;
  }

  // ---------------------------------------------------
  // 3. LAYER 1 ACTIVE (Pattern recognition)
  // ---------------------------------------------------
  processLayer1();
}