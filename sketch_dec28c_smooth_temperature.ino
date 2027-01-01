
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <time.h>
#include <math.h>
#include <MD_MAX72xx.h>
#include <SPI.h>

// =====================================
// ESP32-C6 SCROLLING CLOCK + PLOVDIV TEMPERATURE
// 8 x MAX7219 / 8x8 LED MATRIX
// =====================================

// WiFi settings
const char* ssid = "NAME OF YOU WiFi NETWORK";
const char* password = "YOU WiFi PASSWORD";

// ESP32-C6 GPIO
#define DATA_PIN 6
#define CLK_PIN  4
#define CS_PIN   5

#define MAX_DEVICES 8
#define HARDWARE_TYPE MD_MAX72XX::FC16_HW

MD_MAX72XX mx(HARDWARE_TYPE,
              DATA_PIN,
              CLK_PIN,
              CS_PIN,
              MAX_DEVICES);

// Device order
const uint8_t deviceMap[8] = {
  7, 6, 5, 4, 3, 2, 1, 0
};

// Bulgaria timezone
const char* timezone =
  "EET-2EEST,M3.5.0/3,M10.5.0/4";

// NTP servers
const char* ntpServer1 = "pool.ntp.org";
const char* ntpServer2 = "time.google.com";

// Brightness
uint8_t brightness = 4;

// =====================================
// SCROLL SETTINGS
// =====================================

const uint16_t scrollSpeed = 40;

const uint16_t DISPLAY_WIDTH = 64;
const uint16_t BUFFER_WIDTH = 192;

// Distance between clock and PLOVDIV
const uint8_t GROUP_GAP = 8;

// Distance between repeated messages
const uint8_t LOOP_GAP = 8;

uint16_t scrollPosition = 0;
uint16_t messageWidth = 0;

// =====================================
// TEMPERATURE SETTINGS
// =====================================

const char* weatherURL =
  "https://api.open-meteo.com/v1/forecast"
  "?latitude=42.1354"
  "&longitude=24.7453"
  "&current=temperature_2m"
  "&timezone=Europe%2FSofia";

int temperatureC = 0;
bool temperatureValid = false;

// Protect temperature values shared by the display and network task.
portMUX_TYPE temperatureMux = portMUX_INITIALIZER_UNLOCKED;

const uint32_t temperatureInterval = 60000;

// =====================================
// ORIGINAL 8x8 FONT
// =====================================

const uint8_t font[11][8] = {
  // 0
  {0x3C, 0x66, 0xC3, 0xC3,
   0xC3, 0xC3, 0x66, 0x3C},

  // 1
  {0x18, 0x38, 0x18, 0x18,
   0x18, 0x18, 0x18, 0x7E},

  // 2
  {0x3C, 0x66, 0x06, 0x0C,
   0x18, 0x30, 0x60, 0x7E},

  // 3
  {0x3C, 0x66, 0x06, 0x1C,
   0x06, 0x06, 0x66, 0x3C},

  // 4
  {0x0C, 0x1C, 0x2C, 0x4C,
   0x8C, 0xFE, 0x0C, 0x0C},

  // 5
  {0x7E, 0x60, 0x60, 0x7C,
   0x06, 0x06, 0x66, 0x3C},

  // 6
  {0x1C, 0x30, 0x60, 0x7C,
   0x66, 0x66, 0x66, 0x3C},

  // 7
  {0x7E, 0x06, 0x0C, 0x18,
   0x18, 0x30, 0x30, 0x30},

  // 8
  {0x3C, 0x66, 0x66, 0x3C,
   0x66, 0x66, 0x66, 0x3C},

  // 9
  {0x3C, 0x66, 0x66, 0x66,
   0x3E, 0x06, 0x0C, 0x38},

  // Colon
  {0x00, 0x18, 0x18, 0x00,
   0x00, 0x18, 0x18, 0x00}
};

// =====================================
// LETTER FONT 5x7
// =====================================

