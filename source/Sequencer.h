#pragma once
#include <vector>
#include <string>
#include <atomic>
#include <functional>
#include <cmath>
// SDL and ImGui included via Yaybahar.cpp before this header

// ── Note table: C2..B4 (3 octaves, 36 semitones) ─────────────────────────────
// BowedString uses wavespeed (m/s). We derive it from MIDI note number.
// Reference: A4 = 440 Hz. Wavespeed ≈ freq * string_length_factor.
// Empirically, wavespeed ~= freq * 0.6 gives a usable range on this string.
static inline float noteToWavespeed(int midi)
{
    float freq = 440.0f * powf(2.0f, (midi - 69) / 12.0f);
    return freq * 0.6f;
}

// MIDI note numbers for C2..B4
static const int   NOTE_MIDI_BASE = 36; // C2
static const int   NUM_NOTES      = 36; // 3 octaves

static inline const char* noteName(int midi)
{
    static const char* names[] = {"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
    static char buf[8];
    int pc  = (midi - NOTE_MIDI_BASE) % 12;
    int oct = (midi - NOTE_MIDI_BASE) / 12 + 2;
    snprintf(buf, sizeof(buf), "%s%d", names[pc], oct);
    return buf;
}

// ── Keyboard mapping (2 octaves = 24 keys + 2) ───────────────────────────────
// Standard piano layout used by LMMS, VCV Rack, FL Studio:
//
//   Black:  S  D     G  H  J     2  3     5  6  7
//   White: Z  X  C  V  B  N  M  Q  W  E  R  T  Y  U
//          C2 D2 E2 F2 G2 A2 B2 C3 D3 E3 F3 G3 A3 B3
//
// Keys map to MIDI offsets from C2 (midi 36)

struct KeyBinding { SDL_Scancode scancode; int midiOffset; };

static const KeyBinding KEY_BINDINGS[] = {
    // Lower row — white keys C2..B2 (physical positions, layout-independent)
    { SDL_SCANCODE_Z,  0 },  // C2  (physical Z, prints Y on DE)
    { SDL_SCANCODE_X,  2 },  // D2
    { SDL_SCANCODE_C,  4 },  // E2
    { SDL_SCANCODE_V,  5 },  // F2
    { SDL_SCANCODE_B,  7 },  // G2
    { SDL_SCANCODE_N,  9 },  // A2
    { SDL_SCANCODE_M,  11},  // B2
    // Lower row — black keys C#2..A#2
    { SDL_SCANCODE_S,  1 },  // C#2
    { SDL_SCANCODE_D,  3 },  // D#2
    { SDL_SCANCODE_G,  6 },  // F#2
    { SDL_SCANCODE_H,  8 },  // G#2
    { SDL_SCANCODE_J,  10},  // A#2
    // Upper row — white keys C3..B3
    { SDL_SCANCODE_Q,  12},  // C3
    { SDL_SCANCODE_W,  14},  // D3
    { SDL_SCANCODE_E,  16},  // E3
    { SDL_SCANCODE_R,  17},  // F3
    { SDL_SCANCODE_T,  19},  // G3
    { SDL_SCANCODE_Y,  21},  // A3  (physical Y, prints Z on DE)
    { SDL_SCANCODE_U,  23},  // B3
    // Upper row — black keys C#3..A#3
    { SDL_SCANCODE_2,  13},  // C#3
    { SDL_SCANCODE_3,  15},  // D#3
    { SDL_SCANCODE_5,  18},  // F#3
    { SDL_SCANCODE_6,  20},  // G#3
    { SDL_SCANCODE_7,  22},  // A#3
    // Extra: I O P = C4 D4 E4
    { SDL_SCANCODE_I,  24},  // C4
    { SDL_SCANCODE_O,  26},  // D4
    { SDL_SCANCODE_P,  28},  // E4
    { SDL_SCANCODE_9,  25},  // C#4
    { SDL_SCANCODE_0,  27},  // D#4
};
static const int NUM_KEY_BINDINGS = sizeof(KEY_BINDINGS) / sizeof(KEY_BINDINGS[0]);

// ── Step sequencer ────────────────────────────────────────────────────────────
struct Step
{
    bool  active   = false;
    int   midi     = NOTE_MIDI_BASE;  // absolute MIDI note
    float bowForce = 60.0f;
};

struct Sequencer
{
    static const int NUM_STEPS = 16;

    std::vector<Step> steps;
    bool  running     = false;
    float bpm         = 120.0f;
    int   current     = -1;
    float accumMs     = 0.0f;
    int   octaveShift = 0;  // -2..+4 semitone-octaves added to keyboard notes
    float keyBowForce = 60.0f; // bow force used when pressing a key

    Sequencer() : steps(NUM_STEPS) {}

    // SDL keyboard event handler — returns true if consumed
    bool handleKey(const SDL_Event& event, float& wavespeed, float& bowForce)
    {
        if (event.type == SDL_KEYDOWN && !event.key.repeat)
        {
            // Octave shift: Left/Right arrow or F1/F2
            if (event.key.keysym.scancode == SDL_SCANCODE_LEFT)
            {
                octaveShift = (octaveShift > -2) ? octaveShift - 1 : -2;
                return true;
            }
            if (event.key.keysym.scancode == SDL_SCANCODE_RIGHT)
            {
                octaveShift = (octaveShift < 4) ? octaveShift + 1 : 4;
                return true;
            }
            for (int i = 0; i < NUM_KEY_BINDINGS; i++)
            {
                if (event.key.keysym.scancode == KEY_BINDINGS[i].scancode)
                {
                    int midi  = NOTE_MIDI_BASE + KEY_BINDINGS[i].midiOffset + octaveShift * 12;
                    midi      = midi < 0 ? 0 : (midi > 127 ? 127 : midi);
                    wavespeed = noteToWavespeed(midi);
                    bowForce  = keyBowForce;
                    return true;
                }
            }
        }
        if (event.type == SDL_KEYUP)
        {
            for (int i = 0; i < NUM_KEY_BINDINGS; i++)
            {
                if (event.key.keysym.scancode == KEY_BINDINGS[i].scancode)
                {
                    bowForce = 0.0f;
                    return true;
                }
            }
        }
        return false;
    }

    void tick(float deltaMs, float& wavespeed, float& bowForce)
    {
        if (!running) return;
        float stepMs = (60000.0f / bpm) / 4.0f;
        accumMs += deltaMs;
        if (accumMs >= stepMs)
        {
            accumMs -= stepMs;
            current = (current + 1) % NUM_STEPS;
            Step& s = steps[current];
            if (s.active)
            {
                wavespeed = noteToWavespeed(s.midi);
                bowForce  = s.bowForce;
            }
            else
            {
                bowForce = 0.0f;
            }
        }
    }

    void drawGui(float deltaMs, float& wavespeed, float& bowForce)
    {
        tick(deltaMs, wavespeed, bowForce);

        ImGui::Begin("Keyboard & Sequencer");

        // ── Keyboard layout ──────────────────────────────────────────────────
        ImGui::Text("Keyboard  (2 octaves + C4-E4)");
        ImGui::Separator();

        // Draw a visual piano keyboard for reference — 2 octaves C2..B3
        // White keys: Z X C V B N M | Q W E R T Y U
        // Black keys: S D _ G H J _ | 2 3 _ 5 6 7 _
        struct PianoKey { const char* label; const char* key; bool sharp; };
        static const PianoKey octave[] = {
            {"C",  "Z/Q", false}, {"C#", "S/2", true},
            {"D",  "X/W", false}, {"D#", "D/3", true},
            {"E",  "C/E", false},
            {"F",  "V/R", false}, {"F#", "G/5", true},
            {"G",  "B/T", false}, {"G#", "H/6", true},
            {"A",  "N/Y", false}, {"A#", "J/7", true},
            {"B",  "M/U", false},
        };

        ImGui::Text("Black: S D _ G H J _ | 2 3 _ 5 6 7 _ | 9 0");
        ImGui::Text("White: Z X C V B N M | Q W E R T Y U | I O P");

        // Octave shift controls
        ImGui::Separator();
        ImGui::Text("Octave:");
        ImGui::SameLine();
        if (ImGui::Button(" << ")) octaveShift = (octaveShift > -2) ? octaveShift - 1 : -2;
        ImGui::SameLine();
        // Show current base octave (C2 + shift)
        int baseOctave = 2 + octaveShift;
        ImGui::Text("C%d  (shift %+d)  [← →]", baseOctave, octaveShift);
        ImGui::SameLine();
        if (ImGui::Button(" >> ")) octaveShift = (octaveShift < 4) ? octaveShift + 1 : 4;
        ImGui::SameLine();
        ImGui::SetNextItemWidth(160);
        ImGui::SliderFloat("Bow Force##key", &keyBowForce, 0.0f, 100.0f);

        ImGui::Separator();

        // ── Sequencer ────────────────────────────────────────────────────────
        ImGui::Text("Sequencer");
        ImGui::Checkbox("Run", &running);
        ImGui::SameLine();
        if (ImGui::Button("Reset")) { current = -1; accumMs = 0; bowForce = 0; }
        ImGui::SameLine();
        ImGui::SliderFloat("BPM", &bpm, 40, 240);

        ImGui::Separator();
        ImGui::Text("Steps  (click=toggle  right-click=note+force)");

        for (int i = 0; i < NUM_STEPS; i++)
        {
            if (i > 0 && i % 4 == 0) ImGui::Separator();
            if (i % 4 != 0) ImGui::SameLine();

            Step& s = steps[i];
            bool isCurrent = running && (i == current);

            if (isCurrent)
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.9f, 0.6f, 0.1f, 1.0f));
            else if (s.active)
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.7f, 0.4f, 1.0f));
            else
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.3f, 0.3f, 0.3f, 1.0f));

            char label[16];
            snprintf(label, sizeof(label), "%s##%d",
                     s.active ? noteName(s.midi) : "--", i);

            if (ImGui::Button(label, ImVec2(60, 36)))
                s.active = !s.active;

            ImGui::PopStyleColor();

            char popup_id[24];
            snprintf(popup_id, sizeof(popup_id), "note_popup_%d", i);
            if (ImGui::BeginPopupContextItem(popup_id))
            {
                ImGui::Text("Step %d note:", i + 1);
                // Show 3 octaves in groups
                for (int oct = 0; oct < 3; oct++)
                {
                    ImGui::Text("Octave %d:", oct + 2);
                    for (int pc = 0; pc < 12; pc++)
                    {
                        int midi = NOTE_MIDI_BASE + oct * 12 + pc;
                        if (pc > 0) ImGui::SameLine();
                        if (ImGui::Selectable(noteName(midi), s.midi == midi,
                                              0, ImVec2(36, 0)))
                        {
                            s.midi   = midi;
                            s.active = true;
                        }
                    }
                }
                ImGui::Separator();
                ImGui::SliderFloat("Bow Force", &s.bowForce, 0, 100);
                ImGui::EndPopup();
            }
        }

        ImGui::End();
    }
};
