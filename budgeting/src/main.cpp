#include <WiFi.h>
#include <WebServer.h>
#include <WiFiManager.h>
#include <SPIFFS.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>
#include <time.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>

WebServer server(80);

// Telegram Bot Configuration
const String TELEGRAM_BOT_TOKEN = "8573545521:AAGWvJ770kc9EbMLiRbKdtvl3ZCH4L1TFDU";
const String TELEGRAM_GROUP_ID = "-1003479140925";

// Array of authorized individual chat IDs
const String AUTHORIZED_CHAT_IDS[] = {
  "5438396641",  // First user
  "7655462426"   // Second user
};
const int AUTHORIZED_CHAT_COUNT = 2;

bool telegramEnabled = false;
bool hasInternet = false;

// Initialize Telegram Bot
WiFiClientSecure client;
UniversalTelegramBot bot(TELEGRAM_BOT_TOKEN, client);

// Telegram handling
unsigned long lastTelegramUpdate = 0;
const unsigned long TELEGRAM_UPDATE_INTERVAL = 1000;

// Pin definitions
const int RELAY_PUMP_1 = 2;
const int RELAY_PUMP_2 = 4;
const int SOIL_MOISTURE_PIN = 34;

// System state
int soilMoistureValue = 0;
bool pump1Status = false;
bool pump2Status = false;
bool autoMode = true;

// Settings
int lowThreshold = 30;
int highThreshold = 70;
int defaultDuration = 1;
String defaultDurationUnit = "minutes";

// Watering history
struct WateringEvent {
  unsigned long timestamp;
  String type;
  int duration;
  String durationUnit;
  int moistureBefore;
  int moistureAfter;
};

const int MAX_HISTORY = 50;
WateringEvent history[MAX_HISTORY];
int historyIndex = 0;

// Schedule structure
struct Schedule {
  int id;
  String time;
  bool active;
  int duration;
  String durationUnit;
  String type;
  String days;
  unsigned long lastExecuted;
};

const int MAX_SCHEDULES = 10;
Schedule schedules[MAX_SCHEDULES];
int scheduleCount = 0;
int nextScheduleId = 1;

// NTP Configuration for Philippine Time
const char* ntpServer = "pool.ntp.org";
const long gmtOffset_sec = 8 * 3600;
const int daylightOffset_sec = 0;

// Fallback time (used if NTP fails)
const int fallbackHour = 8;
const int fallbackMinute = 10;
const int fallbackSecond = 0;

// Time tracking variables
struct tm timeinfo;
unsigned long lastTimeUpdate = 0;
const unsigned long TIME_UPDATE_INTERVAL = 300000;

// Watering tracking
unsigned long wateringStartTime = 0;
unsigned long wateringDuration = 0;
String currentWateringType = "";
bool isWateringActive = false;

// Forward declarations
int readSoilMoisture();
void addHistoryEvent(String type, int duration, String durationUnit, int moistureBefore);
void checkScheduledWatering();
bool isDayActive(String days);
bool isTimeToWater(const Schedule& schedule);
void executeWatering(const Schedule& schedule);
void updateRealTime();
void stopAllWatering();
String getCurrentTimeString();
String getCurrentDayString();
int getCurrentHour();
int getCurrentMinute();
void handleFile(String path);
unsigned long getDurationInMillis(int duration, String unit);
String formatDuration(int duration, String unit);
void checkWateringCompletion();
unsigned long getCurrentEpochTime();
void setFallbackTime(int hour, int minute, int second);
void advanceFallbackTime();

// Telegram Bot Functions
void sendTelegramMessage(String chatId, String message);
void handleTelegramMessages();
void sendSystemInfo(String chatId);
void sendHelp(String chatId);
bool isAuthorizedUser(String chatId);
void sendToAllAuthorized(String message);

// Internet checking functions
bool checkInternet();
void checkInternetConnection();

// Duration conversion helper functions
unsigned long getDurationInMillis(int duration, String unit) {
  if (unit == "seconds") {
    return duration * 1000UL;
  } else { // minutes (default)
    return duration * 60000UL;
  }
}

String formatDuration(int duration, String unit) {
  if (unit == "seconds") {
    return String(duration) + " seconds";
  } else {
    return String(duration) + " minutes";
  }
}

// Get current time as epoch timestamp
unsigned long getCurrentEpochTime() {
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo, 100)) { // 100ms timeout
    // Fallback to approximate time since boot + hardcoded base
    return 1704067200 + (millis() / 1000); // Dec 1, 2023 + seconds since boot
  }
  return mktime(&timeinfo);
}

// Check if user is authorized - allow multiple individual chats and group
bool isAuthorizedUser(String chatId) {
  Serial.println("Checking authorization for chat ID: " + chatId);
  
  // Check individual authorized chats
  for (int i = 0; i < AUTHORIZED_CHAT_COUNT; i++) {
    if (chatId == AUTHORIZED_CHAT_IDS[i]) {
      Serial.println("Authorization result: ALLOWED (Individual)");
      return true;
    }
  }
  
  // Check group chat
  if (chatId == TELEGRAM_GROUP_ID && TELEGRAM_GROUP_ID != "") {
    Serial.println("Authorization result: ALLOWED (Group)");
    return true;
  }
  
  Serial.println("Authorization result: DENIED");
  return false;
}