// P
const uint8_t glyphP[7] = {
  0x1E, 0x11, 0x11, 0x1E,
  0x10, 0x10, 0x10
};

// L
const uint8_t glyphL[7] = {
  0x10, 0x10, 0x10, 0x10,
  0x10, 0x10, 0x1F
};

// O
const uint8_t glyphO[7] = {
  0x0E, 0x11, 0x11, 0x11,
  0x11, 0x11, 0x0E
};

// V
const uint8_t glyphV[7] = {
  0x11, 0x11, 0x11, 0x11,
  0x11, 0x0A, 0x04
};

// D
const uint8_t glyphD[7] = {
  0x1E, 0x11, 0x11, 0x11,
  0x11, 0x11, 0x1E
};

// I
const uint8_t glyphI[7] = {
  0x1F, 0x04, 0x04, 0x04,
  0x04, 0x04, 0x1F
};

// C
const uint8_t glyphC[7] = {
  0x0F, 0x10, 0x10, 0x10,
  0x10, 0x10, 0x0F
};

// =====================================
// DRAW ORIGINAL DIGITS
// =====================================

void drawToBuffer(uint8_t buffer[],
                  uint16_t x,
                  uint8_t character,
                  uint8_t sourceColumn,
                  uint8_t width)
{
  for (uint8_t row = 0; row < 8; row++)
  {
    for (uint8_t col = 0; col < width; col++)
    {
      uint8_t sourceBit =
        0x80 >> (sourceColumn + col);

      if ((x + col) < BUFFER_WIDTH &&
          (font[character][row] & sourceBit))
      {
        buffer[x + col] |= (1 << row);
      }
    }
  }
}

// =====================================
// DRAW LETTER
// =====================================

void drawLetter(uint8_t buffer[],
                uint16_t x,
                const uint8_t glyph[])
{
  for (uint8_t row = 0; row < 7; row++)
  {
    for (uint8_t col = 0; col < 5; col++)
    {
      if ((x + col) < BUFFER_WIDTH &&
          (glyph[row] & (0x10 >> col)))
      {
        buffer[x + col] |= (1 << row);
      }
    }
  }
}

// =====================================
// DRAW DEGREE SYMBOL
// =====================================

void drawDegree(uint8_t buffer[], uint16_t x)
{
  const uint8_t degree[4] = {
    0x06, 0x09, 0x09, 0x06
  };

  for (uint8_t row = 0; row < 4; row++)
  {
    for (uint8_t col = 0; col < 4; col++)
    {
      if ((degree[row] & (0x08 >> col)) &&
          (x + col) < BUFFER_WIDTH)
      {
        buffer[x + col] |= (1 << row);
      }
    }
  }
}

// =====================================
// DRAW MINUS SIGN
// =====================================

void drawMinus(uint8_t buffer[], uint16_t x)
{
  for (uint8_t col = 0; col < 3; col++)
  {
    if (x + col < BUFFER_WIDTH)
    {
      buffer[x + col] |= (1 << 3);
    }
  }
}

// =====================================
// DRAW ONE CLOCK
// =====================================

void drawClock(uint8_t buffer[],
               uint16_t offset,
               uint8_t hours,
               uint8_t minutes,
               uint8_t seconds)
{
  // HOURS - no leading zero

  if (hours >= 10)
  {
    drawToBuffer(buffer, offset + 1,
                 hours / 10, 0, 8);
  }

  drawToBuffer(buffer, offset + 10,
               hours % 10, 0, 8);

  // FIRST COLON

  drawToBuffer(buffer, offset + 20,
               10, 3, 2);

  // MINUTES

  drawToBuffer(buffer, offset + 24,
               minutes / 10, 0, 8);

  drawToBuffer(buffer, offset + 33,
               minutes % 10, 0, 8);

  // SECOND COLON

  drawToBuffer(buffer, offset + 43,
               10, 3, 2);

  // SECONDS

  drawToBuffer(buffer, offset + 47,
               seconds / 10, 0, 8);

  drawToBuffer(buffer, offset + 56,
               seconds % 10, 0, 8);
}

