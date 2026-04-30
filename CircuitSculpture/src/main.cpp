#include <Arduino.h>
#include <I2S.h>
#include <Adafruit_NeoPixel.h>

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
#define DELAY_SIZE 8000 // About 180ms of delay at 44.1kHz
int16_t delayBuffer[DELAY_SIZE];
int delayPtr = 0;
float feedback = 0.4f; // 40% feedback for the "echo"

void setup() {
    pixel.begin();
    i2s.setDATA(2);
    if (!i2s.begin(44100)) while(1);
    
    // Clear delay buffer
    for(int i=0; i<DELAY_SIZE; i++) delayBuffer[i] = 0;
}

void loop() {
    unsigned long now = millis();

    // 1. Sequencer (150ms notes)
    if (now - lastT > 150) {
        lastT = now;
        float b = melody[noteIdx];
        if (b > 0) {
            float m[] = {0.5f, 1.0f, 2.0f, 4.0f};
            freq = b * m[oct % 4];
            env = 1.0f; // Reset pluck
        } else {
            freq = 0;
        }
        if (++noteIdx >= 12) { noteIdx = 0; oct++; }
    }

    // 2. Audio Engine with Delay
    int space = i2s.availableForWrite();
    for (int i = 0; i < space; i++) {
        int16_t finalSample = 0;

        if (freq > 20.0f) {
            env *= 0.9995f; // Slightly slower decay for "pluck" feel
            
            // --- Generate "Tri-Saw" Wave (Rich Harmonics) ---
            phase += freq / 44100.0f;
            if (phase >= 1.0f) phase -= 1.0f;
            
            float rawWave = (phase < 0.5f) ? (phase * 4.0f - 1.0f) : (3.0f - phase * 4.0f);
            float currentSample = rawWave * env * 12000.0f;

            // --- Delay/Echo Logic ---
            int16_t delayedSample = delayBuffer[delayPtr];
            
            // Mix current sound with the echo
            finalSample = (int16_t)currentSample + (delayedSample * feedback);
            
            // Store new sound + feedback into the delay line
            delayBuffer[delayPtr] = (int16_t)currentSample + (delayedSample * feedback);
            
            delayPtr++;
            if (delayPtr >= DELAY_SIZE) delayPtr = 0;
        } else {
            // Even during silence, the echo should keep playing
            int16_t delayedSample = delayBuffer[delayPtr];
            finalSample = delayedSample * feedback;
            delayBuffer[delayPtr] = finalSample;
            
            delayPtr++;
            if (delayPtr >= DELAY_SIZE) delayPtr = 0;
        }

        i2s.write(finalSample);
    }

    // 3. Heartbeat
    uint8_t br = (uint8_t)(env * 120);
    pixel.setPixelColor(0, pixel.ColorHSV(oct * 8000, 255, br + 5)); // +5 for dim glow
    pixel.show();
}