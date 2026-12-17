#include <stdio.h>
#include <cmath>
#include <vector>
#include <SDL2/SDL.h>
#include "../pal/pal.h"
#include "BowedString.h"
#include "Spring.h"
#include "Connection.h"
#include "RadialPlate.h"
#include "RectMembrane.h"
#include "Sequencer.h"
#include "FxChain.h"

int main(int argc, char **argv)
{
    float fs = 44100;
    float amp        = 0;
    float stringAmp  = 0.0;
    float springAmp1 = 0.0;
    float springAmp2 = 0.0;

    Gain drum1Gain("Drum 1");
    Gain plate2Gain("Plate 2");

    BowedString bowedString(55, fs);
    Spring spring1(150, fs);
    Spring spring2(150, fs);
    RectMembrane drum1(9, 9, fs);
    RectMembrane drum2(9, 9, fs);

    Connection connectionStringSpring1(44100);
    Connection connectionStringSpring2(44100);
    Connection connectionSpring1Drum1(44100);
    Connection connectionSpring2Drum2(44100);

    spring1.kappa = 15;
    spring2.kappa = 15;
    spring1.s0 = 0.5;
    spring2.s0 = 0.5;

    drum1.sigma0 = 0.5f;
    drum2.sigma0 = 0.5f;
    drum1.guiWavespeed = 200.0f;
    drum2.guiWavespeed = 100.0f;

    bowedString.Fb = 0;

    Sequencer seq;
    FxChain   fx(fs);

    float ab = 1, as1 = 1, as2 = 1, a = 1;

    Realtime rt = quickAudio([&](int n, int nc, float *in, float *out)
    {
        for (int i = 0; i < n; i++)
        {
            float forceStringSpring1 = connectionStringSpring1.calculateForce(
                bowedString.get(3), spring1.get(0));
            float forceStringSpring2 = connectionStringSpring2.calculateForce(
                bowedString.get(3), spring2.get(0));
            float forceSpring1Drum1 = connectionSpring1Drum1.calculateForce(
                spring1.get(spring1.size() - 1), drum1.u.get(4, 4));
            float forceSpring2Drum2 = connectionSpring2Drum2.calculateForce(
                spring2.get(spring2.size() - 1), drum2.u.get(4, 4));

            bowedString.addForce(3, forceStringSpring1);
            bowedString.addForce(3, forceStringSpring2);
            spring1.addForce(0, -forceStringSpring1);
            spring1.addForce(spring1.size() - 1, forceSpring1Drum1);
            spring2.addForce(0, -forceStringSpring2);
            spring2.addForce(spring2.size() - 1, forceSpring2Drum2);
            drum1.addForce(4, 4, -forceSpring1Drum1);
            drum2.addForce(4, 4, -forceSpring2Drum2);

            float b  = bowedString.getNextSample();
            float s1 = spring1.computeNextSample(0);
            float s2 = spring2.computeNextSample(0);

            drum1.compute();
            float d1 = drum1Gain * drum1.u.get(3, 4);
            drum2.compute();
            float d2 = plate2Gain * drum2.u.get(3, 4);

            float y[2];
            float p = 0.8f;
            float c = ab * b;
            float l = (as1 * s1 + d1);
            float r = (as2 * s2 + d2);
            y[0] = c + p * l + (1 - p) * r;
            y[1] = c + (1 - p) * l + p * r;

            for (int ch = 0; ch < nc; ch++)
                out[i * nc + ch] = a * 1e3 * y[ch % 2];

            // FX Chain (EQ, Cutoff, Pan, Envelope)
            bool gate = bowedString.Fb > 0.0f;
            fx.process(out[i * nc + 0], out[i * nc + 1], gate);
        }
    });

    quickGuiEx(
        [&](float deltaMs)
        {
            // Bowed String
            bowedString.drawGui();

            // Mixer (re-enabled)
            ImGui::Begin("Mixer");
            if (ImGui::Button("Reset##mixer"))
            {
                stringAmp = 0; springAmp1 = 0; springAmp2 = 0; amp = 0;
            }
            ImGui::Separator();
            ImGui::SliderFloat("String",   &stringAmp,  -30, 3);
            ImGui::SliderFloat("Spring 1", &springAmp1, -30, 3);
            ImGui::SliderFloat("Spring 2", &springAmp2, -30, 3);
            drum1Gain.draw();
            plate2Gain.draw();
            ImGui::SliderFloat("Master",   &amp, -30, 3);
            ImGui::End();

            ImGui::Begin("Spring 1"); spring1.drawGui(); ImGui::End();
            ImGui::Begin("Spring 2"); spring2.drawGui(); ImGui::End();
            ImGui::Begin("Drum 1");   drum1.drawGui();   ImGui::End();
            ImGui::Begin("Drum 2");   drum2.drawGui();   ImGui::End();

            // Sequencer — ticks internally, writes wavespeed + bowForce
            seq.drawGui(deltaMs, bowedString.guiWavespeed, bowedString.Fb);

            // FX Chain GUI
            fx.drawGui();

            ab  = powf(10, stringAmp  / 10);
            as1 = powf(10, springAmp1 / 10);
            as2 = powf(10, springAmp2 / 10);
            a   = powf(10, amp        / 10);
        },
        [&](const SDL_Event& event) -> bool
        {
            return seq.handleKey(event,
                                 bowedString.guiWavespeed,
                                 bowedString.Fb);
        }
    );

    rt.stop();
}