// Send message to all authorized users
void sendToAllAuthorized(String message) {
  // Send to all individual authorized users
  for (int i = 0; i < AUTHORIZED_CHAT_COUNT; i++) {
    sendTelegramMessage(AUTHORIZED_CHAT_IDS[i], message);
  }
  
  // Send to group if configured
  if (TELEGRAM_GROUP_ID != "") {
    sendTelegramMessage(TELEGRAM_GROUP_ID, message);
  }
}

// Sensor reading
int readSoilMoisture() {
  return analogRead(SOIL_MOISTURE_PIN);
}

// Helper function to add history events
void addHistoryEvent(String type, int duration, String durationUnit, int moistureBefore) {
  WateringEvent event;
  event.timestamp = getCurrentEpochTime(); // Use proper epoch time
  event.type = type;
  event.duration = duration;
  event.durationUnit = durationUnit;
  event.moistureBefore = moistureBefore;
  event.moistureAfter = soilMoistureValue;
  
  history[historyIndex] = event;
  historyIndex = (historyIndex + 1) % MAX_HISTORY;
}

// Stop all watering - ENHANCED VERSION
void stopAllWatering() {
  if (pump1Status || pump2Status) {
    Serial.println("🛑 Stopping all watering activities");

    // Turn off relays with safety delays
    digitalWrite(RELAY_PUMP_1, HIGH);
    digitalWrite(RELAY_PUMP_2, HIGH);
    delay(10);
    digitalWrite(RELAY_PUMP_1, HIGH); // Double-write for reliability
    digitalWrite(RELAY_PUMP_2, HIGH);

    pump1Status = false;
    pump2Status = false;
    isWateringActive = false;
    wateringStartTime = 0;
    wateringDuration = 0;
    currentWateringType = "";

    Serial.println("✅ All pumps stopped successfully");
  }
}

// Safe relay initialization
void initializeRelaysSafely() {
  // Set pins to INPUT mode first (high impedance)
  pinMode(RELAY_PUMP_1, INPUT);
  pinMode(RELAY_PUMP_2, INPUT);
  delay(10);
  
  // Now set to OUTPUT and immediately set to OFF state
  pinMode(RELAY_PUMP_1, OUTPUT);
  pinMode(RELAY_PUMP_2, OUTPUT);
  
  // Ensure OFF state
  digitalWrite(RELAY_PUMP_1, HIGH);
  digitalWrite(RELAY_PUMP_2, HIGH);
  
  // Small stabilization delay
  delay(50);
  
  // Double-check the state
  digitalWrite(RELAY_PUMP_1, HIGH);
  digitalWrite(RELAY_PUMP_2, HIGH);
  
  Serial.println("Relays safely initialized in OFF state");
}

// Initialize and update real time from NTP
void initializeTime() {
  configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
  
  Serial.println("Waiting for NTP time sync...");
  int retryCount = 0;
  while (!getLocalTime(&timeinfo) && retryCount < 15) { // 15 seconds total
    Serial.print(".");
    delay(1000);
    retryCount++;
  }
  
  if (retryCount >= 15) {
    Serial.println("Failed to get NTP time - Using hardcoded fallback time: 08:10:00");
    
    // Set hardcoded fallback time (8:10 AM)
    setFallbackTime(fallbackHour, fallbackMinute, fallbackSecond);
    
    // Send Telegram alert if available
    if (telegramEnabled && hasInternet) {
      sendToAllAuthorized("⚠️ NTP Sync Failed - Using Fallback Time: 08:10:00");
    }
  } else {
    Serial.println("NTP time synchronized!");
    Serial.print("Current PH Time: ");
    Serial.println(getCurrentTimeString());
  }
  
  lastTimeUpdate = millis();
}

// Schedule-based watering logic (reworked to reduce log spam and show periodic status)
void checkScheduledWatering() {
  static unsigned long lastStatusMessage = 0;
  const unsigned long STATUS_INTERVAL = 30000; // 30 seconds
  
  if (!autoMode) {
    if (millis() - lastStatusMessage >= STATUS_INTERVAL) {
      Serial.println("Auto mode is disabled");
      lastStatusMessage = millis();
    }
    return;
  }
  
  // Show status every 30 seconds
  if (millis() - lastStatusMessage >= STATUS_INTERVAL) {
    Serial.println("Auto mode active - " + String(scheduleCount) + " schedules configured");
    lastStatusMessage = millis();
  }
  
  // Always check for execution (shows immediately when triggered)
  for (int i = 0; i < scheduleCount; i++) {
    if (schedules[i].active && isTimeToWater(schedules[i])) {
      Serial.println("🎯 EXECUTING SCHEDULE: " + schedules[i].time + " - " + schedules[i].type);
      executeWatering(schedules[i]);
      schedules[i].lastExecuted = millis();
    }
  }
}

