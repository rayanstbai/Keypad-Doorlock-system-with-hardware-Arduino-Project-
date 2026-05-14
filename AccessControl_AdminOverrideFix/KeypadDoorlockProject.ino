#include <Wire.h>
#include <RTClib.h>
#include <MFRC522.h>
#include <Keypad.h>
#include <LiquidCrystal_I2C.h>
#include <EEPROM.h>
#include <SPI.h>
#include <SD.h>

#define RELAY_PIN 7
#define SDA_PIN 10
#define RST_PIN 9
#define SD_CS_PIN 53

MFRC522 mfrc522(SDA_PIN, RST_PIN);
LiquidCrystal_I2C lcd(0x27, 16, 2);
RTC_DS3231 rtc;
bool sdCardAvailable = false;
bool systemLocked = false;
int blockedUserIndex = -1;

const byte ROWS = 4;
const byte COLS = 4;
char keys[ROWS][COLS] = {
  {'1','2','3','A'},
  {'4','5','6','B'},
  {'7','8','9','C'},
  {'*','0','#','D'}
};
byte rowPins[ROWS] = {33, 31, 29, 27};
byte colPins[COLS] = {26, 24, 22, 23};
Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);

#define MAX_USERS 50
#define MAX_ATTEMPTS 3
#define PASSWORD_LENGTH 4

struct User {
  byte uid[4];
  char name[16];
  char password[PASSWORD_LENGTH + 1];
  bool isBlocked;
  bool isInside;
};

User users[MAX_USERS];
int attemptCount = 0;
unsigned long doorUnlockTime = 0;

void showScanPrompt() {
  lcd.clear();
  lcd.print("Scan your card...");
}

void loadUsers() {
  for (int i = 0; i < MAX_USERS; i++) {
    EEPROM.get(i * sizeof(User), users[i]);
  }
}

void saveUser(int index) {
  EEPROM.put(index * sizeof(User), users[index]);
}

int findUserByUID(byte* uid) {
  for (int i = 0; i < MAX_USERS; i++) {
    if (memcmp(uid, users[i].uid, 4) == 0) {
      return i;
    }
  }
  return -1;
}

void getInput(char* buffer, const char* prompt) {
  lcd.clear();
  lcd.print(prompt);
  lcd.setCursor(0, 1);

  int index = 0;
  while (true) {
    char key = keypad.getKey();
    if (key) {
      if (key == '#') break;
      if (index < PASSWORD_LENGTH && isDigit(key)) {
        buffer[index++] = key;
        lcd.print('*');
      }
    }
  }
  buffer[index] = '\0';
}

bool validatePassword(int userIndex, const char* input) {
  return strcmp(users[userIndex].password, input) == 0;
}

void unlockDoor(const char* name) {
  digitalWrite(RELAY_PIN, HIGH);
  doorUnlockTime = millis();
  lcd.clear();
  lcd.print("Door is open, ");
  lcd.setCursor(0, 1);
  lcd.print(name);
  delay(3000);
}

void lockDoor() {
  digitalWrite(RELAY_PIN, LOW);
  lcd.clear();
  lcd.print("Door Locked");
  delay(1000);
}

void logEntryExit(User& user) {
  if (!sdCardAvailable) return;

  File logFile = SD.open("log.csv", FILE_WRITE);
  if (logFile) {
    DateTime now = rtc.now();
    logFile.print(user.name); logFile.print(",");

    const char* action = user.isInside ? "Exited" : "Entered";
    logFile.print(action); logFile.print(",");

    for (int i = 0; i < 4; i++) {
      logFile.print(user.uid[i], HEX);
      if (i < 3) logFile.print("-");
    }
    logFile.print(",");
    logFile.println(now.timestamp(DateTime::TIMESTAMP_FULL));
    logFile.close();
  }
}

void logBlockStatus(User& user, const char* action) {
  if (!sdCardAvailable) return;

  File logFile = SD.open("log.csv", FILE_WRITE);
  if (logFile) {
    DateTime now = rtc.now();
    logFile.print(user.name); logFile.print(",");
    logFile.print(action); logFile.print(",");

    for (int i = 0; i < 4; i++) {
      logFile.print(user.uid[i], HEX);
      if (i < 3) logFile.print("-");
    }

    logFile.print(",");
    logFile.println(now.timestamp(DateTime::TIMESTAMP_FULL));
    logFile.close();
  }
}

void blockUser(int index) {
  users[index].isBlocked = true;
  saveUser(index);
  logBlockStatus(users[index], "Blocked Door");
  systemLocked = true;
  blockedUserIndex = index;
  lcd.clear();
  lcd.print("Blocked: 3 wrong");
  delay(2000);
}

void resetUserBlock(int index) {
  users[index].isBlocked = false;
  attemptCount = 0;
  saveUser(index);
}

