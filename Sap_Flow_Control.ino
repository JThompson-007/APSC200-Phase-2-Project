#include <Wire.h>
#include <AM2302-Sensor.h>
#include <Sparkfun_APDS9301_Library.h>
#include "sap_flow_table.h"
#include <Adafruit_NeoPixel.h>


const unsigned int TEMP_PIN = 8; // Temperature sensor uses digital pin 8


// Sensor timing variables
const unsigned long SENSOR_INTERVAL_MS = 2500;   // AM2302 needs >= 2 s
unsigned long lastSensorRead = 0;

// High and low temperature tracking variables - Rolling temperature window: one min/max pair per time slot
const byte NUM_BUCKETS = 24; // 24 buckets x 1 hour = 24 hour window
const unsigned long BUCKET_MS = 3600000UL; // 1 hour per bucket (1000*60*60ms/h)
float bucketLow[NUM_BUCKETS]; // low temp from each bucket
float bucketHigh[NUM_BUCKETS]; // high temp from each bucket
byte currentBucket = 0; // current bucket as an index
unsigned long bucketStart = 0; // when the current bucket began (time in milliseconds)
float lowTemp  =  1000;    // start absurdly high so any real reading beats it
float highTemp = -1000;    // start absurdly low so any real reading beats it
bool  haveRange = false;   // true once we've had at least one valid reading

// Light sensor and LED brightness constants
const long DARK_LUX     = 0;     // at or below this, LEDs are at max brightness
const long BRIGHT_LUX   = 500;   // at or above this, LEDs are at min brightness
const byte MAX_BRIGHT   = 255;
const byte MIN_BRIGHT   = 10;
byte ledBrightness = 0;  // the value the LEDs will use later (start on 0 by default)


// LED Animation
unsigned int stepMs = 0;   // animation step delay in ms, 0 = no animation
const byte LED_COUNT = 7; // LED count per strip
const byte NUM_STRIPS = 3; // Number of LED strips

// Pulse look: a bright head followed by a fading tail
const byte TAIL[]      = { 255, 90, 25 }; // intensity of head, then each trailing pixel falls off in brightness
const byte TAIL_LENGTH = sizeof(TAIL);
const byte SAP_COLOUR_R = 255, SAP_COLOUR_G = 140, SAP_COLOUR_B = 0; // orange

int pulsePos = 0;               // where the head of the pulse is
unsigned long lastStep = 0;     // animation timer (seperate from sensor timer)


// Create sensor objects
APDS9301 apds;
AM2302::AM2302_Sensor am2302{TEMP_PIN};

// Create LED light strip objects
Adafruit_NeoPixel strip1(LED_COUNT, 9,  NEO_GRB + NEO_KHZ800);
Adafruit_NeoPixel strip2(LED_COUNT, 10, NEO_GRB + NEO_KHZ800);
Adafruit_NeoPixel strip3(LED_COUNT, 11, NEO_GRB + NEO_KHZ800);
Adafruit_NeoPixel* strips[] = { &strip1, &strip2, &strip3 }; // Add to an array

// Returns temperature in °C, or NAN if the read failed
float readTemperature() {
  if (am2302.read() != 0) return NAN;      // 0 means success
  return am2302.get_Temperature();
} // end readTemperature


// Sets the high and low temperature for bucket i to unreasonably high/low values to "reset" it
void clearBucket(byte i) {
  bucketLow[i] = 1000;
  bucketHigh[i] = -1000;
} // end clearBucket

// Rebuild the overall low/high from all non-empty buckets (helper function for updateTempRange)
void recalcRange() {
  lowTemp = 1000;
  highTemp = -1000;

  // Standard algorithm to find the max and min values in arrays
  for (byte i = 0; i < NUM_BUCKETS; i++) {
    // Skip empty buckets 
    if (bucketLow[i] > bucketHigh[i]){
      continue;
    }
    if (bucketLow[i]  < lowTemp){
      lowTemp  = bucketLow[i];
    }  
    if (bucketHigh[i] > highTemp){
      highTemp = bucketHigh[i];
    } 
  }
  haveRange = (lowTemp <= highTemp); // false if every bucket is empty (recheck incase a sensor fails or something)
} // end recalcRange

