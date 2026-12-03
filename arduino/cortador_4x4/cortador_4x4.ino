// FlySky iBUS -> four-wheel mower bridge for Arduino Mega 2560.
//
// Reads the FlySky receiver over iBUS and drives two pairs of hoverboard
// boards with the same speed and steering command:
//   rear axle:  SXT_V33 pair (layout 2.1.8), already working
//   front axle: XDL-V1.6 pair
// The rear master runs a "master Uart" firmware from
// https://github.com/RoboDurden/Hoverboard-Firmware-Hack-Gen2.x
// The front pair runs its own firmware, which speaks the same command frame.
//
// The front boards work at 3.3 V and the Mega at 5 V. The front command pin
// therefore never drives the wire high: it only pulls it to ground or lets go,
// and the pull-up inside the front board brings it back to 3.3 V. No level
// shifter or resistor is needed, and the wire must not get any pull-up to 5 V.
//
// Wiring:
//   Receiver iBUS (SERVO port) signal -> Mega pin 19 (RX1)
//   Receiver VCC / GND                -> Mega 5V / GND
//   Mega pin 16 (TX2)                 -> rear master RX
//   Mega pin 17 (RX2)                 <- rear master TX, optional (telemetry)
//   Mega pin 14                       -> front master serial pad (open drain, see above)
//   Mega GND                          -> GND of both masters
//
// Radio: CH1 = steering, CH2 = speed, CH5 = arm switch (assign SwA to CH5),
// CH6 = top speed knob (assign VrA to CH6).
// Set the radio failsafe so that CH5 goes low when the link is lost.

// ---------------------------------------------------------------- settings

// Top speed is set by a knob on the radio (VrA on CH6): fully down gives
// SPEED_LIMIT_MIN at full stick, fully up gives SPEED_LIMIT_MAX.
const bool USE_LIMIT_KNOB = true;       // false = always SPEED_LIMIT_FIXED
const int16_t SPEED_LIMIT_MIN = 150;
const int16_t SPEED_LIMIT_MAX = 1000;   // 1000 is full motor power
const int16_t SPEED_LIMIT_FIXED = 300;
const int16_t STEER_PERCENT = 50;       // steering limit as a share of the speed limit
const int16_t STEER_LIMIT_MAX = 300;    // steering never goes above this
const int16_t RAMP_PER_TICK = 20;    // max change of speed/steer per SEND_MILLIS
const bool INVERT_SPEED = false;     // flip if forward stick drives backwards
const bool INVERT_STEER = false;     // flip if the board turns the wrong way

const bool FRONT_ENABLED = true;         // false = nothing is sent to the front pair
const bool FRONT_INVERT_SPEED = false;   // flip if the front wheels turn against the rear ones
const bool FRONT_INVERT_STEER = false;   // flip if the front axle steers against the rear one

const uint8_t CH_STEER = 0;          // CH1, zero-based index
const uint8_t CH_SPEED = 1;          // CH2
const uint8_t CH_ARM = 4;            // CH5
const uint8_t CH_LIMIT = 5;          // CH6, top speed knob
const bool USE_ARM_SWITCH = true;    // false = always armed while the link is up

const uint16_t STICK_CENTER = 1500;
const uint16_t STICK_RANGE = 500;    // 1000..2000
const uint16_t STICK_DEADBAND = 30;
const uint16_t ARM_THRESHOLD = 1700;

const unsigned long SEND_MILLIS = 50;        // command period, as in the upstream example
const unsigned long LINK_TIMEOUT_MS = 200;   // no valid iBUS frame for this long = stop
const unsigned long LOG_MILLIS = 100;
const uint8_t LOG_CHANNELS = 10;             // channels printed on the debug port

#define DebugSerial Serial     // USB
#define IbusSerial Serial1     // RX1 = pin 19
#define RearSerial Serial2     // TX2 = pin 16, RX2 = pin 17