void adminOverride() {
  lcd.clear();
  lcd.print("Admin override");

  // Prompt for Admin password
  char password[PASSWORD_LENGTH + 1];
  getInput(password, "Enter password:");

  if (strcmp(password, "1234") != 0) {  // Change "1234" to your actual admin password
    lcd.clear();
    lcd.print("Incorrect password");
    delay(2000);
    showScanPrompt();  // Go back to scanning prompt
    return;
  }

  lcd.clear();
  lcd.print("Admin verified");
  delay(1000);
  lcd.clear();
  lcd.print("Door Unblocked!");
  delay(1000);  // Wait for a moment


  // Now check if the system is locked
  if (systemLocked && blockedUserIndex != -1) {
    // System is locked and there's a blocked user, let admin unblock
    User& blockedUser = users[blockedUserIndex];

    lcd.clear();
    lcd.print(blockedUser.name);
    lcd.setCursor(0, 1);
    lcd.print("UID:");
    for (int i = 0; i < 4; i++) {
      lcd.print(blockedUser.uid[i], HEX);
    }
    delay(3000);  // Show user details briefly

    lcd.clear();
    lcd.print("Unblock? # / *");
    char choice = 0;
    while (choice != '#' && choice != '*') {
      choice = keypad.getKey();
    }

    if (choice == '#') {
      resetUserBlock(blockedUserIndex);
      lcd.clear();
      lcd.print("User unblocked");
    } else {
      lcd.clear();
      lcd.print("User kept blocked");
    }
    logBlockStatus(users[0], "Unblocked Door"); // logs admin unblocking the door

    blockedUserIndex = -1;  // Reset blocked user index
    systemLocked = false;    // Unlock system
    delay(2000);  // Brief delay
  } else {
    // No system block, just grant admin access
    unlockDoor("Admin");
    delay(5000);  // Keep door unlocked briefly
    lockDoor();
  }

  showScanPrompt();
  mfrc522.PICC_HaltA();
  mfrc522.PCD_StopCrypto1();
}

void writeAdminToEEPROM() {
  User admin;
  admin.uid[0] = 0x3;
  admin.uid[1] = 0xA4;
  admin.uid[2] = 0x88;
  admin.uid[3] = 0x29;
  strcpy(admin.name, "Admin");
  strcpy(admin.password, "1234");
  admin.isBlocked = false;
  admin.isInside = false;
  EEPROM.put(0, admin);
}

/*
void registerManualUsers() {
  lcd.clear();
  lcd.print("Registering users");
  delay(2000);

  User user1;
  user1.uid[0] = 0x2A;
  user1.uid[1] = 0xB9;
  user1.uid[2] = 0x3F;
  user1.uid[3] = 0x76;
  strcpy(user1.name, "John");
  strcpy(user1.password, "0000");
  user1.isBlocked = false;
  user1.isInside = false;
  EEPROM.put(1 * sizeof(User), user1);

  User user2;
  user2.uid[0] = 0x33;
  user2.uid[1] = 0x88;
  user2.uid[2] = 0x05;
  user2.uid[3] = 0x2D;
  strcpy(user2.name, "Alice");
  strcpy(user2.password, "5555");
  user2.isBlocked = false;
  user2.isInside = false;
  EEPROM.put(2 * sizeof(User), user2);

  lcd.clear();
  lcd.print("Users registered");
  delay(2000);
}
*/

/*
void manualUnblockAlice() {
  User temp;
  EEPROM.get(2 * sizeof(User), temp);
  temp.isBlocked = false;
  EEPROM.put(2 * sizeof(User), temp);
}
*/

void setup() {
  Serial.begin(9600);
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);

  lcd.init();
  lcd.backlight();
  showScanPrompt();

  SPI.begin();
  mfrc522.PCD_Init();
  rtc.begin();

  // writeAdminToEEPROM(); // Uncomment once to save admin
  // registerManualUsers(); // Optional for testing
  // manualUnblockAlice(); // to manually unblock Alice
  loadUsers();

  if (!SD.begin(SD_CS_PIN)) {
    lcd.clear();
    lcd.print("SD init failed");
    delay(2000);
    sdCardAvailable = false;
  } else {
    sdCardAvailable = true;
  }

  showScanPrompt();
  delay(2000);
}

void loop() {
  if (!mfrc522.PICC_IsNewCardPresent() || !mfrc522.PICC_ReadCardSerial()) return;

  byte* uid = mfrc522.uid.uidByte;
  int userIndex = findUserByUID(uid);

  if (userIndex == -1) {
    lcd.clear();
    lcd.print("Card not found");
    delay(2000);
    showScanPrompt();
    return;
  }

  User& user = users[userIndex];

  if (systemLocked && userIndex != 0) {
    lcd.clear();
    lcd.print("Door is blocked");
    delay(2000);
    showScanPrompt();
    return;
  }

  if (user.isBlocked) {
    lcd.clear();
    if (userIndex == 0) {
      lcd.print("Admin override");
      delay(1500);
      adminOverride();
    } 
    else {
      lcd.print("Card is blocked");
      delay(2000);
      showScanPrompt();
    }
    return;
  }
  
  if (systemLocked && userIndex == 0) {
    adminOverride();
    return;
  }
  lcd.clear();
  lcd.print("Hello ");
  lcd.print(user.name);
  delay(1000);


  while (attemptCount < MAX_ATTEMPTS) {
    char input[PASSWORD_LENGTH + 1];
    getInput(input, "Enter password:");

    if (validatePassword(userIndex, input)) {
      attemptCount = 0;
      unlockDoor(user.name);
      logEntryExit(user); // <-- NO "Entered" manually
      user.isInside = !user.isInside; // <-- TOGGLE Entry/Exit status
      saveUser(userIndex); // <-- Save updated isInside to EEPROM
      break;
    } else {
      attemptCount++;
      lcd.clear();
      lcd.print("Wrong password");
      lcd.setCursor(0, 1);
      lcd.print("Tries: ");
      lcd.print(attemptCount);
      delay(2000);
    }

    if (attemptCount >= MAX_ATTEMPTS) {
      blockUser(userIndex);
      showScanPrompt();
      return;
    }
  }

  while (digitalRead(RELAY_PIN) == HIGH) {
    if (millis() - doorUnlockTime > 5000) {
      delay(1000);
      lockDoor();
      showScanPrompt();
      break;
    }
  }

  mfrc522.PICC_HaltA();
  mfrc522.PCD_StopCrypto1();
}
