#pragma once

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

/**
    Reamostrador mono em fluxo (qualquer razão de taxas, blocos de tamanho variável).

    Interpolação por sinc janelada (Kaiser, beta 7, ~70 dB de rejeição) com passa-baixas em
    0,95 x Nyquist da menor das taxas, para não gerar aliasing ao descer a taxa.
    O kernel é uma tabela polifásica (256 fases, interpolação linear entre fases) montada em
    prepare(); process() não aloca, não trava e não lança exceção.

    Alinhamento: a amostra de saída n corresponde ao instante n * inRate / outRate da entrada
    (sem atraso próprio no índice do fluxo). O custo é de disponibilidade: a saída só sai depois
    que `lookahead()` amostras de entrada além do ponto chegaram.
*/
class Resampler
{
public:
    void prepare (double inRate, double outRate, int maxInputBlock)
    {
        step = inRate / outRate;
        const double fc = 0.475 * std::min (1.0, outRate / inRate);   // ciclos por amostra de entrada
        const double halfWidth = zeroCrossings / (2.0 * fc);          // em amostras de entrada
        reach = (int) std::ceil (halfWidth);
        rowLen = reach + 1;

        const double i0Beta = besselI0 (beta);
        table.assign ((size_t) ((phases + 2) * rowLen), 0.0f);   // +1 linha de guarda para a interpolação em p = phases
        for (int p = 0; p <= phases; ++p)
            for (int k = 0; k <= reach; ++k)
            {
                const double u = k + (double) p / phases;
                const double r = u / halfWidth;
                if (r >= 1.0)
                    continue;
                const double x = 2.0 * fc * u;
                const double sinc = x < 1.0e-9 ? 1.0 : std::sin (juce_pi * x) / (juce_pi * x);
                const double win = besselI0 (beta * std::sqrt (1.0 - r * r)) / i0Beta;
                table[(size_t) (p * rowLen + k)] = (float) (2.0 * fc * sinc * win);
            }

        buf.assign ((size_t) (2 * reach + maxInputBlock + 2), 0.0f);
        reset();
    }

    void reset() noexcept
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        filled = reach;   // histórico de zeros antes da amostra 0
        pos = reach;      // centro da primeira saída = amostra 0
    }

    /** Amostras de entrada que precisam chegar além do ponto para uma saída ficar pronta. */
    int lookahead() const noexcept { return reach; }

    /** Máximo de amostras de saída que um bloco de até `inputBlock` amostras pode gerar. */
    int maxOutputFor (int inputBlock) const noexcept { return (int) std::ceil (inputBlock / step) + 2; }

    /** Retorna quantas amostras de saída foram escritas (<= outCapacity). */
    int process (const float* in, int numIn, float* out, int outCapacity) noexcept
    {
        numIn = std::min (numIn, (int) buf.size() - filled);
        std::memcpy (buf.data() + filled, in, sizeof (float) * (size_t) numIn);
        filled += numIn;

        int count = 0;
        while (count < outCapacity)
        {
            const int c = (int) pos;
            if (c + reach >= filled)
                break;

            // Lado esquerdo (j = c - k, distância f + k) e direito (j = c + 1 + k, distância (1 - f) + k):
            // em ambos a parte fracionária é constante, então cada lado é uma linha da tabela.
            const double f = pos - c;
            out[count++] = dot (buf.data() + c, -1, f) + dot (buf.data() + c + 1, +1, 1.0 - f);
            pos += step;
        }

        const int shift = (int) pos - reach;   // descarta o que nenhuma saída futura usa
        if (shift > 0)
        {
            std::memmove (buf.data(), buf.data() + shift, sizeof (float) * (size_t) (filled - shift));
            filled -= shift;
            pos -= shift;
        }
        return count;
    }

private:
    static constexpr double juce_pi = 3.14159265358979323846;
    static constexpr int zeroCrossings = 32;
    static constexpr int phases = 256;
    static constexpr double beta = 7.0;

    static double besselI0 (double x) noexcept
    {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 40; ++k)
        {
            term *= (x / (2.0 * k)) * (x / (2.0 * k));
            sum += term;
        }
        return sum;
    }

    // Soma de x[start + dir*k] * g(k + frac), k = 0 .. reach-1, com g interpolada entre duas fases.
    float dot (const float* x, int dir, double frac) const noexcept
    {
        const double fp = frac * phases;
        const int p = (int) fp;
        const float w = (float) (fp - p);
        const float* r0 = table.data() + (size_t) p * (size_t) rowLen;
        const float* r1 = r0 + rowLen;

        float acc = 0.0f;
        if (dir < 0)
            for (int k = 0; k < reach; ++k)
                acc += x[-k] * (r0[k] + w * (r1[k] - r0[k]));
        else
            for (int k = 0; k < reach; ++k)
                acc += x[k] * (r0[k] + w * (r1[k] - r0[k]));
        return acc;
    }

    std::vector<float> table, buf;
    double step = 1.0, pos = 0.0;
    int reach = 1, rowLen = 2, filled = 0;
};
