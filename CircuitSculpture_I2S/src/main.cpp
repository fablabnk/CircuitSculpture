// ...existing code...
#include <Arduino.h>
#include <I2S.h>
#include <Adafruit_NeoPixel.h>

// I2S instance - using the pins we discussed earlier
I2S i2s(OUTPUT);
Adafruit_NeoPixel pixel(1, 16, NEO_GRB + NEO_KHZ800);

// --- Mario Theme ---
float melody[] = {659.25, 659.25, 0, 659.25, 0, 523.25, 659.25, 0, 783.99, 0, 392.00, 0};
int noteIdx = 0;
int oct = 0;
unsigned long lastT = 0;

// --- Synth Engine ---
float phase = 0;
float freq = 0;
float env = 0;

// --- Delay Line (Reverb Effect) ---
#define DELAY_SIZE 8000 
int16_t delayBuffer[DELAY_SIZE];
int delayPtr = 0;
float feedback = 0.4f; 
// Diagnostics
unsigned long samplesWritten = 0;
unsigned long lastDebug = 0;
// Quick test: set to 1 to output a loud square test tone instead of the synth.
// Set to 0 to run the synth/music engine.
#define TEST_SQUARE_TONE 0

// Volume control (0-100)
// Adjust this value to change overall output level without recompiling other logic.
// Example: set to 50 for half volume.
int volumePercent = 200;

// --- User IO (new) ---
const int BUTTON_PIN = 0;   // GP0, button to ground (INPUT_PULLUP)
const int POT_PIN    = 26;  // GP26 ADC pin for potentiometer