// Improved time comparison function (reduced debug spam)
bool isTimeToWater(const Schedule& schedule) {
  static unsigned long lastTimeCheckDebug = 0;
  const unsigned long TIME_CHECK_DEBUG_INTERVAL = 60000; // 1 minute
  
  int colonIndex = schedule.time.indexOf(':');
  if (colonIndex == -1) return false;
  
  int scheduleHour = schedule.time.substring(0, colonIndex).toInt();
  int scheduleMinute = schedule.time.substring(colonIndex + 1).toInt();
  
  int currentHour = getCurrentHour();
  int currentMinute = getCurrentMinute();
  
  // Only show time check debug occasionally
  if (millis() - lastTimeCheckDebug >= TIME_CHECK_DEBUG_INTERVAL) {
    Serial.println("Time Check - Schedule: " + schedule.time + 
                  " Current: " + String(currentHour) + ":" + String(currentMinute) +
                  " Day: " + getCurrentDayString() +
                  " Active Days: " + schedule.days);
    lastTimeCheckDebug = millis();
  }
  
  bool timeMatches = (currentHour == scheduleHour && currentMinute == scheduleMinute);
  bool dayMatches = isDayActive(schedule.days);
  
  // Check if we executed this schedule recently (within last 2 minutes)
  bool recentlyExecuted = (millis() - schedule.lastExecuted < 120000); // 2 minutes
  
  return timeMatches && dayMatches && !recentlyExecuted;
}

// Improved day checking function
bool isDayActive(String days) {
  String currentDay = getCurrentDayString();
  currentDay.toLowerCase();
  
  // Convert days string to lowercase for case-insensitive comparison
  String daysLower = days;
  daysLower.toLowerCase();
  
  // Split days string and check each day
  int startIndex = 0;
  int commaIndex;
  do {
    commaIndex = daysLower.indexOf(',', startIndex);
    String day;
    if (commaIndex == -1) {
      day = daysLower.substring(startIndex);
    } else {
      day = daysLower.substring(startIndex, commaIndex);
    }
    day.trim();
    
    if (day == currentDay) {
      return true;
    }
    
    startIndex = commaIndex + 1;
  } while (commaIndex != -1);
  
  return false;
}

// Enhanced time update function
void updateRealTime() {
  static unsigned long lastTimeMillis = 0;
  unsigned long currentMillis = millis();
  
  // Update time every second (for fallback mode progression)
  if (currentMillis - lastTimeMillis >= 1000) {
    if (!getLocalTime(&timeinfo, 100)) { // 100ms timeout for NTP check
      // In fallback mode - advance time manually
      advanceFallbackTime();
    }
    lastTimeMillis = currentMillis;
  }
  
  // Try to sync with NTP every 5 minutes (only if internet available)
  if (currentMillis - lastTimeUpdate >= TIME_UPDATE_INTERVAL && hasInternet) {
    if (!getLocalTime(&timeinfo)) {
      Serial.println("NTP sync failed - continuing with internal clock");
    } else {
      Serial.println("NTP time synchronized: " + getCurrentTimeString());
    }
    lastTimeUpdate = currentMillis;
  }
}

