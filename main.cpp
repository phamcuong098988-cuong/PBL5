//Đây là đúng nếu bạn muốn PUMP không được Web tắt khi FIRE.
//Tầng 2 → Firebase /sensor2, /fire2, /history2, /control2
//chỉ sửa file main
//      client.publish("home/sensor2", msg);
//  if (strcmp(topic, "home/control2/pump") == 0) {
//if (strcmp(topic, "home/control2/buz") == 0) {
//client.subscribe("home/control2/pump");
//client.subscribe("home/control2/buz");
#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>

//================ DS18B20 =================
#include <OneWire.h>
#include <DallasTemperature.h>


//================ WIFI + MQTT =================
const char* WIFI_SSID = "K82.147";
const char* WIFI_PASS = "123456788";

const char* MQTT_BROKER =
"52bb680323cb4ce489ce368a8a83f921.s1.eu.hivemq.cloud";

const int MQTT_PORT = 8883;

const char* MQTT_USER = "Cuong";
const char* MQTT_PASS = "PHAM-cuong-98";

WiFiClientSecure espClient;
PubSubClient client(espClient);

//================ HARDWARE =================
#define MQ2_PIN 34
#define MP2_PIN 35

#define LED_RED   32
#define LED_GREEN 25
#define LED_WHITE 33

#define BUZZER 26
#define RELAY_PIN 19

#define GAS_THRESHOLD   3000
#define SMOKE_THRESHOLD 3000
#define TEMP_THRESHOLD  37

//================ DS18 =================
#define ONE_WIRE_BUS 4

OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature sensors(&oneWire);

//================ BUTTON =================
#define BTN_SAFE 18
#define BTN_FIRE 5

//================ RTOS =================
QueueHandle_t sensorQueue;

SemaphoreHandle_t dataMutex;
SemaphoreHandle_t serialMutex;
SemaphoreHandle_t statusMutex;

EventGroupHandle_t systemEvent;

//================ SOFTWARE TIMER =================
TimerHandle_t buzzerTimer;
volatile bool buzzerTimeout = false;

//================ EVENT =================
#define EVT_GAS_ALERT    (1 << 0)
#define EVT_TEMP_ALERT   (1 << 1)
#define EVT_SMOKE_ALERT  (1 << 2)

//================ DATA =================
typedef struct {
  float temperature;
  int gasValue;
  int smokeValue;
} SensorPacket;

SensorPacket latestData;

//================ CONTROL =================
bool buzzerEnable = true;
bool pumpEnable = true;

volatile bool pumpState = false;
volatile bool pumpManualState = false;
volatile bool pumpManual = false;
volatile bool buzzerManual = false;
//================ FORCE STATUS =================
volatile int forceStatus = -1;
volatile bool fireButtonState = false;

// Trạng thái điều khiển từ nút nhấn
volatile bool buzzerMuted = false;
volatile bool pumpForceOff = false;
volatile uint8_t safePressCount = 0;
//================ STATUS =================
char systemStatus[10] = "SAFE";
bool buzzerState = false;

//==================================================
// SAFE PRINT
//==================================================
void safePrint(const char *msg) {

  if (xSemaphoreTake(serialMutex, portMAX_DELAY)) {

    Serial.println(msg);

    xSemaphoreGive(serialMutex);
  }
}



//==================================================
// SOFTWARE TIMER CALLBACK
//==================================================
void buzzerTimerCallback(TimerHandle_t xTimer) {

  buzzerTimeout = true;
}

//==================================================
// WIFI
//==================================================
void connectWiFi() {

  WiFi.begin(WIFI_SSID, WIFI_PASS);

  safePrint("Connecting WiFi...");

  int retry = 0;

  while (WiFi.status() != WL_CONNECTED) {

    vTaskDelay(pdMS_TO_TICKS(500));

    safePrint("...");

    retry++;

    if (retry > 20) {

      wl_status_t status = WiFi.status();

      switch (status) {

        case WL_NO_SSID_AVAIL:
          safePrint("SSID NOT FOUND");
          break;

        case WL_CONNECT_FAILED:
          safePrint("WRONG PASSWORD");
          break;

        case WL_DISCONNECTED:
          safePrint("WIFI DISCONNECTED");
          break;

        default:
          safePrint("WIFI ERROR");
          break;
      }

      retry = 0;
    }
  }

  safePrint("WiFi OK");

  if (xSemaphoreTake(serialMutex, portMAX_DELAY)) {

    Serial.print("IP: ");
    Serial.println(WiFi.localIP());

    xSemaphoreGive(serialMutex);
  }
}