const unsigned long REAR_BAUD = 19200;    // default of the prebuilt firmware
const unsigned long FRONT_BAUD = 4800;    // slow: the wire rises only through the pull-up of the front board

// ------------------------------------------------------------------ types
// Kept above the first function: the Arduino build declares every function
// right before it, so the types they use must already exist there.

struct __attribute__((packed)) HoverCommand {
  uint8_t start;          // '/'
  int16_t speed;
  int16_t steer;
  uint8_t stateMaster;    // 32 = battery level on the 3 LEDs
  uint8_t stateSlave;
  uint16_t checksum;
};

struct __attribute__((packed)) HoverFeedback {
  uint16_t start;         // 0xABCD
  int16_t speedLeft;      // 100 * km/h
  int16_t speedRight;
  uint16_t volt;          // 100 * V
  int16_t ampLeft;        // 100 * A
  int16_t ampRight;
  int32_t odomLeft;
  int32_t odomRight;
  uint16_t checksum;
};

// One serial link to a master board, with its own telemetry parser.
struct HoverLink {
  HardwareSerial *port;
  uint8_t buffer[sizeof(HoverFeedback)];
  uint8_t index;
  HoverFeedback feedback;
  bool hasFeedback;
};

// ------------------------------------------------------------------- iBUS

const uint8_t IBUS_FRAME_LEN = 32;
const uint8_t IBUS_CHANNELS = 14;

uint8_t ibusBuffer[IBUS_FRAME_LEN];
uint8_t ibusIndex = 0;
uint16_t channels[IBUS_CHANNELS];
unsigned long lastFrameMillis = 0;
bool everReceivedFrame = false;

// Feeds one byte into the iBUS parser. Returns true when a valid frame was decoded.
bool ibusFeed(uint8_t value) {
  if (ibusIndex == 0 && value != 0x20) return false;   // frame length byte
  if (ibusIndex == 1 && value != 0x40) {               // channel data command
    ibusIndex = 0;
    return false;
  }
  ibusBuffer[ibusIndex++] = value;
  if (ibusIndex < IBUS_FRAME_LEN) return false;
  ibusIndex = 0;

  uint16_t checksum = 0xFFFF;
  for (uint8_t i = 0; i < IBUS_FRAME_LEN - 2; i++) checksum -= ibusBuffer[i];
  uint16_t received = ibusBuffer[30] | ((uint16_t)ibusBuffer[31] << 8);
  if (checksum != received) return false;

  for (uint8_t i = 0; i < IBUS_CHANNELS; i++) {
    channels[i] = ibusBuffer[2 + i * 2] | ((uint16_t)ibusBuffer[3 + i * 2] << 8);
  }
  return true;
}

// ------------------------------------------------- hoverboard UART protocol
// Matches hoverserial.h v20250813 of the upstream project (REMOTE_UART).

uint16_t crc16(const uint8_t *data, int count) {
  uint16_t crc = 0;
  while (--count >= 0) {
    crc ^= (uint16_t)(*data++) << 8;
    for (uint8_t i = 0; i < 8; i++) {
      crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : (crc << 1);
    }
  }
  return crc;
}

HoverLink rearLink = { &RearSerial };

HoverCommand hoverCommand(int16_t speed, int16_t steer) {
  HoverCommand command;
  command.start = '/';
  command.speed = speed;
  command.steer = steer;
  command.stateMaster = 32;
  command.stateSlave = 0;
  command.checksum = crc16((const uint8_t *)&command, sizeof(command) - 2);
  return command;
}

void hoverSend(HoverLink &link, int16_t speed, int16_t steer) {
  HoverCommand command = hoverCommand(speed, steer);
  link.port->write((const uint8_t *)&command, sizeof(command));
}

// ------------------------------------------- front command, open drain
// Pin 14 is PJ1. Its output latch stays at 0 for good; only the direction bit
// changes: output = wire to ground (bit 0), input = wire released (bit 1).
// Timer 4 fires once per bit.