// Get current time as string (HH:MM)
String getCurrentTimeString() {
  char timeString[9];
  if (!getLocalTime(&timeinfo, 100)) {
    // Fallback mode - show time with indicator
    snprintf(timeString, sizeof(timeString), "%02d:%02d:%02d*", 
             timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
  } else {
    // NTP time
    strftime(timeString, sizeof(timeString), "%H:%M:%S", &timeinfo);
  }
  return String(timeString);
}

// Get current day as string (Mon, Tue, etc.)
String getCurrentDayString() {
  char dayString[4];
  if (!getLocalTime(&timeinfo, 100)) {
    // Fallback mode - use internal day tracking
    const char* days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    return String(days[timeinfo.tm_wday % 7]);
  } else {
    // NTP time
    strftime(dayString, sizeof(dayString), "%a", &timeinfo);
    return String(dayString);
  }
}

// Get current hour
int getCurrentHour() {
  updateRealTime();
  return timeinfo.tm_hour;
}

// Get current minute
int getCurrentMinute() {
  updateRealTime();
  return timeinfo.tm_min;
}

// Execute watering based on schedule
void executeWatering(const Schedule& schedule) {
  // First ensure all pumps are stopped
  stopAllWatering();
  delay(100); // Safety delay
  
  String liquidType = schedule.type;
  liquidType.toLowerCase();
  
  int duration = schedule.duration;
  String durationUnit = schedule.durationUnit;
  
  Serial.println("=== EXECUTING SCHEDULE ===");
  Serial.println("Type: " + liquidType);
  Serial.println("Duration: " + String(duration) + " " + durationUnit);
  Serial.println("Time: " + getCurrentTimeString());
  Serial.println("Day: " + getCurrentDayString());
  
  // Send Telegram notification to all authorized users
  if (telegramEnabled && hasInternet) {
    String message = "🚀 SCHEDULED " + String(liquidType) + "ing STARTED\n";
    message += "⏰ Duration: " + formatDuration(duration, durationUnit) + "\n";
    message += "💧 Moisture Before: " + String(soilMoistureValue) + "\n";
    message += "🕒 Time: " + getCurrentTimeString() + "\n";
    message += "📅 Day: " + getCurrentDayString();
    
    sendToAllAuthorized(message);
  }
  
  unsigned long durationMillis = getDurationInMillis(duration, durationUnit);
  
  if (liquidType == "water" && !pump1Status) {
    Serial.println("Activating WATER pump");
    
    // Safety delay before activation
    delay(50);
    digitalWrite(RELAY_PUMP_1, LOW);
    delay(10);
    digitalWrite(RELAY_PUMP_1, LOW); // Double-write for reliability
    
    addHistoryEvent("scheduled_water", duration, durationUnit, soilMoistureValue);
    pump1Status = true;
    wateringStartTime = millis();
    wateringDuration = durationMillis;
    currentWateringType = "water";
    isWateringActive = true;
    
  } else if (liquidType == "fertilizer" && !pump2Status) {
    Serial.println("Activating FERTILIZER pump");
    
    // Safety delay before activation
    delay(50);
    digitalWrite(RELAY_PUMP_2, LOW);
    delay(10);
    digitalWrite(RELAY_PUMP_2, LOW); // Double-write for reliability
    
    addHistoryEvent("scheduled_fertilizer", duration, durationUnit, soilMoistureValue);
    pump2Status = true;
    wateringStartTime = millis();
    wateringDuration = durationMillis;
    currentWateringType = "fertilizer";
    isWateringActive = true;
  } else {
    Serial.println("Pump already active or invalid type");
  }
}

// Stop watering after duration (non-blocking) - IMPROVED VERSION
void checkWateringCompletion() {
  if (isWateringActive && wateringStartTime > 0) {
    unsigned long currentMillis = millis();
    unsigned long elapsedTime = currentMillis - wateringStartTime;

    // Debug logging (you can remove this after testing)
    static unsigned long lastDebugLog = 0;
    if (currentMillis - lastDebugLog > 1000) {
      Serial.println("💦 Watering active - Elapsed: " + String(elapsedTime/1000) + "s / " + String(wateringDuration/1000) + "s");
      lastDebugLog = currentMillis;
    }

    if (elapsedTime >= wateringDuration) {
      Serial.println("✅ Watering COMPLETED after " + String(elapsedTime/1000) + " seconds");

      if (telegramEnabled && hasInternet) {
        String message = "✅ " + currentWateringType + "ing COMPLETED\n";
        message += "⏰ Duration: " + String(elapsedTime/1000) + " seconds\n";
        message += "💧 Moisture After: " + String(readSoilMoisture()) + "\n";
        message += "🕒 Completed at: " + getCurrentTimeString();

        sendToAllAuthorized(message);
      }

      stopAllWatering();
      soilMoistureValue = readSoilMoisture();
    }
  }
}

// Telegram: Send message using UniversalTelegramBot
void sendTelegramMessage(String chatId, String message) {
  if (TELEGRAM_BOT_TOKEN == "YOUR_BOT_TOKEN_HERE" || chatId == "" || !hasInternet) {
    return;
  }
  
  bot.sendMessage(chatId, message, "");
}

// Telegram: Send system information
void sendSystemInfo(String chatId) {
  String message = "🤖 Smart Watering System Status\n\n";
  message += "💧 Soil Moisture: " + String(soilMoistureValue) + "\n";
  message += "📊 Moisture %: " + String(map(soilMoistureValue, 0, 4095, 100, 0)) + "\n";
  message += "🚰 Pump 1 (Water): " + String(pump1Status ? "ON" : "OFF") + "\n";
  message += "🧪 Pump 2 (Fertilizer): " + String(pump2Status ? "ON" : "OFF") + "\n";
  message += "🤖 Auto Mode: " + String(autoMode ? "ON" : "OFF") + "\n";
  message += "🕒 Current Time: " + getCurrentTimeString() + "\n";
  message += "📅 Current Day: " + getCurrentDayString() + "\n";
  message += "🌐 IP: " + WiFi.localIP().toString() + "\n";
  message += "📡 Internet: " + String(hasInternet ? "Connected" : "Disconnected") + "\n";
  
  if (isWateringActive) {
    unsigned long elapsed = millis() - wateringStartTime;
    unsigned long remaining = (wateringDuration > elapsed) ? (wateringDuration - elapsed) / 1000 : 0;
    message += "💦 Currently " + currentWateringType + "ing\n";
    message += "⏰ Remaining: " + String(remaining) + " seconds";
  }
  
  sendTelegramMessage(chatId, message);
}

// Telegram: Send help message
void sendHelp(String chatId) {
  String message = "🤖 Smart Watering System Bot\n\n";
  message += "Available commands:\n";
  message += "/start or /help - Show this help message\n";
  message += "/status - Show system status\n";
  message += "/ip - Get webserver IP address\n";
  message += "/water [duration] - Start manual watering (e.g., /water 30s or /water 5m)\n";
  message += "/fertilize [duration] - Start manual fertilizing\n";
  message += "/stop - Stop all watering\n\n";
  message += "Examples:\n";
  message += "/water 30s - Water for 30 seconds\n";
  message += "/water 5m - Water for 5 minutes\n";
  message += "/water - Water with default duration\n\n";
  message += "🌐 Web Interface: http://" + WiFi.localIP().toString();
  
  sendTelegramMessage(chatId, message);
}

// Telegram: Handle incoming messages
void handleTelegramMessages() {
  // Skip handling if Telegram disabled or no internet
  if (!hasInternet || !telegramEnabled) {
    return;
  }

  int numNewMessages = bot.getUpdates(bot.last_message_received + 1);

  while (numNewMessages) {
    for (int i = 0; i < numNewMessages; i++) {
      String chatId = String(bot.messages[i].chat_id);
      String text = bot.messages[i].text;
      String fromName = bot.messages[i].from_name;
      
      if (isAuthorizedUser(chatId)) {
        text.toLowerCase();
        
        if (text == "/start" || text == "/help") {
          sendHelp(chatId);
        } else if (text == "/status") {
          sendSystemInfo(chatId);
        } else if (text == "/ip") {
          sendTelegramMessage(chatId, "🌐 WebServer IP Address: " + WiFi.localIP().toString());
        } else if (text.startsWith("/water")) {
          // Parse duration and unit from command
          int duration = defaultDuration;
          String unit = defaultDurationUnit;
          
          if (text.length() > 6) {
            String durationStr = text.substring(6);
            durationStr.trim();
            
            if (durationStr.endsWith("s")) {
              unit = "seconds";
              duration = durationStr.substring(0, durationStr.length()-1).toInt();
            } else if (durationStr.endsWith("m")) {
              unit = "minutes";
              duration = durationStr.substring(0, durationStr.length()-1).toInt();
            } else {
              duration = durationStr.toInt();
            }
          }
          
          String message = "💧 Manual watering triggered by " + fromName + "\n";
          message += "⏰ Duration: " + formatDuration(duration, unit) + "\n";
          message += "🕒 Time: " + getCurrentTimeString();
          sendToAllAuthorized(message);
          
          unsigned long durationMillis = getDurationInMillis(duration, unit);
          
          addHistoryEvent("telegram_water", duration, unit, soilMoistureValue);
          digitalWrite(RELAY_PUMP_1, LOW);
          pump1Status = true;
          wateringStartTime = millis();
          wateringDuration = durationMillis;
          currentWateringType = "water";
          isWateringActive = true;
          
        } else if (text.startsWith("/fertilize")) {
          // Parse duration and unit from command
          int duration = defaultDuration;
          String unit = defaultDurationUnit;
          
          if (text.length() > 10) {
            String durationStr = text.substring(10);
            durationStr.trim();
            
            if (durationStr.endsWith("s")) {
              unit = "seconds";
              duration = durationStr.substring(0, durationStr.length()-1).toInt();
            } else if (durationStr.endsWith("m")) {
              unit = "minutes";
              duration = durationStr.substring(0, durationStr.length()-1).toInt();
            } else {
              duration = durationStr.toInt();
            }
          }
          
          String message = "🧪 Manual fertilizing triggered by " + fromName + "\n";
          message += "⏰ Duration: " + formatDuration(duration, unit) + "\n";
          message += "🕒 Time: " + getCurrentTimeString();
          sendToAllAuthorized(message);
          
          unsigned long durationMillis = getDurationInMillis(duration, unit);
          
          addHistoryEvent("telegram_fertilizer", duration, unit, soilMoistureValue);
          digitalWrite(RELAY_PUMP_2, LOW);
          pump2Status = true;
          wateringStartTime = millis();
          wateringDuration = durationMillis;
          currentWateringType = "fertilizer";
          isWateringActive = true;
        } else if (text == "/stop") {
          stopAllWatering();
          sendToAllAuthorized("🛑 All watering stopped by " + fromName);
        } else {
          sendTelegramMessage(chatId, "❓ Unknown command. Use /help for available commands.");
        }
      }
    }
    
    numNewMessages = bot.getUpdates(bot.last_message_received + 1);
  }
}

// FIXED: Robust internet check
bool checkInternet() {
  // First check if WiFi is connected
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("❌ WiFi not connected");
    return false;
  }
  
  // Try multiple reliable domains with timeout protection
  unsigned long startTime = millis();
  IPAddress testIP;
  
  // List of reliable hosts to try
  const char* hosts[] = {"8.8.8.8", "1.1.1.1", "google.com"};
  const int numHosts = 3;
  
  for (int i = 0; i < numHosts; i++) {
    if (WiFi.hostByName(hosts[i], testIP)) {
      Serial.println("✅ Internet check passed using: " + String(hosts[i]));
      return true;
    }
    
    // Check if we've exceeded total timeout (2 seconds max)
    if (millis() - startTime > 2000) {
      break;
    }
    
    delay(50);
  }
  
  Serial.println("❌ All internet checks failed");
  return false;
}

