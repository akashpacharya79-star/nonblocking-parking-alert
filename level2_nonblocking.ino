/*
  Parking Distance Alert - Level 2: timers and non-blocking code
  Board: Arduino Uno

  What is different from Level 1:
    - No delay(), no delayMicroseconds(), no pulseIn() anywhere.
    - Timer1 fires an interrupt every 1 ms and gives the program a tick counter.
    - The ECHO pin is read by an external interrupt (D2), so loop() never waits for the sensor.
    - Three jobs run at different rates from the same loop:
        sensor trigger   every 60 ms
        status LED blink every 500 ms
        buzzer beeps     every 80..600 ms (depends on distance)
      plus a Serial report once per second.
    - loop() measures its own longest pass (max_loop_us) to prove it never blocks.

  Wiring: HC-SR04 VCC->5V, GND->GND, TRIG->D7, ECHO->D2
          Buzzer + -> D8, Buzzer - -> GND
          LED -> 220 ohm -> D13, LED cathode -> GND
*/

// ---------- pins ----------
const uint8_t TRIG_PIN   = 7;
const uint8_t ECHO_PIN   = 2;    // must be D2 or D3 for attachInterrupt() on the Uno
const uint8_t BUZZER_PIN = 8;
const uint8_t LED_PIN    = 13;

// ---------- timing settings ----------
const uint32_t SENSOR_PERIOD_MS = 60;    // HC-SR04 needs ~60 ms between pings
const uint32_t BLINK_PERIOD_MS  = 500;
const uint32_t REPORT_PERIOD_MS = 1000;
const uint32_t ECHO_TIMEOUT_MS  = 30;    // no echo in 30 ms -> out of range
const uint32_t TRIG_PULSE_US    = 10;    // trigger pulse width

// ---------- buzzer behaviour (same as Level 1) ----------
const int FAR_CM  = 100;
const int NEAR_CM = 10;
const uint32_t SLOW_BEEP_MS = 600;
const uint32_t FAST_BEEP_MS = 80;
const unsigned int BEEP_HZ = 2000;
const unsigned int BEEP_LEN_MS = 40;

// ---------- values shared with interrupts (must be volatile) ----------
volatile uint32_t tickMs = 0;          // incremented by Timer1 every 1 ms
volatile uint32_t echoStartUs = 0;     // set by echo ISR on rising edge
volatile uint32_t echoWidthUs = 0;     // set by echo ISR on falling edge
volatile bool     newEcho = false;     // tells loop() a pulse was measured

// ---------- normal variables (only used in loop) ----------
enum SensorState { IDLE, TRIG_HIGH, WAIT_ECHO };
SensorState sensorState = IDLE;
uint32_t trigStartUs = 0;
uint32_t waitStartMs = 0;

float distanceCm = -1;                 // -1 = nothing in range

uint32_t lastSensor = 0, lastBlink = 0, lastReport = 0, lastBeep = 0;
uint32_t maxLoopUs = 0;

// ---------- interrupts ----------
ISR(TIMER1_COMPA_vect) {
  tickMs++;                            // keep ISRs tiny: just count
}

void echoISR() {
  if (digitalRead(ECHO_PIN) == HIGH) {
    echoStartUs = micros();            // echo pulse started
  } else {
    echoWidthUs = micros() - echoStartUs;  // echo pulse ended
    newEcho = true;
  }
}

// ---------- helpers ----------
void setupTimer1() {
  // Timer1 in CTC mode: 16 MHz / 64 = 250 kHz -> 250 counts = 1 ms
  noInterrupts();
  TCCR1A = 0;
  TCCR1B = 0;
  TCNT1  = 0;
  OCR1A  = 249;                        // 0..249 = 250 counts
  TCCR1B |= (1 << WGM12);              // CTC mode
  TCCR1B |= (1 << CS11) | (1 << CS10); // prescaler 64
  TIMSK1 |= (1 << OCIE1A);             // enable compare-match interrupt
  interrupts();
}

