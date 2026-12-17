#pragma once
#include <cmath>
// SDL and ImGui included via Yaybahar.cpp before this header

// ── FxChain ───────────────────────────────────────────────────────────────────
// Post-processing chain applied to the final stereo output:
//   1. 3-band EQ  (low shelf / mid peak / high shelf)
//   2. Lowpass filter  ("Cutoff")
//   3. Panning
//   4. ADSR envelope  (Sustain controls sustain level; Release = tail length)
//
// All DSP runs in the audio thread. GUI runs in the GUI thread and writes
// to plain floats — safe because writes are atomic on this platform for floats.
// ─────────────────────────────────────────────────────────────────────────────

struct BiquadFilter
{
    // Direct Form I biquad — coefficients set by design functions below
    float b0=1,b1=0,b2=0,a1=0,a2=0;
    float x1=0,x2=0,y1=0,y2=0;

    float process(float x)
    {
        float y = b0*x + b1*x1 + b2*x2 - a1*y1 - a2*y2;
        x2=x1; x1=x;
        y2=y1; y1=y;
        return y;
    }

    void reset() { x1=x2=y1=y2=0; }

    // Low shelf: gain in dB, fc = corner freq
    void setLowShelf(float fc, float gainDb, float fs)
    {
        float A  = powf(10.0f, gainDb / 40.0f);
        float w0 = 2.0f * M_PI * fc / fs;
        float S  = 1.0f;
        float alpha = sinf(w0) / 2.0f * sqrtf((A + 1.0f/A) * (1.0f/S - 1.0f) + 2.0f);
        float cosw = cosf(w0);
        float a0 =        (A+1) + (A-1)*cosw + 2*sqrtf(A)*alpha;
        b0 = ( A*((A+1) - (A-1)*cosw + 2*sqrtf(A)*alpha) ) / a0;
        b1 = ( 2*A*((A-1) - (A+1)*cosw) )                   / a0;
        b2 = ( A*((A+1) - (A-1)*cosw - 2*sqrtf(A)*alpha) )  / a0;
        a1 = (-2*( (A-1) + (A+1)*cosw) )                    / a0;
        a2 = (     (A+1) + (A-1)*cosw - 2*sqrtf(A)*alpha )  / a0;
    }

    // High shelf
    void setHighShelf(float fc, float gainDb, float fs)
    {
        float A  = powf(10.0f, gainDb / 40.0f);
        float w0 = 2.0f * M_PI * fc / fs;
        float S  = 1.0f;
        float alpha = sinf(w0) / 2.0f * sqrtf((A + 1.0f/A) * (1.0f/S - 1.0f) + 2.0f);
        float cosw = cosf(w0);
        float a0 =        (A+1) - (A-1)*cosw + 2*sqrtf(A)*alpha;
        b0 = ( A*((A+1) + (A-1)*cosw + 2*sqrtf(A)*alpha) ) / a0;
        b1 = (-2*A*((A-1) + (A+1)*cosw) )                   / a0;
        b2 = ( A*((A+1) + (A-1)*cosw - 2*sqrtf(A)*alpha) )  / a0;
        a1 = ( 2*( (A-1) - (A+1)*cosw) )                    / a0;
        a2 = (    (A+1) - (A-1)*cosw - 2*sqrtf(A)*alpha )   / a0;
    }

    // Peaking EQ (mid band)
    void setPeak(float fc, float gainDb, float Q, float fs)
    {
        float A  = powf(10.0f, gainDb / 40.0f);
        float w0 = 2.0f * M_PI * fc / fs;
        float alpha = sinf(w0) / (2.0f * Q);
        float a0 = 1.0f + alpha / A;
        b0 = (1.0f + alpha * A) / a0;
        b1 = (-2.0f * cosf(w0)) / a0;
        b2 = (1.0f - alpha * A) / a0;
        a1 = b1;
        a2 = (1.0f - alpha / A) / a0;
    }

    // Lowpass (Cutoff)
    void setLowpass(float fc, float Q, float fs)
    {
        float w0    = 2.0f * M_PI * fc / fs;
        float alpha = sinf(w0) / (2.0f * Q);
        float a0    = 1.0f + alpha;
        b0 = (1.0f - cosf(w0)) / 2.0f / a0;
        b1 = (1.0f - cosf(w0))         / a0;
        b2 = b0;
        a1 = -2.0f * cosf(w0)          / a0;
        a2 = (1.0f - alpha)             / a0;
    }
};

// Simple AR envelope (gate-driven, used for ADSR-style bow sustain)
struct Envelope
{
    float fs       = 44100.0f;
    float attack   = 0.01f;   // seconds
    float release  = 0.5f;    // seconds
    float sustain  = 1.0f;    // 0..1
    float value    = 0.0f;
    bool  gate     = false;

    float next()
    {
        float target = gate ? sustain : 0.0f;
        float coeff  = gate
            ? expf(-1.0f / (attack  * fs))
            : expf(-1.0f / (release * fs));
        value += (1.0f - coeff) * (target - value);
        return value;
    }
};

struct FxChain
{
    float fs = 44100.0f;

    // ── EQ parameters (GUI thread writes, audio thread reads) ────────────────
    float eqLowGain  =  0.0f;   // dB  -12..+12
    float eqLowFreq  = 200.0f;  // Hz
    float eqMidGain  =  0.0f;
    float eqMidFreq  = 1000.0f;
    float eqMidQ     =  1.0f;
    float eqHighGain =  0.0f;
    float eqHighFreq = 4000.0f;