// =====================================
// DRAW PLOVDIV + TEMPERATURE
// =====================================

uint16_t drawTemperature(uint8_t buffer[])
{
  uint16_t x = DISPLAY_WIDTH + GROUP_GAP;

  // PLOVDIV

  drawLetter(buffer, x, glyphP);
  x += 7;

  drawLetter(buffer, x, glyphL);
  x += 7;

  drawLetter(buffer, x, glyphO);
  x += 7;

  drawLetter(buffer, x, glyphV);
  x += 7;

  drawLetter(buffer, x, glyphD);
  x += 7;

  drawLetter(buffer, x, glyphI);
  x += 7;

  drawLetter(buffer, x, glyphV);
  x += 7;

 // COLON - one pixel wide

  drawToBuffer(buffer, x, 10, 4, 1);
  x += 5;

  // Take a consistent snapshot of the latest temperature.

  int displayedTemperature;
  bool displayedTemperatureValid;

  portENTER_CRITICAL(&temperatureMux);
  displayedTemperature = temperatureC;
  displayedTemperatureValid = temperatureValid;
  portEXIT_CRITICAL(&temperatureMux);

  // TEMPERATURE VALUE

  if (displayedTemperatureValid)
  {
    char tempText[8];

    snprintf(tempText, sizeof(tempText),
             "%d", displayedTemperature);

    for (uint8_t i = 0; tempText[i] != '\0'; i++)
    {
      if (tempText[i] == '-')
      {
        drawMinus(buffer, x);
        x += 5;
      }
      else
      {
        drawToBuffer(buffer, x,
                     tempText[i] - '0', 0, 8);
        x += 9;
      }
    }
  }
  else
  {
    // Show -- when temperature is unavailable

    drawMinus(buffer, x);
    x += 5;

    drawMinus(buffer, x);
    x += 5;
  }

  // DEGREE SYMBOL

  drawDegree(buffer, x);
  x += 5;

  // C

  drawLetter(buffer, x, glyphC);
  x += 6;

  return x;
}

// =====================================
// GET TEMPERATURE FROM OPEN-METEO
// =====================================

bool updateTemperature()
{
  if (WiFi.status() != WL_CONNECTED)
  {
    return false;
  }

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  http.setTimeout(5000);

  if (!http.begin(client, weatherURL))
  {
    Serial.println("Weather connection failed!");
    return false;
  }

  int httpCode = http.GET();

  if (httpCode != HTTP_CODE_OK)
  {
    Serial.print("Weather HTTP error: ");
    Serial.println(httpCode);

    http.end();
    return false;
  }

  String payload = http.getString();
  http.end();

  // Locate actual current weather object

  int currentPosition = payload.indexOf("\"current\":");

  if (currentPosition < 0)
  {
    Serial.println("Current weather data not found!");
    return false;
  }

  // Search temperature only inside current

  int position = payload.indexOf(
    "\"temperature_2m\":",
    currentPosition
  );

  if (position < 0)
  {
    Serial.println("Temperature not found!");
    return false;
  }

  position += strlen("\"temperature_2m\":");

  String value = payload.substring(position);
  float temperature = value.toFloat();

  int newTemperature = (int)lroundf(temperature);

  portENTER_CRITICAL(&temperatureMux);
  temperatureC = newTemperature;
  temperatureValid = true;
  portEXIT_CRITICAL(&temperatureMux);

  Serial.print("Plovdiv temperature: ");
  Serial.print(newTemperature);
  Serial.println(" C");

  return true;
}

// =====================================
// BACKGROUND TEMPERATURE UPDATE TASK
// =====================================

