/************************************************
   Student Name : Md. Sourov Ahmed
   Student ID   : IT24651
   Project Title: Smart Room Guardian Pro

   Features:
   - Temperature & Humidity Monitoring
   - Motion Detection
   - Light Detection
   - Smart Appliance Automation
   - Security Monitoring
   - OLED Display
   - RGB Status Indicator
   - Blynk Cloud Integration
 ************************************************/

//==================== BLYNK CONFIG ====================

#define BLYNK_TEMPLATE_ID "TMPL6pAM3lbmm"
#define BLYNK_TEMPLATE_NAME "Test"
#define BLYNK_AUTH_TOKEN "0ZH1lHXYTF9Gcr0DT9Fz8kSXse6DIC9v"

#define BLYNK_PRINT Serial

//==================== LIBRARIES ====================

#include <WiFi.h>
#include <WiFiClient.h>
#include <BlynkSimpleEsp32.h>

#include <DHT.h>

#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

//==================== WIFI ====================

char ssid[] = "Wokwi-GUEST";
char pass[] = "";

//==================== PIN DEFINITIONS ====================

// DHT22
#define DHTPIN 4
#define DHTTYPE DHT22

// PIR Motion Sensor
#define PIR_PIN 13

// LDR
#define LDR_PIN 34

// Relay
#define RELAY_PIN 18

// Buzzer
#define BUZZER_PIN 14

// RGB LED
#define RED_PIN   25
#define GREEN_PIN 26
#define BLUE_PIN  27

// OLED
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64

//==================== BUZZER TIMING ====================

// How long the buzzer sounds on each trigger (milliseconds)
#define BUZZER_DURATION_SECURITY 2000   // 2 seconds for intruder alert
#define BUZZER_DURATION_ENV      1500   // 1.5 seconds for bad weather alert

// How long to wait before the buzzer can re-trigger (milliseconds)
#define BUZZER_COOLDOWN_SECURITY 10000  // 10 seconds between intruder beeps
#define BUZZER_COOLDOWN_ENV      15000  // 15 seconds between env-alert beeps

//==================== OBJECTS ====================

DHT dht(DHTPIN, DHTTYPE);

Adafruit_SSD1306 display(
  SCREEN_WIDTH,
  SCREEN_HEIGHT,
  &Wire,
  -1
);

BlynkTimer timer;

//==================== VARIABLES ====================

// Security mode enabled from Blynk
bool securityMode = false;

// Auto mode enabled from Blynk
bool autoMode = false;

// Relay state
bool relayState = false;

// Motion tracking
bool lastMotion = false;

// Prevent repeated Blynk notifications
bool alarmSent    = false;
bool tempAlertSent = false;

// Activity counter
int activityCounter = 0;

// Room timeout tracking
unsigned long lastMotionTime = 0;
const unsigned long roomTimeout = 30000; // 30 seconds

// ── Buzzer pulse tracking ──────────────────────────
// buzzerOnUntil   : millis() time when the buzzer should be turned OFF
// buzzerNextAllow : millis() time when the buzzer is allowed to trigger again
unsigned long buzzerOnUntil_security  = 0;
unsigned long buzzerNextAllow_security = 0;

unsigned long buzzerOnUntil_env  = 0;
unsigned long buzzerNextAllow_env = 0;

//==================== BUZZER HELPER ====================

// Call this every loop() to handle timed buzzer ON/OFF.
// The buzzer is driven by whichever channel still has time remaining.
void updateBuzzer()
{
  unsigned long now = millis();

  bool secActive = (now < buzzerOnUntil_security);
  bool envActive  = (now < buzzerOnUntil_env);

  if (secActive || envActive)
  {
    digitalWrite(BUZZER_PIN, HIGH);
  }
  else
  {
    digitalWrite(BUZZER_PIN, LOW);
  }
}

// Trigger the security-alert buzzer (respects cooldown)
void triggerSecurityBuzzer()
{
  unsigned long now = millis();
  if (now >= buzzerNextAllow_security)
  {
    buzzerOnUntil_security   = now + BUZZER_DURATION_SECURITY;
    buzzerNextAllow_security = now + BUZZER_DURATION_SECURITY + BUZZER_COOLDOWN_SECURITY;
  }
}

// Trigger the environmental-alert buzzer (respects cooldown)
void triggerEnvBuzzer()
{
  unsigned long now = millis();
  if (now >= buzzerNextAllow_env)
  {
    buzzerOnUntil_env   = now + BUZZER_DURATION_ENV;
    buzzerNextAllow_env = now + BUZZER_DURATION_ENV + BUZZER_COOLDOWN_ENV;
  }
}

