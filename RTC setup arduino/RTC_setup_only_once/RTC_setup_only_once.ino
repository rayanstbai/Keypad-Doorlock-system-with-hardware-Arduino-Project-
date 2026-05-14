#include <Wire.h>
#include <RTClib.h>

RTC_DS3231 rtc;

void setup() {
  Serial.begin(9600);
  if (!rtc.begin()) {
    Serial.println("Couldn't find RTC");
    while (1);
  }
  
  // Uncomment this line **ONLY ONCE** to set the RTC to the time when compiled:
  // rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  
  Serial.println("RTC time set!");
}

void loop() {
}