// FIXED: Internet connection check
void checkInternetConnection() {
  static unsigned long lastInternetCheck = 0;
  const unsigned long INTERNET_CHECK_INTERVAL = 30000;
  
  if (millis() - lastInternetCheck >= INTERNET_CHECK_INTERVAL) {
    bool previousInternet = hasInternet;
    hasInternet = checkInternet();
    
    if (hasInternet != previousInternet) {
      if (hasInternet) {
        Serial.println("✅ Internet connection restored");
        lastTimeUpdate = millis() - (TIME_UPDATE_INTERVAL - 10000);
      } else {
        Serial.println("❌ Internet connection lost");
        Serial.println("🔇 Temporarily disabling Telegram to prevent error spam");
      }
    }
    
    lastInternetCheck = millis();
  }
}

// API: Get system status
void handleSystemStatus() {
  StaticJsonDocument<512> doc;
  doc["soilMoisture"] = soilMoistureValue;
  doc["moisturePercent"] = map(soilMoistureValue, 0, 4095, 100, 0);
  doc["pump1Status"] = pump1Status;
  doc["pump2Status"] = pump2Status;
  doc["autoMode"] = autoMode;
  doc["currentTime"] = getCurrentTimeString();
  doc["currentDay"] = getCurrentDayString();
  doc["isWateringActive"] = isWateringActive;
  doc["telegramEnabled"] = telegramEnabled;
  doc["hasInternet"] = hasInternet;
  
  if (isWateringActive && wateringStartTime > 0) {
    unsigned long elapsed = millis() - wateringStartTime;
    unsigned long remaining = (wateringDuration > elapsed) ? (wateringDuration - elapsed) / 1000 : 0;
    doc["wateringRemainingSeconds"] = remaining;
    doc["wateringType"] = currentWateringType;
  }
  
  doc["systemStatus"] = "Ready";
  
  String response;
  serializeJson(doc, response);
  server.send(200, "application/json", response);
}