uint32_t nowMs() {
  uint32_t t;
  noInterrupts();                      // 32-bit read is not atomic on an 8-bit CPU
  t = tickMs;
  interrupts();
  return t;
}

// Returns true when a task is due. Advances by the period (not to "now")
// so the rate does not drift even if one pass of loop() is a little late.
bool due(uint32_t now, uint32_t &last, uint32_t period) {
  if (now - last >= period) {
    last += period;
    return true;
  }
  return false;
}

// Turns a distance into a readable status for the Serial Monitor
const char* zoneName(float cm) {
  if (cm < 0 || cm > FAR_CM) return "OUT OF RANGE";
  if (cm <= NEAR_CM)         return "TOO CLOSE";
  if (cm <= 50)              return "NEAR";
  return "IN RANGE (far)";
}

// ---------- setup ----------
void setup() {
  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(TRIG_PIN, LOW);

  Serial.begin(9600);
  setupTimer1();
  attachInterrupt(digitalPinToInterrupt(ECHO_PIN), echoISR, CHANGE);
}

// ---------- main loop ----------
void loop() {
  uint32_t loopStartUs = micros();
  uint32_t now = nowMs();

  // Task 1: start a distance measurement every 60 ms (only if the last one is finished)
  if (due(now, lastSensor, SENSOR_PERIOD_MS) && sensorState == IDLE) {
    newEcho = false;
    digitalWrite(TRIG_PIN, HIGH);
    trigStartUs = micros();
    sensorState = TRIG_HIGH;
  }

  // Sensor state machine: no waiting, each pass just checks the state
  if (sensorState == TRIG_HIGH && (micros() - trigStartUs) >= TRIG_PULSE_US) {
    digitalWrite(TRIG_PIN, LOW);       // 10 us trigger pulse finished
    waitStartMs = now;
    sensorState = WAIT_ECHO;
  } else if (sensorState == WAIT_ECHO) {
    if (newEcho) {
      noInterrupts();
      uint32_t width = echoWidthUs;
      newEcho = false;
      interrupts();
      if (width >= 100 && width <= 30000) {
        distanceCm = width * 0.0343f / 2.0f;   // sound speed, there and back
      } else {
        distanceCm = -1;
      }
      sensorState = IDLE;
    } else if (now - waitStartMs > ECHO_TIMEOUT_MS) {
      distanceCm = -1;                 // no echo: out of range
      sensorState = IDLE;
    }
  }

  // Task 2: blink the status LED every 500 ms (shows the loop is alive)
  if (due(now, lastBlink, BLINK_PERIOD_MS)) {
    digitalWrite(LED_PIN, !digitalRead(LED_PIN));
  }

  // Task 3: buzzer, rate depends on distance
  if (distanceCm < 0 || distanceCm > FAR_CM) {
    noTone(BUZZER_PIN);
  } else if (distanceCm <= NEAR_CM) {
    tone(BUZZER_PIN, BEEP_HZ);
  } else {
    uint32_t period = map((long)distanceCm, NEAR_CM, FAR_CM, FAST_BEEP_MS, SLOW_BEEP_MS);
    if (now - lastBeep >= period) {
      lastBeep = now;
      tone(BUZZER_PIN, BEEP_HZ, BEEP_LEN_MS);  // non-blocking beep
    }
  }

  // Task 4: report once per second (also prints the longest loop pass)
  if (due(now, lastReport, REPORT_PERIOD_MS)) {
    Serial.print(F("distance_cm="));
    if (distanceCm < 0) Serial.print(F("--"));
    else Serial.print(distanceCm, 1);
    Serial.print(F("  status="));
    Serial.print(zoneName(distanceCm));
    Serial.print(F("  max_loop_us="));
    Serial.println(maxLoopUs);
    maxLoopUs = 0;
  }

  // Measure how long this pass of loop() took
  uint32_t loopUs = micros() - loopStartUs;
  if (loopUs > maxLoopUs) maxLoopUs = loopUs;
}