//==================== BLYNK HANDLERS ====================

// V4: Relay Manual Control
BLYNK_WRITE(V4)
{
  relayState = param.asInt();

  // Only apply manual control if Auto Mode is OFF
  if (!autoMode)
  {
    digitalWrite(RELAY_PIN, relayState);
  }

  Serial.print("Relay State: ");
  Serial.println(relayState ? "ON" : "OFF");
}

// V5: Security Mode Control
BLYNK_WRITE(V5)
{
  securityMode = param.asInt();

  Serial.print("Security Mode: ");
  Serial.println(securityMode ? "ENABLED" : "DISABLED");
}

// V9: Auto Mode Control
BLYNK_WRITE(V9)
{
  autoMode = param.asInt();

  Serial.print("Auto Mode: ");
  Serial.println(autoMode ? "ENABLED" : "DISABLED");
}

//==================== RGB CONTROL ====================

void setRGB(bool r, bool g, bool b)
{
  digitalWrite(RED_PIN,   r);
  digitalWrite(GREEN_PIN, g);
  digitalWrite(BLUE_PIN,  b);
}

//==================== MAIN SENSOR FUNCTION ====================

void sendData()
{
  // ---------- Read Sensors ----------

  float temp = dht.readTemperature();
  float hum  = dht.readHumidity();

  if (isnan(temp) || isnan(hum))
  {
    Serial.println("Failed to read DHT22!");
    return;
  }

  bool envAlert = (temp > 40 || hum > 85);
  Blynk.virtualWrite(V11, envAlert);

  int motion     = digitalRead(PIR_PIN);
  int lightValue = analogRead(LDR_PIN);

  // ---------- Count New Motion Events ----------

  if (motion && !lastMotion)
  {
    activityCounter++;
  }
  lastMotion = motion;

  // ---------- Determine Room Status ----------

  String roomStatus;
  if (motion)
  {
    roomStatus     = "Occupied";
    lastMotionTime = millis();
  }
  else
  {
    roomStatus = "Empty";
  }

  // ---------- Determine Comfort Level ----------

  String comfort;

  if (temp < 18)                          comfort = "COLD";
  else if (temp <= 28 && hum <= 70)       comfort = "GOOD";
  else if (temp <= 34)                    comfort = "FAIR";
  else if (temp <= 40)                    comfort = "HOT";
  else                                    comfort = "DANGER";

  //=================================================
  // AUTO MODE
  //=================================================

  if (autoMode)
  {
    if (lightValue < 1500 && motion)
      relayState = true;

    if (millis() - lastMotionTime > roomTimeout)
      relayState = false;

    digitalWrite(RELAY_PIN, relayState);
  }

  //=================================================
  // SECURITY MODE  — timed buzzer pulse on intrusion
  //=================================================

  if (securityMode && motion)
  {
    // Red alert RGB
    setRGB(HIGH, LOW, LOW);

    // Trigger a timed buzzer pulse
    triggerSecurityBuzzer();

    // Send Blynk event once per intrusion
    if (!alarmSent)
    {
      Blynk.logEvent("intruder", "Motion detected in room!");
      alarmSent = true;
    }
  }
  else
  {
    // Reset alarm flag when motion stops or security is off
    if (!motion) alarmSent = false;

    // RGB based on comfort level (only when no security alert)
    if (!securityMode || !motion)
    {
      if      (comfort == "COLD")   setRGB(LOW,  HIGH, HIGH); // Cyan
      else if (comfort == "GOOD")   setRGB(LOW,  HIGH, LOW);  // Green
      else if (comfort == "FAIR")   setRGB(HIGH, HIGH, LOW);  // Yellow
      else if (comfort == "HOT")    setRGB(HIGH, LOW,  HIGH); // Magenta
      else if (comfort == "DANGER") setRGB(HIGH, LOW,  LOW);  // Red
    }
  }

  //=================================================
  // ENVIRONMENTAL ALERT — timed buzzer on bad weather
  //=================================================

  if (temp > 40 || hum > 85)
  {
    // Override RGB to red during env alert
    setRGB(HIGH, LOW, LOW);

    // Trigger a timed buzzer pulse (independent of security buzzer)
    triggerEnvBuzzer();

    // Send Blynk event once per alert episode
    if (!tempAlertSent)
    {
      Blynk.logEvent("temperature_alert", "Critical environmental condition detected!");
      tempAlertSent = true;
    }
  }
  else
  {
    tempAlertSent = false;
  }

  //=================================================
  // BLYNK UPDATE
  //=================================================

  Blynk.virtualWrite(V0,  temp);
  Blynk.virtualWrite(V1,  hum);
  Blynk.virtualWrite(V2,  motion);
  Blynk.virtualWrite(V3,  lightValue);
  Blynk.virtualWrite(V6,  comfort);
  Blynk.virtualWrite(V7,  activityCounter);
  Blynk.virtualWrite(V8,  relayState);
  Blynk.virtualWrite(V10, autoMode);

  //=================================================
  // OLED DISPLAY
  //=================================================

  display.clearDisplay();

  if (temp > 40 || hum > 85)
  {
    display.setCursor(0, 0);
    display.println("!!! ALERT !!!");

    display.setCursor(0, 20);
    display.print("Temp:");
    display.println(temp);

    display.setCursor(0, 35);
    display.print("Hum:");
    display.println(hum);
  }
  else
  {
    display.setCursor(0, 0);
    display.print("T:");
    display.print(temp);
    display.print("C");

    display.setCursor(70, 0);
    display.print("H:");
    display.print(hum);

    display.setCursor(0, 15);
    display.print("Room:");
    display.print(roomStatus);

    display.setCursor(0, 30);
    display.print("Comfort:");
    display.print(comfort);

    display.setCursor(0, 45);
    display.print("Light:");
    display.print(lightValue);

    display.setCursor(0, 55);
    display.print("Act:");
    display.print(activityCounter);

    display.setCursor(70, 55);
    display.print(autoMode ? "AUTO" : "MAN");
  }

  display.display();

  //=================================================
  // SERIAL MONITOR
  //=================================================

  Serial.println();
  Serial.println("====================================");
  Serial.println("Smart Room Guardian Pro");
  Serial.println("Student Name: Md. Sourov Ahmed");
  Serial.println("Student ID: IT24651");
  Serial.println("====================================");
  Serial.print("Temperature : "); Serial.print(temp);          Serial.println(" C");
  Serial.print("Humidity    : "); Serial.print(hum);           Serial.println(" %");
  Serial.print("Motion      : "); Serial.println(motion ? "YES" : "NO");
  Serial.print("Room Status : "); Serial.println(roomStatus);
  Serial.print("Light Level : "); Serial.println(lightValue);
  Serial.print("Comfort     : "); Serial.println(comfort);
  Serial.print("Activity    : "); Serial.println(activityCounter);
  Serial.print("Relay       : "); Serial.println(relayState ? "ON" : "OFF");
  Serial.print("Auto Mode   : "); Serial.println(autoMode ? "ON" : "OFF");
  Serial.print("Security    : "); Serial.println(securityMode ? "ON" : "OFF");
  Serial.print("Env Alert   : "); Serial.println((temp > 40 || hum > 85) ? "YES" : "NO");
}