// API: Manual pump control
void handleManualControl() {
  if (server.hasArg("plain")) {
    StaticJsonDocument<200> doc;
    deserializeJson(doc, server.arg("plain"));

    String action = doc["action"];
    String liquidType = doc["liquidType"];
    int duration = doc["duration"] | defaultDuration;
    String durationUnit = doc["durationUnit"] | defaultDurationUnit;

    if (action == "start") {
      // First stop any active watering
      stopAllWatering();
      delay(100); // Safety delay

      unsigned long durationMillis = getDurationInMillis(duration, durationUnit);

      if (liquidType == "water" && !pump1Status) {
        if (telegramEnabled && hasInternet) {
          String message = "💧 Manual watering STARTED\n";
          message += "⏰ Duration: " + formatDuration(duration, durationUnit) + "\n";
          message += "💧 Moisture Before: " + String(soilMoistureValue) + "\n";
          message += "🕒 Time: " + getCurrentTimeString();

          sendToAllAuthorized(message);
        }

        addHistoryEvent("manual_water", duration, durationUnit, soilMoistureValue);

        // Activate pump with safety delays
        delay(50);
        digitalWrite(RELAY_PUMP_1, LOW);
        delay(10);
        digitalWrite(RELAY_PUMP_1, LOW); // Double-write for reliability

        pump1Status = true;
        wateringStartTime = millis();
        wateringDuration = durationMillis;
        currentWateringType = "water";
        isWateringActive = true; // CRITICAL: Set this flag

        Serial.println("💧 Manual WATERING started for " + String(duration) + " " + durationUnit);
        Serial.println("Start time: " + String(wateringStartTime));
        Serial.println("Duration: " + String(wateringDuration) + "ms");

        server.send(200, "application/json", "{\"status\":\"watering_started\",\"type\":\"water\",\"duration\":" + String(duration) + ",\"unit\":\"" + durationUnit + "\"}");

      } else if (liquidType == "fertilizer" && !pump2Status) {
        if (telegramEnabled && hasInternet) {
          String message = "🧪 Manual fertilizing STARTED\n";
          message += "⏰ Duration: " + formatDuration(duration, durationUnit) + "\n";
          message += "💧 Moisture Before: " + String(soilMoistureValue) + "\n";
          message += "🕒 Time: " + getCurrentTimeString();

          sendToAllAuthorized(message);
        }

        addHistoryEvent("manual_fertilizer", duration, durationUnit, soilMoistureValue);

        // Activate pump with safety delays
        delay(50);
        digitalWrite(RELAY_PUMP_2, LOW);
        delay(10);
        digitalWrite(RELAY_PUMP_2, LOW); // Double-write for reliability

        pump2Status = true;
        wateringStartTime = millis();
        wateringDuration = durationMillis;
        currentWateringType = "fertilizer";
        isWateringActive = true; // CRITICAL: Set this flag

        Serial.println("🧪 Manual FERTILIZING started for " + String(duration) + " " + durationUnit);
        Serial.println("Start time: " + String(wateringStartTime));
        Serial.println("Duration: " + String(wateringDuration) + "ms");

        server.send(200, "application/json", "{\"status\":\"fertilizing_started\",\"type\":\"fertilizer\",\"duration\":" + String(duration) + ",\"unit\":\"" + durationUnit + "\"}");
      } else {
        server.send(400, "application/json", "{\"error\":\"Pump already active or invalid type\"}");
      }
    } else if (action == "stop") {
      stopAllWatering();
      server.send(200, "application/json", "{\"status\":\"stopped\"}");
    }
  } else {
    server.send(400, "application/json", "{\"error\":\"Invalid request\"}");
  }
}

// API: Toggle auto mode
void handleAutoMode() {
  if (server.hasArg("plain")) {
    StaticJsonDocument<100> doc;
    deserializeJson(doc, server.arg("plain"));
    autoMode = doc["enabled"];
    server.send(200, "application/json", "{\"status\":\"success\",\"autoMode\":" + String(autoMode ? "true" : "false") + "}");
  }
}

// API: Update settings
void handleSettings() {
  if (server.hasArg("plain")) {
    StaticJsonDocument<300> doc;
    deserializeJson(doc, server.arg("plain"));
    
    if (doc.containsKey("lowThreshold")) lowThreshold = doc["lowThreshold"];
    if (doc.containsKey("highThreshold")) highThreshold = doc["highThreshold"];
    if (doc.containsKey("defaultDuration")) defaultDuration = doc["defaultDuration"];
    if (doc.containsKey("defaultDurationUnit")) defaultDurationUnit = doc["defaultDurationUnit"].as<String>();
    if (doc.containsKey("telegramEnabled")) telegramEnabled = doc["telegramEnabled"];
    
    server.send(200, "application/json", "{\"status\":\"settings_updated\"}");
  }
}