//==================================================
// MQTT CALLBACK
//==================================================
void callback(char* topic,
              byte* payload,
              unsigned int length) {

  String msg = "";

  for (int i = 0; i < length; i++) {

    msg += (char)payload[i];
  }

  if (strcmp(topic, "home/control/pump") == 0) {

  if (msg == "ON") {
pumpManualState = true;
  }

  if (msg == "OFF") {
pumpManualState = false;
  }
}


if (strcmp(topic, "home/control/buz") == 0) {

  if (msg == "ON") {
    buzzerManual = true;
  }

  if (msg == "OFF") {
    buzzerManual = false;
  }
}

}

//==================================================
// CONNECT MQTT
//==================================================
void connectMQTT() {

  espClient.setInsecure();

  client.setServer(MQTT_BROKER, MQTT_PORT);

  client.setCallback(callback);

  while (!client.connected()) {

    Serial.print("Connecting MQTT...");

    if (client.connect("ESP32Floor1",
                       MQTT_USER,
                       MQTT_PASS)) {

      Serial.println("OK");

client.subscribe("home/control/pump");
client.subscribe("home/control/buz");
      safePrint("MQTT connected");

    } else {

      Serial.print("FAILED, rc=");
      Serial.println(client.state());

      vTaskDelay(pdMS_TO_TICKS(2000));
    }
  }
}
//==================================================
// TASK BUTTON - DEBOUNCE FIX
//==================================================
void TaskButton(void *pv) {

    bool safeLastReading = HIGH;
    bool safeStableState = HIGH;
    unsigned long safeDebounceTime = 0;

    bool fireLastReading = HIGH;
    bool fireStableState = HIGH;
    unsigned long fireDebounceTime = 0;

    const unsigned long debounceDelay = 50;

    while (1) {

        unsigned long currentTime = millis();

        //========================================
        // BUTTON SAFE
        //========================================
        bool safeReading = digitalRead(BTN_SAFE);

        if (safeReading != safeLastReading) {
            safeDebounceTime = currentTime;
            safeLastReading = safeReading;
        }

        if ((currentTime - safeDebounceTime >= debounceDelay) &&
            (safeReading != safeStableState)) {

            safeStableState = safeReading;

            if (safeStableState == LOW) {

                safePressCount++;

                if (safePressCount % 3 == 1) {

                    buzzerMuted = true;

                    Serial.println("SAFE: BUZZER OFF");
                }
                else if (safePressCount % 3 == 2) {

                    pumpForceOff = true;

                    Serial.println("SAFE: PUMP OFF");
                }
                else {

                    buzzerMuted = false;
                    pumpForceOff = false;

                    buzzerManual = false;
                    pumpManualState = false;

                    forceStatus = -1;
                    fireButtonState = false;

                    Serial.println("SAFE: SENSOR MODE");
                }
            }
        }

        //========================================
        // BUTTON FIRE
        //========================================
        bool fireReading = digitalRead(BTN_FIRE);

        if (fireReading != fireLastReading) {
            fireDebounceTime = currentTime;
            fireLastReading = fireReading;
        }

        if ((currentTime - fireDebounceTime >= debounceDelay) &&
            (fireReading != fireStableState)) {

            fireStableState = fireReading;

            if (fireStableState == LOW) {

                fireButtonState = !fireButtonState;

                if (fireButtonState) {

                    forceStatus = 2;

                    Serial.println("FIRE BUTTON: FIRE MODE");
                }
                else {

                    forceStatus = -1;

                    Serial.println("FIRE BUTTON: SENSOR MODE");
                }
            }
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
//==================================================
// TASK SENSOR
//==================================================
void TaskSensor(void *pv) {

  Serial.println("Sensor update");

  SensorPacket p = {NAN, 0, 0};

  static int failCount = 0;

  while (1) {

    sensors.requestTemperatures();

    float t = sensors.getTempCByIndex(0);

    if (t == DEVICE_DISCONNECTED_C || isnan(t)) {

      failCount++;

      if (failCount > 5) {
        safePrint("DS18B20 FAIL HARD");
      }

      safePrint("DS18B20 ERROR");

      p.temperature = NAN;

    } else {

      failCount = 0;

      p.temperature = t;
    }

    Serial.printf("T=%.2f\n", t);

    p.gasValue = analogRead(MQ2_PIN);
    p.smokeValue = analogRead(MP2_PIN);

    xQueueOverwrite(sensorQueue, &p);

    if (xSemaphoreTake(dataMutex, portMAX_DELAY)) {

      latestData = p;

      xSemaphoreGive(dataMutex);
    }

    //================ EVENT =================

    if (p.gasValue > GAS_THRESHOLD)
      xEventGroupSetBits(systemEvent, EVT_GAS_ALERT);
    else
      xEventGroupClearBits(systemEvent, EVT_GAS_ALERT);

    if (!isnan(p.temperature)) {

      if (p.temperature > TEMP_THRESHOLD)
        xEventGroupSetBits(systemEvent, EVT_TEMP_ALERT);
      else
        xEventGroupClearBits(systemEvent, EVT_TEMP_ALERT);

    } else {

      xEventGroupClearBits(systemEvent,
                           EVT_TEMP_ALERT);
    }

    if (p.smokeValue > SMOKE_THRESHOLD)
      xEventGroupSetBits(systemEvent,
                         EVT_SMOKE_ALERT);
    else
      xEventGroupClearBits(systemEvent,
                           EVT_SMOKE_ALERT);

    vTaskDelay(pdMS_TO_TICKS(2000));
  }
}

//==================================================
// TASK EVENT
//==================================================
void TaskEvent(void *pv) {

  while (1) {

    EventBits_t bits =
    xEventGroupGetBits(systemEvent);

    bool gas =
    bits & EVT_GAS_ALERT;

    bool temp =
    bits & EVT_TEMP_ALERT;

    bool smoke =
    bits & EVT_SMOKE_ALERT;

    int count =
    (gas ? 1 : 0) +
    (temp ? 1 : 0) +
    (smoke ? 1 : 0);

    digitalWrite(LED_GREEN, gas);
    digitalWrite(LED_RED, temp);
    digitalWrite(LED_WHITE, smoke);

    char status[10] = "SAFE";

    bool fire_raw =
    (count >= 2 && temp);

    bool warning_raw =
    (count > 0 && !fire_raw);

    bool fire = fire_raw;
    bool warning = warning_raw;

    //================ FORCE FIRE =================
    int localForce = forceStatus;

    if (localForce == 2) {

      fire = true;
      warning = false;
    }

    //================ PUMP =================
if (localForce == 2) {
    pumpState = true;
} 
else {
    pumpState = fire && pumpEnable;
}
    //================ BUZZER SOFTWARE TIMER =================
    bool buz = false;

    if (warning && buzzerEnable) {

      if (!buzzerTimeout) {

        buz = true;

        // start timer 1 lần
        if (xTimerIsTimerActive(buzzerTimer)
            == pdFALSE) {

          xTimerStart(buzzerTimer, 0);
        }
      }

    } else {

      buzzerTimeout = false;

      xTimerStop(buzzerTimer, 0);
    }

    //================ STATUS =================
    Serial.printf("DEBUG: fire_raw=%d warning_raw=%d forceStatus=%d pumpManualState=%d pumpState=%d\n",
              fire_raw, warning_raw, forceStatus,
              pumpManualState, pumpState);
    if (fire) {

      strcpy(status, "FIRE");

    } else if (warning) {

      strcpy(status, "WARNING");
    }

    if (xSemaphoreTake(statusMutex,
                   portMAX_DELAY)) {

    strcpy(systemStatus, status);

    buzzerState = buz || buzzerManual;

    xSemaphoreGive(statusMutex);
}

    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

//==================================================
// TASK RELAY
//==================================================
void TaskRelay(void *pv) {

  while (1) {
// FIRE ép bằng nút nhấn: ưu tiên bật bơm
        if (forceStatus == 2) {

            digitalWrite(RELAY_PIN, HIGH);
        }

        // SAFE: ưu tiên tắt bơm
        else if (pumpForceOff) {

            digitalWrite(RELAY_PIN, LOW);
        }

        // Điều khiển từ Web
        else if (pumpManualState && pumpEnable) {

            digitalWrite(RELAY_PIN, HIGH);
        }

        // Điều khiển tự động theo cảm biến
        else if (pumpState && pumpEnable) {

            digitalWrite(RELAY_PIN, HIGH);
        }

        else {

            digitalWrite(RELAY_PIN, LOW);
        }

    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

//==================================================
// TASK BUZZER
//==================================================
void TaskBuzzer(void *pv) {

  while (1) {

   if (buzzerState && buzzerEnable && !buzzerMuted) {
  digitalWrite(BUZZER, HIGH);
} else {
  digitalWrite(BUZZER, LOW);
}

    vTaskDelay(pdMS_TO_TICKS(100));
  }
}


//==================================================
// TASK MQTT
//==================================================
void TaskMQTT(void *pv) {

  SensorPacket p;

  TickType_t lastPublish = 0;

  while (1) {

    if (WiFi.status() != WL_CONNECTED) {
      connectWiFi();
    }

    if (!client.connected()) {
      connectMQTT();
    }

    client.loop();

    if (xTaskGetTickCount() - lastPublish >
        pdMS_TO_TICKS(2000)) {

      if (xSemaphoreTake(dataMutex,
                         portMAX_DELAY)) {

        p = latestData;

        xSemaphoreGive(dataMutex);
      }

      if (isnan(p.temperature)) {
        p.temperature = -1;
      }

      char msg[150];

char status[10];

bool pumpActual;
bool buzActual;

      if (xSemaphoreTake(statusMutex,
                   portMAX_DELAY)) {

    strcpy(status, systemStatus);

    buzActual = buzzerState && buzzerEnable && !buzzerMuted;

    xSemaphoreGive(statusMutex);
}

// Trạng thái bơm thực tế theo logic điều khiển
pumpActual = !pumpForceOff &&
             ((forceStatus == 2) ||
              (pumpManualState && pumpEnable) ||
              (pumpState && pumpEnable));

      sprintf(msg,
      "{\"temp\":%.1f,"
      "\"gas\":%d,"
      "\"smoke\":%d,"
      "\"STATUS\":\"%s\","
      "\"pump\":%d,"
      "\"buz\":%d}",

      p.temperature,
      p.gasValue,
      p.smokeValue,
      status,
      pumpActual,
buzActual);

      bool ok =
      client.publish("home/sensor", msg);

      if (ok) {

        Serial.println("Publish OK");

      } else {

        Serial.println("Publish FAIL");
      }

      lastPublish = xTaskGetTickCount();
    }

    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

//==================================================
// SETUP
//==================================================
void setup() {

  Serial.begin(115200);


  //================ OUTPUT =================
  pinMode(LED_RED, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_WHITE, OUTPUT);

  pinMode(BUZZER, OUTPUT);

  pinMode(RELAY_PIN, OUTPUT);

  //================ BUTTON =================
  pinMode(BTN_SAFE, INPUT_PULLUP);
  //???????????????????????
  pinMode(BTN_FIRE, INPUT_PULLUP);

  

  //================ SENSOR =================
  pinMode(MP2_PIN, INPUT);

  sensors.begin();

  

  //================ RTOS =================
  sensorQueue =
  xQueueCreate(1,
               sizeof(SensorPacket));

  dataMutex = xSemaphoreCreateMutex();

  serialMutex = xSemaphoreCreateMutex();

  statusMutex = xSemaphoreCreateMutex();

  systemEvent = xEventGroupCreate();

  //================ SOFTWARE TIMER =================
  buzzerTimer = xTimerCreate(
    "BuzzerTimer",
    pdMS_TO_TICKS(20000),
    pdFALSE,
    0,
    buzzerTimerCallback
  );

  //================ TASK =================
  xTaskCreatePinnedToCore(
    TaskButton,
    "Button",
    2048,
    NULL,
    2,
    NULL,
    1
);
  xTaskCreatePinnedToCore(
    TaskSensor,
    "Sensor",
    4096,
    NULL,
    1,
    NULL,
    1
  );

  xTaskCreatePinnedToCore(
    TaskEvent,
    "Event",
    4096,
    NULL,
    2,
    NULL,
    1
  );

  xTaskCreatePinnedToCore(
    TaskRelay,
    "Relay",
    2048,
    NULL,
    2,
    NULL,
    1
  );

  xTaskCreatePinnedToCore(
    TaskBuzzer,
    "Buzzer",
    2048,
    NULL,
    2,
    NULL,
    1
  );

  

  xTaskCreatePinnedToCore(
    TaskMQTT,
    "MQTT",
    4096,
    NULL,
    1,
    NULL,
    0
  );
}

//==================================================
// LOOP
//==================================================
void loop() {

}
/*
Lưu ý: sensorQueue hiện tại được tạo chủ yếu để TaskDisplay đọc dữ liệu. Sau khi bỏ OLED, TaskSensor vẫn đang:

xQueueOverwrite(sensorQueue, &p);

nhưng không còn task nào đọc queue nữa. Vì vậy nếu muốn bỏ OLED cho gọn, bạn có thể xóa luôn:

QueueHandle_t sensorQueue;

xóa:

xQueueOverwrite(sensorQueue, &p);

và xóa trong setup():

sensorQueue = xQueueCreate(1, sizeof(SensorPacket));

Như vậy hệ thống của bạn sẽ không còn Queue, nhưng dataMutex vẫn cần vì TaskMQTT lấy dữ liệu từ latestData.

Nếu mục tiêu của bạn là vẫn giữ đúng kiến trúc FreeRTOS Queue như trước nhưng chỉ tháo OLED, thì không xóa sensorQueue.
*/