volatile uint8_t frontBytes[sizeof(HoverCommand)];
volatile uint8_t frontByteIndex = sizeof(HoverCommand);   // past the end = idle
volatile uint8_t frontBitIndex = 0;                        // 0 start, 1..8 data, 9 stop

ISR(TIMER4_COMPA_vect) {
  if (frontByteIndex >= sizeof(HoverCommand)) {
    DDRJ &= ~_BV(PJ1);
    TIMSK4 = 0;
    return;
  }
  uint8_t bit = frontBitIndex;
  bool released = bit == 9 || (bit != 0 && ((frontBytes[frontByteIndex] >> (bit - 1)) & 1));
  if (released) DDRJ &= ~_BV(PJ1);
  else DDRJ |= _BV(PJ1);
  if (++bit > 9) {
    bit = 0;
    frontByteIndex++;
  }
  frontBitIndex = bit;
}

void frontBegin() {
  PORTJ &= ~_BV(PJ1);   // never drives high, and no pull-up to 5 V
  DDRJ &= ~_BV(PJ1);
  TCCR4A = 0;
  TCCR4B = _BV(WGM42) | _BV(CS40);              // CTC, no prescaler
  OCR4A = (uint16_t)(F_CPU / FRONT_BAUD) - 1;
  TIMSK4 = 0;
}

void frontSend(int16_t speed, int16_t steer) {
  if (TIMSK4 != 0) return;                      // previous frame still going out
  HoverCommand command = hoverCommand(speed, steer);
  memcpy((void *)frontBytes, &command, sizeof(command));
  frontBitIndex = 0;
  frontByteIndex = 0;
  TCNT4 = 0;
  TIFR4 = _BV(OCF4A);
  TIMSK4 = _BV(OCIE4A);
}

void hoverReceive(HoverLink &link) {
  while (link.port->available()) {
    uint8_t value = link.port->read();
    if (link.index == 0 && value != 0xCD) continue;   // low byte of 0xABCD
    if (link.index == 1 && value != 0xAB) {
      link.index = (value == 0xCD) ? 1 : 0;
      continue;
    }
    link.buffer[link.index++] = value;
    if (link.index < sizeof(HoverFeedback)) continue;
    link.index = 0;

    HoverFeedback candidate;
    memcpy(&candidate, link.buffer, sizeof(candidate));
    if (crc16(link.buffer, sizeof(candidate) - 2) == candidate.checksum) {
      link.feedback = candidate;
      link.hasFeedback = true;
    }
  }
}

void printVolts(const HoverLink &link) {
  if (link.hasFeedback) DebugSerial.print(link.feedback.volt / 100.0);
  else DebugSerial.print(F("--"));
}

// ---------------------------------------------------------------- control

bool armed = false;
int16_t currentSpeed = 0;
int16_t currentSteer = 0;
int16_t speedLimit = SPEED_LIMIT_MIN;
unsigned long lastSendMillis = 0;
unsigned long lastLogMillis = 0;

// Converts a 1000..2000 stick value into -limit..+limit with a center deadband.
int16_t stickToCommand(uint16_t stick, int16_t limit, bool invert) {
  int16_t offset = (int16_t)constrain(stick, 1000, 2000) - (int16_t)STICK_CENTER;
  if (abs(offset) <= (int16_t)STICK_DEADBAND) return 0;
  offset += (offset > 0) ? -(int16_t)STICK_DEADBAND : (int16_t)STICK_DEADBAND;
  long scaled = (long)offset * limit / (long)(STICK_RANGE - STICK_DEADBAND);
  scaled = constrain(scaled, -(long)limit, (long)limit);
  return invert ? -(int16_t)scaled : (int16_t)scaled;
}

// Speed command at full stick, from the knob. A missing or out-of-range knob
// value falls back to the minimum.
int16_t speedLimitFromKnob(uint16_t knob) {
  if (!USE_LIMIT_KNOB) return SPEED_LIMIT_FIXED;
  if (knob < 900 || knob > 2100) return SPEED_LIMIT_MIN;
  long position = constrain((long)knob, 1000L, 2000L) - 1000L;
  return SPEED_LIMIT_MIN + (int16_t)(position * (SPEED_LIMIT_MAX - SPEED_LIMIT_MIN) / 1000L);
}