// API: Get settings
void handleGetSettings() {
  StaticJsonDocument<200> doc;
  doc["lowThreshold"] = lowThreshold;
  doc["highThreshold"] = highThreshold;
  doc["defaultDuration"] = defaultDuration;
  doc["defaultDurationUnit"] = defaultDurationUnit;
  doc["autoMode"] = autoMode;
  doc["telegramEnabled"] = telegramEnabled;
  
  String response;
  serializeJson(doc, response);
  server.send(200, "application/json", response);
}

// API: Get watering history
void handleHistory() {
  StaticJsonDocument<2048> doc;
  JsonArray historyArray = doc.to<JsonArray>();
  
  for (int i = 0; i < historyIndex; i++) {
    JsonObject event = historyArray.createNestedObject();
    event["timestamp"] = history[i].timestamp;
    event["type"] = history[i].type;
    event["duration"] = history[i].duration;
    event["durationUnit"] = history[i].durationUnit;
    event["moistureBefore"] = history[i].moistureBefore;
    event["moistureAfter"] = history[i].moistureAfter;
  }
  
  String response;
  serializeJson(doc, response);
  server.send(200, "application/json", response);
}

// API: Get schedules
void handleGetSchedules() {
  StaticJsonDocument<1024> doc;
  JsonArray schedulesArray = doc.to<JsonArray>();
  
  for (int i = 0; i < scheduleCount; i++) {
    JsonObject schedule = schedulesArray.createNestedObject();
    schedule["id"] = schedules[i].id;
    schedule["time"] = schedules[i].time;
    schedule["active"] = schedules[i].active;
    schedule["duration"] = schedules[i].duration;
    schedule["durationUnit"] = schedules[i].durationUnit;
    schedule["type"] = schedules[i].type;
    schedule["days"] = schedules[i].days;
  }
  
  String response;
  serializeJson(doc, response);
  server.send(200, "application/json", response);
}

// API: Add/Update schedule
void handlePostSchedules() {
  if (server.hasArg("plain")) {
    StaticJsonDocument<512> doc;
    deserializeJson(doc, server.arg("plain"));
    
    int id = doc["id"] | -1;
    String time = doc["time"] | "08:00";
    bool active = doc["active"] | true;
    int duration = doc["duration"] | 1;
    String durationUnit = doc["durationUnit"] | "minutes";
    String type = doc["type"] | "Water";
    String days = doc["days"] | "Mon,Wed,Fri";
    
    if (id == -1) {
      if (scheduleCount < MAX_SCHEDULES) {
        schedules[scheduleCount].id = nextScheduleId++;
        schedules[scheduleCount].time = time;
        schedules[scheduleCount].active = active;
        schedules[scheduleCount].duration = duration;
        schedules[scheduleCount].durationUnit = durationUnit;
        schedules[scheduleCount].type = type;
        schedules[scheduleCount].days = days;
        schedules[scheduleCount].lastExecuted = 0;
        scheduleCount++;
        
        server.send(200, "application/json", "{\"status\":\"schedule_added\",\"id\":" + String(schedules[scheduleCount-1].id) + "}");
      } else {
        server.send(400, "application/json", "{\"error\":\"Maximum schedules reached\"}");
      }
    } else {
      for (int i = 0; i < scheduleCount; i++) {
        if (schedules[i].id == id) {
          schedules[i].time = time;
          schedules[i].active = active;
          schedules[i].duration = duration;
          schedules[i].durationUnit = durationUnit;
          schedules[i].type = type;
          schedules[i].days = days;
          server.send(200, "application/json", "{\"status\":\"schedule_updated\"}");
          return;
        }
      }
      server.send(404, "application/json", "{\"error\":\"Schedule not found\"}");
    }
  } else {
    server.send(400, "application/json", "{\"error\":\"Invalid request\"}");
  }
}

// API: Delete schedule
void handleDeleteSchedule() {
  if (server.hasArg("id")) {
    int id = server.arg("id").toInt();
    
    for (int i = 0; i < scheduleCount; i++) {
      if (schedules[i].id == id) {
        for (int j = i; j < scheduleCount - 1; j++) {
          schedules[j] = schedules[j + 1];
        }
        scheduleCount--;
        server.send(200, "application/json", "{\"status\":\"schedule_deleted\"}");
        return;
      }
    }
    server.send(404, "application/json", "{\"error\":\"Schedule not found\"}");
  } else {
    server.send(400, "application/json", "{\"error\":\"Missing schedule ID\"}");
  }
}

// Serve files from SPIFFS
void handleFile(String path) {
  if (path.endsWith("/")) path += "index.html";
  
  String contentType = "text/plain";
  if (path.endsWith(".html")) contentType = "text/html";
  else if (path.endsWith(".css")) contentType = "text/css";
  else if (path.endsWith(".js")) contentType = "application/javascript";
  
  File file = SPIFFS.open(path, "r");
  if (!file) {
    server.send(404, "text/plain", "File not found: " + path);
    return;
  }
  
  server.streamFile(file, contentType);
  file.close();
}