    // ── Lowpass cutoff ────────────────────────────────────────────────────────
    float cutoffFreq = 8000.0f;  // Hz
    float cutoffQ    =  0.7f;

    // ── Panning ───────────────────────────────────────────────────────────────
    float pan = 0.0f;  // -1 (left) .. 0 (center) .. +1 (right)

    // ── Envelope ──────────────────────────────────────────────────────────────
    float envAttack  = 0.01f;
    float envRelease = 0.8f;
    float envSustain = 1.0f;
    bool  envEnabled = false;

    // ── Internal DSP state ────────────────────────────────────────────────────
    BiquadFilter lowL, lowR, midL, midR, hiL, hiR, lpL, lpR;
    Envelope     env;
    bool         dirty = true;  // recompute coefficients on next process()

    FxChain(float fs = 44100.0f) : fs(fs) { rebuildFilters(); }

    void rebuildFilters()
    {
        lowL.setLowShelf (eqLowFreq,  eqLowGain,  fs);
        lowR.setLowShelf (eqLowFreq,  eqLowGain,  fs);
        midL.setPeak     (eqMidFreq,  eqMidGain,  eqMidQ, fs);
        midR.setPeak     (eqMidFreq,  eqMidGain,  eqMidQ, fs);
        hiL.setHighShelf (eqHighFreq, eqHighGain, fs);
        hiR.setHighShelf (eqHighFreq, eqHighGain, fs);
        lpL.setLowpass   (cutoffFreq, cutoffQ,    fs);
        lpR.setLowpass   (cutoffFreq, cutoffQ,    fs);
        env.fs      = fs;
        env.attack  = envAttack;
        env.release = envRelease;
        env.sustain = envSustain;
        dirty = false;
    }

    // Call from audio callback — processes one stereo sample in-place
    void process(float& left, float& right, bool gate)
    {
        if (dirty) rebuildFilters();

        // EQ
        left  = hiL.process(midL.process(lowL.process(left)));
        right = hiR.process(midR.process(lowR.process(right)));

        // Lowpass
        left  = lpL.process(left);
        right = lpR.process(right);

        // Envelope
        if (envEnabled)
        {
            env.gate = gate;
            float e  = env.next();
            left  *= e;
            right *= e;
        }

        // Panning (constant-power)
        float panL = cosf((pan + 1.0f) * M_PI / 4.0f);
        float panR = sinf((pan + 1.0f) * M_PI / 4.0f);
        float mono = (left + right) * 0.5f;
        left  = mono * panL * 2.0f;
        right = mono * panR * 2.0f;
    }

    // Mark coefficients dirty — call from GUI thread after parameter change
    void markDirty() { dirty = true; }

    void drawGui()
    {
        ImGui::Begin("FX Chain");

        bool changed = false;

        // ── EQ ────────────────────────────────────────────────────────────────
        ImGui::Text("3-Band EQ");
        ImGui::SameLine();
        if (ImGui::Button("Reset##eq"))
        {
            eqLowGain = 0; eqMidGain = 0; eqHighGain = 0;
            eqLowFreq = 200; eqMidFreq = 1000; eqHighFreq = 4000;
            eqMidQ = 1.0f;
            changed = true;
        }
        ImGui::Separator();

        ImGui::SetNextItemWidth(120);
        changed |= ImGui::SliderFloat("Low Gain##eq",   &eqLowGain,  -12, 12);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120);
        changed |= ImGui::SliderFloat("Low Freq##eq",   &eqLowFreq,   40, 800);

        ImGui::SetNextItemWidth(120);
        changed |= ImGui::SliderFloat("Mid Gain##eq",   &eqMidGain,  -12, 12);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120);
        changed |= ImGui::SliderFloat("Mid Freq##eq",   &eqMidFreq,  200, 8000);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(80);
        changed |= ImGui::SliderFloat("Q##eq",          &eqMidQ,    0.3f, 8.0f);

        ImGui::SetNextItemWidth(120);
        changed |= ImGui::SliderFloat("High Gain##eq",  &eqHighGain, -12, 12);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120);
        changed |= ImGui::SliderFloat("High Freq##eq",  &eqHighFreq, 1000, 18000);

        // ── Cutoff ────────────────────────────────────────────────────────────
        ImGui::Separator();
        ImGui::Text("Lowpass Filter");
        ImGui::SameLine();
        if (ImGui::Button("Reset##lp"))
        {
            cutoffFreq = 8000.0f;
            cutoffQ    = 0.7f;
            changed    = true;
        }
        ImGui::SetNextItemWidth(200);
        changed |= ImGui::SliderFloat("Cutoff##lp",  &cutoffFreq, 100, 20000);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(80);
        changed |= ImGui::SliderFloat("Res##lp",     &cutoffQ,    0.3f, 6.0f);

        // ── Panning ───────────────────────────────────────────────────────────
        ImGui::Separator();
        ImGui::SetNextItemWidth(200);
        ImGui::SliderFloat("Pan", &pan, -1.0f, 1.0f);

        // ── Envelope ──────────────────────────────────────────────────────────
        ImGui::Separator();
        ImGui::Text("Envelope");
        ImGui::Checkbox("Enable##env", &envEnabled);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(100);
        changed |= ImGui::SliderFloat("Attack##env",  &envAttack,  0.001f, 2.0f);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(100);
        changed |= ImGui::SliderFloat("Sustain##env", &envSustain, 0.0f,   1.0f);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(100);
        changed |= ImGui::SliderFloat("Release##env", &envRelease, 0.01f,  5.0f);

        if (changed) markDirty();

        ImGui::End();
    }
};