void temperatureTask(void* parameter)
{
  for (;;)
  {
    // Wait for the configured update interval.
    vTaskDelay(pdMS_TO_TICKS(temperatureInterval));

    // The HTTPS request runs outside the display loop.
    // The scrolling animation therefore keeps running.
    updateTemperature();
  }
}

// =====================================
// DISPLAY CONTINUOUS SCROLL
// =====================================

void displayTime(uint8_t hours,
                 uint8_t minutes,
                 uint8_t seconds)
{
  static uint32_t lastScrollTime = 0;

  uint8_t buffer[BUFFER_WIDTH] = {0};

  // Draw clock

  drawClock(buffer, 0,
            hours, minutes, seconds);

  // Draw PLOVDIV and temperature

  messageWidth = drawTemperature(buffer);

  // Complete cycle including blank gap

  uint16_t cycleWidth = messageWidth + LOOP_GAP;

  // Update scroll position

  uint32_t currentMillis = millis();

  if (currentMillis - lastScrollTime >= scrollSpeed)
  {
    lastScrollTime = currentMillis;

    scrollPosition++;

    if (scrollPosition >= cycleWidth)
    {
      scrollPosition = 0;
    }
  }

  // Transfer scrolling image to MAX7219

  for (uint8_t devicePosition = 0;
       devicePosition < 8;
       devicePosition++)
  {
    uint8_t device = deviceMap[devicePosition];

    for (uint8_t row = 0; row < 8; row++)
    {
      uint8_t rowData = 0;

      for (uint8_t col = 0; col < 8; col++)
      {
        uint16_t screenColumn =
          devicePosition * 8 + col;

        uint16_t sourceColumn =
          (scrollPosition + screenColumn) % cycleWidth;

        if (sourceColumn < messageWidth)
        {
          if (buffer[sourceColumn] & (1 << row))
          {
            rowData |= (0x80 >> col);
          }
        }
      }

      mx.setRow(device, row, rowData);
    }
  }
}

// =====================================
// WIFI CONNECTION
// =====================================

void connectWiFi()
{
  Serial.println();
  Serial.println("Connecting to WiFi...");

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  while (WiFi.status() != WL_CONNECTED)
  {
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.println("WiFi connected!");

  Serial.print("IP address: ");
  Serial.println(WiFi.localIP());
}

// =====================================
// NTP SYNCHRONIZATION
// =====================================

void synchronizeTime()
{
  Serial.println("Synchronizing time...");

  configTzTime(
    timezone,
    ntpServer1,
    ntpServer2
  );

  struct tm timeInfo;

  if (getLocalTime(&timeInfo, 15000))
  {
    Serial.println("Time synchronized!");
  }
  else
  {
    Serial.println("NTP synchronization failed!");
  }
}

// =====================================
// SETUP
// =====================================

void setup()
{
  Serial.begin(115200);

  mx.begin();

  mx.control(MD_MAX72XX::INTENSITY, brightness);
  mx.control(MD_MAX72XX::UPDATE, MD_MAX72XX::ON);

  mx.clear();

  connectWiFi();
  synchronizeTime();

  // Initial temperature request

  updateTemperature();

  // Run all subsequent temperature requests in the background.
  xTaskCreate(
    temperatureTask,
    "TemperatureTask",
    8192,
    nullptr,
    1,
    nullptr
  );
}

// =====================================
// MAIN LOOP
// =====================================

void loop()
{
  static uint32_t lastWiFiCheck = 0;

  uint32_t currentMillis = millis();

  // WiFi check

  if (currentMillis - lastWiFiCheck >= 10000)
  {
    lastWiFiCheck = currentMillis;

    if (WiFi.status() != WL_CONNECTED)
    {
      Serial.println("WiFi disconnected!");
      WiFi.reconnect();
    }
  }

  // Read time and display

  struct tm timeInfo;

  if (getLocalTime(&timeInfo, 1000))
  {
    displayTime(
      timeInfo.tm_hour,
      timeInfo.tm_min,
      timeInfo.tm_sec
    );
  }
}
