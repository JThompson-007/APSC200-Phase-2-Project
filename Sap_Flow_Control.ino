#include <AM2302-Sensor.h>

AM2302::AM2302_Sensor am2302{12};          // temp sensor on pin 12

const unsigned long SENSOR_INTERVAL_MS = 2500;   // AM2302 needs >= 2 s
unsigned long lastSensorRead = 0;

// Returns temperature in °C, or NAN if the read failed
float readTemperature() {
  if (am2302.read() != 0) return NAN;      // 0 means success
  return am2302.get_Temperature();
}

void setup() {
  Serial.begin(9600);
  am2302.begin();
  delay(2000);                             // let the sensor settle
}

void loop() {
  if (millis() - lastSensorRead >= SENSOR_INTERVAL_MS) {
    lastSensorRead = millis();

    float t = readTemperature();
    if (isnan(t)) {
      Serial.println("temp read failed");
    } else {
      Serial.println(t);
    }
  }
}