void updateTempRange(float temp) {

  // If the current hour is over, move to the next bucket and wipe it
  while (millis() - bucketStart >= BUCKET_MS) {
    bucketStart += BUCKET_MS;
    currentBucket = (currentBucket + 1) % NUM_BUCKETS; // Wrap around back to 0 if at the final bucket
    clearBucket(currentBucket); // Clear old buckets when you reach that hour again

    recalcRange(); // The overall high/low may have expired with a new value, so recheck with all valid buckets 
  }

  // Record a valid reading in the current bucket
  if (!isnan(temp)) {
    if (temp < bucketLow[currentBucket]) {
      bucketLow[currentBucket]  = temp;
      if(temp < lowTemp){
        lowTemp = temp;
      }
    }
    if (temp > bucketHigh[currentBucket]){
      bucketHigh[currentBucket] = temp;
      if(temp > highTemp){
        highTemp = temp;
      }
    }
    haveRange = true;  
  }
} // end updateTempRange


// Convert a lux reading to an LED brightness (dark room = bright LEDs)
byte brightnessFromLux(float lux) {
  long lux_constrained = constrain((long)lux, DARK_LUX, BRIGHT_LUX);   // Keep lux value between the min and max allowed
  return map(lux_constrained, DARK_LUX, BRIGHT_LUX, MAX_BRIGHT, MIN_BRIGHT); // Map lowest light level to highest brightness
} // end brightnessFromLux

void drawPulse() {
  // Draw the pulse on all three LED strips
  for (byte s = 0; s < NUM_STRIPS; s++) {
    strips[s]->setBrightness(ledBrightness);   // light sensor sets overall brightness
    strips[s]->clear();                        // wipe the previous frame

    // If the step is 0, that means no flow so leave the lights off
    if (stepMs > 0) {
      for (byte t = 0; t < TAIL_LENGTH; t++) {
        int pixel = pulsePos - t; // the tail trails behind the head
        if (pixel < 0 || pixel >= LED_COUNT) continue;   // off the strip, skip

        // Set the colour based on constants and reduce brightness depending on position relative to head
        strips[s]->setPixelColor(pixel, strips[s]->Color(
          (uint16_t)SAP_COLOUR_R * TAIL[t] / 255,
          (uint16_t)SAP_COLOUR_G * TAIL[t] / 255,
          (uint16_t)SAP_COLOUR_B * TAIL[t] / 255));
      }
    }
    strips[s]->show(); // send the frame to the LEDs
  }
} // end drawPulse

// Simply advance the head of the pulse by 1, and wrap around if at the end
void advancePulse() {
  pulsePos++;
  if (pulsePos >= LED_COUNT + TAIL_LENGTH - 1) {
    pulsePos = 0;   // let the tail slide off first
  }
} // end advancePulse

void setup() {

  Serial.begin(9600);
  Wire.begin();

  // Light sensor set up
  apds.begin(0x39);
  apds.setGain(APDS9301::HIGH_GAIN);
  apds.setIntegrationTime(APDS9301::INT_TIME_402_MS);

  am2302.begin(); // Temp sensor setup
  
  // LED strips initiation
  for (byte s = 0; s < NUM_STRIPS; s++) {
    strips[s]->begin();
  }

  // Initialize all bucket highs and lows as empty to begin
  for (byte i = 0; i < NUM_BUCKETS; i++) {
    clearBucket(i);    
  }
  bucketStart = millis();

  delay(2000);
} // end setup

void loop() {

  // Read sensors every 2.5 seconds
  if (millis() - lastSensorRead >= SENSOR_INTERVAL_MS) {
    lastSensorRead = millis();

    // Update tempertaure, if needed
    float curr_temp = readTemperature();
    updateTempRange(curr_temp);

    if (haveRange){
      stepMs = getAnimationStep(lowTemp, highTemp) + 150;
    } 

    float lux = apds.readLuxLevel(); // Read light level
    ledBrightness = brightnessFromLux(lux); // Update LED brightness accordingly


    Serial.print("Temp: ");   Serial.print(curr_temp);
    Serial.print("  Low: ");  Serial.print(lowTemp);
    Serial.print("  High: "); Serial.print(highTemp);
    Serial.print("  Lux: ");  Serial.print(lux);
    Serial.print("  Brightness: "); Serial.print(ledBrightness);
    Serial.print("  Step Rate: "); Serial.println(stepMs);
  }

  // Animation timer: runs at the speed stepMs says
  unsigned long interval = (stepMs > 0) ? stepMs : 100; // when idle, just refresh slowly

  if (millis() - lastStep >= interval) {
    lastStep = millis(); // Reset since last cycle

    // Advance the pulse for existing flow
    if (stepMs > 0) {
      advancePulse(); 
    } else {
      pulsePos = 0; // restart from the bottom when flow is resuming after being off for a while
    }
    drawPulse(); // Display the new state of the LEDs
  }

} // end loop
