#pragma once
#include <JuceHeader.h>
// Una unidad por efecto. e = envolvente (0..1) de zona o modo en vivo.
struct Unit {
    std::vector<float> buf[2], slice[2];
    int w = 0, n = 0, len = 1; float phase = 0, lfo = 0, lp[2] {}, env = 0;
    double sr = 44100; juce::Reverb rev; juce::IIRFilter hp[2], lo[2];
    void prepare(double s) {
        sr = s; for (int c = 0; c < 2; ++c) { buf[c].assign((size_t)(s * 8), 0.f); slice[c].assign((size_t)(s * 4), 0.f); hp[c].reset(); lo[c].reset(); }
        rev.setSampleRate(s); rev.reset(); w = n = 0; env = phase = lfo = lp[0] = lp[1] = 0;
    }
    float tap(int c, float d) const {
        const int size = (int)buf[c].size(); float r = (float)w - d; while (r < 0) r += (float)size;
        int i = (int)r % size; float f = r - std::floor(r);
        return buf[c][(size_t)i] * (1 - f) + buf[c][(size_t)((i + 1) % size)] * f;
    }
    static float beats(float p) { const float d[] { .125f, .25f, .5f, .75f, 1.f }; return d[juce::jlimit(0, 4, (int)(p * 4.99f))]; }
    void block(int type, float p1, float p2) {
        if (type == 6) for (int c = 0; c < 2; ++c) {
            hp[c].setCoefficients(juce::IIRCoefficients::makeHighPass(sr, 150 + p1 * 850));
            lo[c].setCoefficients(juce::IIRCoefficients::makeLowPass(sr, 1800 + p2 * 3200));
        }
        if (type == 8) { juce::Reverb::Parameters r; r.roomSize = p1; r.damping = p2; r.wetLevel = .4f; r.dryLevel = 0; rev.setParameters(r); }
    }
    void process(int type, float* x, float target, float p1, float p2, float mix, double bpm) {
        const bool start = env < .001f && target > 0;
        env += (target - env) * (float)(1.0 - std::exp(-1.0 / (.004 * sr)));
        const float e = env; float y[2] { x[0], x[1] };
        const int step = juce::jlimit(64, (int)slice[0].size(), (int)(beats(p1) * 60.0 / bpm * sr));
        if (start || n >= len) { if (start || type != 2) n = 0; len = step; }
        if (type == 2 && n >= len * (2 + (int)(p2 * 6))) { n = 0; len = step; }
        const float fade = juce::jlimit(0.f, 1.f, (float)juce::jmin(n % len, len - n % len) / (float)(.004 * sr));
        if (type == 0 || type == 7) { // THROW / DELAY: la cola continúa fuera de la zona
            const float d = (float)juce::jmin((double)buf[0].size() - 2, beats(p1) * 60.0 / bpm * sr);
            for (int c = 0; c < 2; ++c) { float t = tap(c, d); buf[c][(size_t)w] = x[c] * e + t * p2 * .9f; x[c] += t * mix; }
        } else if (type == 8) {
            float l = x[0] * e, r = x[1] * e; rev.processStereo(&l, &r, 1); x[0] += l * mix; x[1] += r * mix;
        } else {
            for (int c = 0; c < 2; ++c) buf[c][(size_t)w] = x[c];
            if (type == 1) { // REVERSE: invierte el segmento anterior
                for (int c = 0; c < 2; ++c) y[c] = tap(c, (float)(2 * (n % len) + 1)) * fade;
            } else if (type == 2) { // STUTTER
                for (int c = 0; c < 2; ++c) { if (n < len) slice[c][(size_t)n] = x[c]; y[c] = slice[c][(size_t)(n % len)] * fade; }
            } else if (type == 3) { // DEMON: cambio de tono con dos lecturas cruzadas
                const float win = (float)(.05 * sr), ratio = std::pow(2.f, -(1 + p1 * 11) / 12.f);
                phase += (1 - ratio) / win; phase -= std::floor(phase);
                const float q = std::fmod(phase + .5f, 1.f), pi = juce::MathConstants<float>::pi;
                const float g1 = std::pow(std::sin(pi * phase), 2.f), g2 = 1 - g1;
                for (int c = 0; c < 2; ++c) { lp[c] += (.08f + p2 * .9f) * (tap(c, phase * win + 1) * g1 + tap(c, q * win + 1) * g2 - lp[c]); y[c] = lp[c]; }
            } else if (type == 4) { // TAPE
                const float drive = 1 + p1 * 8;
                for (int c = 0; c < 2; ++c) { lp[c] += (.1f + p2 * .85f) * (std::tanh(x[c] * drive) / std::tanh(drive) - lp[c]); y[c] = lp[c]; }
            } else if (type == 5) { // DOUBLER: p1 = ancho, p2 = profundidad
                lfo += (float)(.6 / sr); lfo -= std::floor(lfo);
                const float m = std::sin(lfo * juce::MathConstants<float>::twoPi) * p2 * (float)(.004 * sr);
                const float a = tap(0, (float)(.017 * sr) + m), b = tap(1, (float)(.029 * sr) - m), mid = .5f * (a + b);
                y[0] = x[0] + mid + (a - mid) * p1 * 2; y[1] = x[1] + mid + (b - mid) * p1 * 2;
            } else if (type == 6) { // PHONE
                for (int c = 0; c < 2; ++c) y[c] = lo[c].processSingleSampleRaw(hp[c].processSingleSampleRaw(x[c]));
            }
            for (int c = 0; c < 2; ++c) x[c] += (y[c] - x[c]) * mix * e;
        }
        w = (w + 1) % (int)buf[0].size(); ++n;
    }
};