int16_t ramp(int16_t current, int16_t target) {
  if (target > current + RAMP_PER_TICK) return current + RAMP_PER_TICK;
  if (target < current - RAMP_PER_TICK) return current - RAMP_PER_TICK;
  return target;
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  DebugSerial.begin(115200);
  IbusSerial.begin(115200);
  RearSerial.begin(REAR_BAUD);
  if (FRONT_ENABLED) frontBegin();
  DebugSerial.println(F("FlySky iBUS -> four-wheel mower bridge"));
}

void loop() {
  unsigned long now = millis();

  while (IbusSerial.available()) {
    if (ibusFeed(IbusSerial.read())) {
      lastFrameMillis = now;
      everReceivedFrame = true;
    }
  }
  hoverReceive(rearLink);

  if (now - lastSendMillis < SEND_MILLIS) return;
  lastSendMillis = now;

  bool linkUp = everReceivedFrame && (now - lastFrameMillis <= LINK_TIMEOUT_MS);
  int16_t targetSpeed = 0;
  int16_t targetSteer = 0;

  if (linkUp) {
    speedLimit = speedLimitFromKnob(channels[CH_LIMIT]);
    int16_t steerLimit = min((int16_t)((long)speedLimit * STEER_PERCENT / 100), STEER_LIMIT_MAX);
    targetSpeed = stickToCommand(channels[CH_SPEED], speedLimit, INVERT_SPEED);
    targetSteer = stickToCommand(channels[CH_STEER], steerLimit, INVERT_STEER);
    bool armRequested = !USE_ARM_SWITCH || channels[CH_ARM] > ARM_THRESHOLD;

    if (!armRequested) {
      armed = false;
    } else if (!armed && targetSpeed == 0 && targetSteer == 0) {
      armed = true;   // only arms with the stick centered
    }
  } else {
    armed = false;
  }

  if (armed) {
    currentSpeed = ramp(currentSpeed, targetSpeed);
    currentSteer = ramp(currentSteer, targetSteer);
  } else {
    currentSpeed = 0;   // stop immediately, no ramp
    currentSteer = 0;
  }

  hoverSend(rearLink, currentSpeed, currentSteer);
  if (FRONT_ENABLED) {
    frontSend(FRONT_INVERT_SPEED ? -currentSpeed : currentSpeed,
              FRONT_INVERT_STEER ? -currentSteer : currentSteer);
  }
  digitalWrite(LED_BUILTIN, armed ? HIGH : LOW);

  if (now - lastLogMillis >= LOG_MILLIS) {
    lastLogMillis = now;
    // One line per sample, parsed by tools/monitor.html:
    // L=<link> A=<armed> CH=<10 channels> SPD=<speed> STR=<steer> BAT=<rear volts or -->
    // LIM=<speed limit> BATF=-- (the front pair does not report yet)
    DebugSerial.print(F("L=")); DebugSerial.print(linkUp ? 1 : 0);
    DebugSerial.print(F(" A=")); DebugSerial.print(armed ? 1 : 0);
    DebugSerial.print(F(" CH="));
    for (uint8_t i = 0; i < LOG_CHANNELS; i++) {
      if (i > 0) DebugSerial.print(',');
      DebugSerial.print(channels[i]);
    }
    DebugSerial.print(F(" SPD=")); DebugSerial.print(currentSpeed);
    DebugSerial.print(F(" STR=")); DebugSerial.print(currentSteer);
    DebugSerial.print(F(" BAT="));
    printVolts(rearLink);
    DebugSerial.print(F(" LIM=")); DebugSerial.print(speedLimit);
    DebugSerial.print(F(" BATF="));
    DebugSerial.print(F("--"));
    DebugSerial.println();
  }
}