// Button state/debounce / behavior:
// short press -> toggle sound on/off
// long press (>= 800 ms) -> reset sequence to start (an "original" activator)
bool soundEnabled = true;
int lastButtonRaw = HIGH;
unsigned long buttonLastDebounce = 0;
bool buttonPressed = false;
unsigned long buttonPressTime = 0;
const unsigned long debounceMs = 50;
const unsigned long longPressMs = 800;
// ...existing code...
void setup() {
    pixel.begin();
    // Serial for diagnostics
    Serial.begin(115200);
    delay(50);
    Serial.println("startup: begin");
    
    // 1. Pin configuration: remap I2S to the pins you exposed on the RP2040-Zero.
    // Earle Philhower's RP2040 core routes I2S via PIO and exposes pin-remap
    // helpers. Set BCLK and DATA to the pins you measured/wired. LRCK/WS is
    // often derived or can be left to the default in many PIO implementations.
    i2s.setBCLK(3);
    // LRCK/WS is implicitly the pin after BLCK (so pin 4)
    i2s.setDATA(5);

    // 2. Initialize I2S at 44.1kHz, 16-bit
    if (!i2s.begin(44100)) {
        Serial.println("I2S.begin() failed — halting");
        while(1); // Halt if I2S fails
    } else {
        Serial.println("I2S.begin() OK");
    }
    
    for(int i=0; i<DELAY_SIZE; i++) delayBuffer[i] = 0;

    // Setup user IO
    pinMode(BUTTON_PIN, INPUT_PULLUP);
    // On RP2040 Arduino core ADC resolution is 12-bit by default but set explicitly if available:
    #if defined(analogReadResolution)
    analogReadResolution(12);
    #endif
    // initial pixel to indicate play state
    pixel.setPixelColor(0, pixel.Color(0, soundEnabled ? 150 : 0, 0));
    pixel.show();
}
// ...existing code...
void loop() {
    unsigned long now = millis();

    // Read button (debounced) and handle short/long press behaviors
    int raw = digitalRead(BUTTON_PIN);
    if (raw != lastButtonRaw) {
        buttonLastDebounce = now;
    }
    if ((now - buttonLastDebounce) > debounceMs) {
        if (raw == LOW && !buttonPressed) {
            // press started
            buttonPressed = true;
            buttonPressTime = now;
        } else if (raw == HIGH && buttonPressed) {
            // released
            unsigned long pressDuration = now - buttonPressTime;
            buttonPressed = false;
            if (pressDuration >= longPressMs) {
                // long press: reset the sequence and enable sound
                noteIdx = 0;
                oct = 0;
                soundEnabled = true;
                // quick visual feedback
                pixel.setPixelColor(0, pixel.Color(0,0,150));
                pixel.show();
                delay(120);
            } else {
                // short press: toggle sound on/off
                soundEnabled = !soundEnabled;
            }
        }
    }
    lastButtonRaw = raw;

    // Read potentiometer and compute a continuous pitch multiplier
    // potNorm in [0..1], map to exponent range [-2 .. +3] -> multiplier 2^(-2)=0.25 .. 2^3=8.0
    int potRaw = analogRead(POT_PIN);
    float potNorm = potRaw / 4095.0f;
    float potMultiplier = powf(2.0f, potNorm * 5.0f - 2.0f);

#if TEST_SQUARE_TONE
    // Produce a loud square wave at 440 Hz (for quick audible test)
    static unsigned long sampleIndex = 0;
    const float testFreq = 440.0f;
    const int sampleRate = 44100;
    const unsigned int samplesPerCycle = (unsigned int)(sampleRate / testFreq);

    int space = i2s.availableForWrite();
    if (space > 0) {
        for (int i = 0; i < space; i++) {
            int16_t sample = ( (sampleIndex % samplesPerCycle) < (samplesPerCycle/2) ) ? 12000 : -12000;
            // apply volume
            float scaled = sample * (volumePercent / 100.0f);
            if (scaled > 32767.0f) scaled = 32767.0f;
            if (scaled < -32768.0f) scaled = -32768.0f;
            int16_t outSample = (int16_t)scaled;
            i2s.write(outSample);
            i2s.write(outSample);
            samplesWritten += 2;
            sampleIndex++;
        }
    }

    // diagnostics and heartbeat still run below
#else

    // --- 1. Sequencer ---
    if (now - lastT > 150) {
        lastT = now;
        float b = melody[noteIdx];
        if (b > 0 && soundEnabled) {
            // use potentiometer to sweep pitch continuously instead of fixed octave table
            freq = b * potMultiplier;
            env = 1.0f; 
        } else {
            freq = 0;
        }
        noteIdx++;
        if (noteIdx >= 12) { 
            noteIdx = 0; 
            oct++; 
        }
    }

    // --- 2. Audio Engine ---
    int space = i2s.availableForWrite();
    if (space > 0) {
        for (int i = 0; i < space; i++) {
            int16_t finalSample = 0;

            if (freq > 20.0f) {
                env *= 0.9995f; 
                phase += freq / 44100.0f;
                if (phase >= 1.0f) phase -= 1.0f;
                
                float rawWave = (phase < 0.5f) ? (phase * 4.0f - 1.0f) : (3.0f - phase * 4.0f);
                float currentSample = rawWave * env * 8000.0f; // Lowered amplitude slightly to prevent clipping

                int16_t delayedSample = delayBuffer[delayPtr];
                finalSample = (int16_t)currentSample + (int16_t)(delayedSample * feedback);
                
                delayBuffer[delayPtr] = finalSample;
            } else {
                int16_t delayedSample = delayBuffer[delayPtr];
                finalSample = (int16_t)(delayedSample * feedback);
                delayBuffer[delayPtr] = finalSample;
            }

            delayPtr++;
            if (delayPtr >= DELAY_SIZE) delayPtr = 0;

            // Important: MAX98357A expects Stereo I2S data. 
            // We write the same sample twice (Left and Right) to satisfy the I2S bus.
            // Apply master volume
            float scaled = finalSample * (volumePercent / 100.0f);
            if (scaled > 32767.0f) scaled = 32767.0f;
            if (scaled < -32768.0f) scaled = -32768.0f;
            int16_t outSample = (int16_t)scaled;
            i2s.write(outSample); // Left
            i2s.write(outSample); // Right
            samplesWritten += 2;
        }
    }

    // (end of synth/audio branch)
#endif

    // --- Diagnostics & NeoPixel heartbeat (always run) ---
    now = millis();
    if (now - lastDebug > 1000) {
        lastDebug = now;
        Serial.print("availForWrite="); Serial.print(i2s.availableForWrite());
        Serial.print(" samplesWritten="); Serial.print(samplesWritten);
        Serial.print(" freq="); Serial.print(freq);
        Serial.print(" env="); Serial.print(env);
        Serial.print(" potMult="); Serial.println(potMultiplier);

        // Show green if samples were written in the last second, otherwise red.
        static unsigned long lastSamplesWritten = 0;
        unsigned long delta = samplesWritten - lastSamplesWritten;
        lastSamplesWritten = samplesWritten;

        if (!soundEnabled) {
            // Sound muted via button: show blue dim
            pixel.setPixelColor(0, pixel.Color(0,0,80));
        } else if (delta > 0) {
            // actively writing audio
            pixel.setPixelColor(0, pixel.Color(0,150,0));
        } else {
            // nothing written recently
            pixel.setPixelColor(0, pixel.Color(150,0,0));
        }
        pixel.show();
    }
}