// Set hardcoded fallback time (used if NTP fails)
void setFallbackTime(int hour, int minute, int second) {
  struct tm newTime;
  time_t now;
  
  time(&now);
  localtime_r(&now, &newTime);
  
  newTime.tm_hour = hour;
  newTime.tm_min = minute;
  newTime.tm_sec = second;
  
  now = mktime(&newTime);
  struct timeval tv;
  tv.tv_sec = now;
  tv.tv_usec = 0;
  settimeofday(&tv, NULL);
  
  Serial.println("Fallback time set: " + String(hour) + ":" + String(minute) + ":" + String(second));
}

// Make fallback time progress realistically
void advanceFallbackTime() {
  static bool fallbackActive = false;
  
  if (!fallbackActive) {
    fallbackActive = true;
    Serial.println("⏰ Operating in FALLBACK TIME MODE - Time will progress normally");
  }
  
  timeinfo.tm_sec++;
  
  if (timeinfo.tm_sec >= 60) {
    timeinfo.tm_sec = 0;
    timeinfo.tm_min++;
    
    if (timeinfo.tm_min >= 60) {
      timeinfo.tm_min = 0;
      timeinfo.tm_hour++;
      
      if (timeinfo.tm_hour >= 24) {
        timeinfo.tm_hour = 0;
        timeinfo.tm_wday = (timeinfo.tm_wday + 1) % 7;
      }
    }
  }
}

void setup() {
  Serial.begin(115200);
  
  // CRITICAL: Initialize relays SAFELY first to prevent startup flicker
  initializeRelaysSafely();
  
  // Initialize SPIFFS
  if (!SPIFFS.begin(true)) {
    Serial.println("SPIFFS Mount Failed");
    return;
  }
  
  // WiFi Manager
  WiFiManager wm;
  wm.setConfigPortalTimeout(180);
  
  if (!wm.autoConnect("SmartWateringSystem", "password123")) {
    Serial.println("Failed to connect - restarting...");
    delay(3000);
    ESP.restart();
  }
  
  Serial.println("Connected to WiFi!");
  Serial.print("IP address: ");
  Serial.println(WiFi.localIP());
  
  // Check initial internet connection
  hasInternet = checkInternet();
  Serial.println(hasInternet ? "✅ Internet connection available" : "❌ No internet connection");
  
  // Configure WiFiClientSecure for Telegram
  client.setInsecure();
  
  // Initialize NTP time
  initializeTime();
  
  // mDNS
  if (MDNS.begin("smartwatering")) {
    Serial.println("mDNS responder started: http://smartwatering.local");
  }
  
  // API Routes
  server.on("/api/status", HTTP_GET, handleSystemStatus);
  server.on("/api/control", HTTP_POST, handleManualControl);
  server.on("/api/auto-mode", HTTP_POST, handleAutoMode);
  server.on("/api/settings", HTTP_POST, handleSettings);
  server.on("/api/settings", HTTP_GET, handleGetSettings);
  server.on("/api/history", HTTP_GET, handleHistory);
  server.on("/api/schedules", HTTP_GET, handleGetSchedules);
  server.on("/api/schedules", HTTP_POST, handlePostSchedules);
  server.on("/api/schedules", HTTP_DELETE, handleDeleteSchedule);
  
  server.onNotFound([]() {
    handleFile(server.uri());
  });
  
  server.begin();
  
  // Double-check relay state after server starts
  digitalWrite(RELAY_PUMP_1, HIGH);
  digitalWrite(RELAY_PUMP_2, HIGH);
  pump1Status = false;
  pump2Status = false;
  isWateringActive = false;
  
  Serial.println("System fully initialized - All relays confirmed OFF");
  
  // Check if Telegram is configured
  if (TELEGRAM_BOT_TOKEN != "YOUR_BOT_TOKEN_HERE" && AUTHORIZED_CHAT_COUNT > 0) {
    telegramEnabled = true;
    
    if (hasInternet) {
      String message = "🤖 Smart Watering System Started\n\n";
      message += "✅ System is now online\n";
      message += "🌐 IP Address: " + WiFi.localIP().toString() + "\n";
      message += "🕒 Time: " + getCurrentTimeString() + "\n";
      message += "📅 Day: " + getCurrentDayString() + "\n";
      message += "📡 Internet: " + String(hasInternet ? "Connected" : "Disconnected") + "\n\n";
      message += "Use /help to see available commands";
      
      sendToAllAuthorized(message);
    } else {
      Serial.println("Telegram configured but no internet - startup message skipped");
    }
  }
  
  Serial.println("HTTP server started");
  Serial.println("System ready with multi-user Telegram support and duration units");
}

void loop() {
  server.handleClient();
  soilMoistureValue = readSoilMoisture();
  updateRealTime();
  checkScheduledWatering();
  checkWateringCompletion();

  // Debug: Print watering status every 5 seconds
  static unsigned long lastDebug = 0;
  if (millis() - lastDebug > 5000) {
    Serial.println("🔍 DEBUG - isWateringActive: " + String(isWateringActive) + 
                  ", pump1: " + String(pump1Status) + 
                  ", pump2: " + String(pump2Status) +
                  ", elapsed: " + String(isWateringActive ? (millis() - wateringStartTime) / 1000 : 0) + "s");
    lastDebug = millis();
  }

  // Check internet first
  checkInternetConnection();

  // Only handle Telegram if we have internet
  if (hasInternet && telegramEnabled && millis() - lastTelegramUpdate >= TELEGRAM_UPDATE_INTERVAL) {
    handleTelegramMessages();
    lastTelegramUpdate = millis();
  }

  delay(100);
}