//==================== SETUP ====================

void setup()
{
  Serial.begin(115200);

  // Inputs
  pinMode(PIR_PIN, INPUT);

  // Outputs
  pinMode(RELAY_PIN,  OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(RED_PIN,    OUTPUT);
  pinMode(GREEN_PIN,  OUTPUT);
  pinMode(BLUE_PIN,   OUTPUT);

  digitalWrite(RELAY_PIN,  LOW);
  digitalWrite(BUZZER_PIN, LOW);

  // Start DHT22
  dht.begin();

  // OLED via I2C
  Wire.begin(21, 22);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C))
  {
    Serial.println("OLED initialization failed!");
    while (true);
  }

  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  // Startup screen
  display.setCursor(0, 0);
  display.println("Smart Room");
  display.println("Guardian Pro");
  display.println("IT24651");
  display.println("Starting...");
  display.display();

  delay(3000);

  // Connect to Blynk
  Blynk.begin(BLYNK_AUTH_TOKEN, ssid, pass);

  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("WiFi Connected");
  display.println("Blynk Connected");
  display.display();

  delay(2000);

  // Schedule sendData() every 3 seconds
  timer.setInterval(3000L, sendData);

  Serial.println("System Started Successfully");
}

//==================== LOOP ====================

void loop()
{
  Blynk.run();
  timer.run();

  // ── Handle timed buzzer pulses (runs every loop tick, non-blocking) ──
  updateBuzzer();
}
