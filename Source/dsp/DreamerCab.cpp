#include "DreamerCab.h"

#include "Resampler.h"

#include <CabData.h>

#include <cmath>
#include <map>
#include <mutex>
#include <utility>

namespace
{
    constexpr double irRate = 48000.0;
    constexpr int irLength = 4096;
    // Põe a IR no nível do Cab de IRs, que normaliza pela energia (média das 28, com guitarra gravada). Ver prepare.py.
    // O Vocare Cab usa o mesmo ganho, sem calibração própria: as IRs dele têm em média 3,8 dB a mais de energia que as do Dreamer Cab.
    // As do Albus Cab já vêm no volume do Dreamer Cab (prepare.py).
    constexpr double levelDb = -22.92;

    /** PCM de 24 bits, 48 kHz, mono: o formato que o prepare.py grava. */
    std::vector<double> readIr (const char* data, int size)
    {
        std::vector<double> out;
        const auto* d = reinterpret_cast<const juce::uint8*> (data);
        for (int i = 12; i + 8 <= size;)
        {
            const int length = (int) juce::ByteOrder::littleEndianInt (d + i + 4);
            if (std::memcmp (d + i, "data", 4) == 0)
                for (int k = i + 8; k + 3 <= juce::jmin (size, i + 8 + length); k += 3)
                    out.push_back (juce::ByteOrder::littleEndian24Bit (d + k) / 8388608.0);
            i += 8 + length + (length & 1);
        }
        jassert ((int) out.size() == irLength);
        out.resize ((size_t) irLength);
        return out;
    }

    /** soma += a b, com complexos intercalados. */
    void addProduct (float* sum, const float* a, const float* b, int bins) noexcept
    {
        for (int k = 0; k < 2 * bins; k += 2)
        {
            sum[k]     += a[k] * b[k] - a[k + 1] * b[k + 1];
            sum[k + 1] += a[k] * b[k + 1] + a[k + 1] * b[k];
        }
    }

    constexpr const char* vocareFiles[22] {
        "vc00_wav", "vc01_wav", "vc02_wav", "vc03_wav", "vc04_wav", "vc05_wav", "vc06_wav", "vc07_wav",
        "vc08_wav", "vc09_wav", "vc10_wav", "vc11_wav", "vc12_wav", "vc13_wav", "vc14_wav", "vc15_wav",
        "vc16_wav", "vc17_wav", "vc18_wav", "vc19_wav", "vc20_wav", "vc21_wav"
    };
    constexpr const char* albusFiles[4] { "ac00_wav", "ac01_wav", "ac02_wav", "ac03_wav" };
}

const std::array<DreamerCab::Setup, DreamerCab::numIrs>& DreamerCab::setups()
{
    // A ordem é a dos valores do parâmetro no host e nos presets: nada muda, sai ou entra, nem no fim (ver DreamerCabBlock)
    static constexpr std::array<Setup, numIrs> table {{
        { "SM57", "Cap", "_57cap_wav" },   { "SM57", "Cap Edge", "_57capedge_wav" },   { "SM57", "Cone", "_57cone_wav" },   { "SM57", "Cone Edge", "_57coneedge_wav" },
        { "i5", "Cap", "i5cap_wav" },      { "i5", "Cap Edge", "i5capedge_wav" },      { "i5", "Cone", "i5cone_wav" },      { "i5", "Cone Edge", "i5coneedge_wav" },
        { "MD421", "Cap", "_421cap_wav" }, { "MD421", "Cap Edge", "_421capedge_wav" }, { "MD421", "Cone", "_421cone_wav" }, { "MD421", "Cone Edge", "_421coneedge_wav" },
        { "SM7B", "Cap", "_7bcap_wav" },   { "SM7B", "Cap Edge", "_7bcapedge_wav" },   { "SM7B", "Cone", "_7bcone_wav" },   { "SM7B", "Cone Edge", "_7bconeedge_wav" },
        { "SM94", "Cap", "_94cap_wav" },   { "SM94", "Cap Edge", "_94capedge_wav" },   { "SM94", "Cone", "_94cone_wav" },   { "SM94", "Cone Edge", "_94coneedge_wav" },
        { "C414", "Cap", "_414cap_wav" },  { "C414", "Cap Edge", "_414capedge_wav" },  { "C414", "Cone", "_414cone_wav" },  { "C414", "Cone Edge", "_414coneedge_wav" },
        { "R121", "Cap", "_121cap_wav" },  { "R121", "Cap Edge", "_121capedge_wav" },  { "R121", "Cone", "_121cone_wav" },  { "R121", "Cone Edge", "_121coneedge_wav" },
    }};
    return table;
}

int DreamerCab::count (Bank bank)
{
    return bank == Bank::vocare ? 22 : bank == Bank::albus ? 4 : numIrs;
}

const char* DreamerCab::resource (Bank bank, int index)
{
    return bank == Bank::vocare ? vocareFiles[index] : bank == Bank::albus ? albusFiles[index] : setups()[(size_t) index].file;
}

size_t DreamerCab::getSharedBytes() const
{
    size_t n = 0;
    for (size_t i = 0; i < set->ir.size(); ++i) n += (set->ir[i].size() + set->spectra[i].size()) * sizeof (float);
    return n;
}

// ---------------------------------------------------------------------------------------------------------------------------- IRs
DreamerCab::Set::Set (double rate, Bank whichBank)
{
    part = rate > 100.0e3 ? 512 : rate > 50.0e3 ? 256 : 128;
    const int length = (int) std::ceil (irLength * rate / irRate);
    parts = (length + part - 1) / part;
    const juce::dsp::FFT transform (juce::roundToInt (std::log2 (2.0 * part)));
    const auto gain = (float) (juce::Decibels::decibelsToGain (levelDb) * irRate / rate);   // mais amostras por segundo, cada uma menor
    const int n = count (whichBank);
    ir.resize ((size_t) n);
    spectra.resize ((size_t) n);

    for (int index = 0; index < n; ++index)
    {
        int size = 0;
        const char* data = CabData::getNamedResource (resource (whichBank, index), size);
        jassert (data != nullptr);
        const auto source = readIr (data, size);

        auto& h = ir[(size_t) index];
        h.assign ((size_t) (parts * part), 0.0f);
        if (juce::approximatelyEqual (rate, irRate))
            for (int i = 0; i < irLength; ++i) h[(size_t) i] = (float) source[(size_t) i];
        else
        {
            Resampler resampler;
            resampler.prepare (irRate, rate, irLength + 128);
            std::vector<float> in ((size_t) irLength + 128, 0.0f);
            for (int i = 0; i < irLength; ++i) in[(size_t) i] = (float) source[(size_t) i];
            resampler.process (in.data(), (int) in.size(), h.data(), (int) h.size());
        }
        juce::FloatVectorOperations::multiply (h.data(), gain, (int) h.size());

        auto& s = spectra[(size_t) index];
        const size_t stride = (size_t) (2 * part + 2);
        s.assign (stride * (size_t) parts, 0.0f);
        std::vector<float> buffer ((size_t) (4 * part), 0.0f);
        for (int p = 0; p < parts; ++p)
        {
            std::fill (buffer.begin(), buffer.end(), 0.0f);
            std::copy_n (h.begin() + p * part, part, buffer.begin());
            transform.performRealOnlyForwardTransform (buffer.data(), true);
            std::copy_n (buffer.begin(), stride, s.begin() + (std::ptrdiff_t) (stride * (size_t) p));
        }
    }
}

std::shared_ptr<const DreamerCab::Set> DreamerCab::setFor (double rate, Bank bank)
{
    static std::mutex lock;
    static std::map<std::pair<int, int>, std::weak_ptr<const Set>> cache;   // some quando o último bloco nesse banco e taxa sai
    const std::scoped_lock guard (lock);
    auto& entry = cache[{ (int) bank, juce::roundToInt (rate) }];
    auto found = entry.lock();
    if (found == nullptr)
    {
        found = std::make_shared<const Set> (rate, bank);
        entry = found;
    }
    return found;
}

// ---------------------------------------------------------------------------------------------------------------------------- áudio
void DreamerCab::prepare (double sampleRate)
{
    prepare (sampleRate, Bank::dreamer);
}

void DreamerCab::prepare (double sampleRate, Bank which)
{
    bank = which;
    sampleRate = sampleRate > 0.0 ? sampleRate : irRate;
    set = setFor (sampleRate, bank);
    const auto part = (size_t) set->part;
    fft = std::make_unique<juce::dsp::FFT> (juce::roundToInt (std::log2 (2.0 * set->part)));
    input.assign (2 * part, 0.0f);
    history.assign ((2 * part + 2) * (size_t) set->parts, 0.0f);
    work.assign (4 * part, 0.0f);
    for (auto* v : { &tailNow, &tailNext, &outNow, &outNext }) v->assign (part, 0.0f);
    fadeLength = juce::jmax (1, juce::roundToInt (0.02 * sampleRate));
    reset();
}

void DreamerCab::reset() noexcept
{
    for (auto* v : { &input, &history, &tailNow, &tailNext }) std::fill (v->begin(), v->end(), 0.0f);
    filled = newest = fadeLeft = 0;
    fresh = true;
}

void DreamerCab::setSetup (int index) noexcept
{
    wanted = juce::jlimit (0, count (bank) - 1, index);
    if (std::exchange (fresh, false))
        current = next = wanted;
}

/** O que as partições 1 em diante da IR somam na partição de saída atual, a partir do que já entrou. */
void DreamerCab::computeTail (int index, std::vector<float>& tail) noexcept
{
    const int part = set->part, parts = set->parts, stride = 2 * part + 2;
    std::fill (work.begin(), work.end(), 0.0f);
    for (int p = 1; p < parts; ++p)
    {
        int at = newest - (p - 1);
        if (at < 0) at += parts;
        addProduct (work.data(), history.data() + at * stride, set->spectra[(size_t) index].data() + p * stride, part + 1);
    }
    fft->performRealOnlyInverseTransform (work.data());
    std::copy_n (work.begin() + part, part, tail.begin());   // sobreposição e descarte: só a segunda metade vale
}

void DreamerCab::finishPartition() noexcept
{
    const int part = set->part, stride = 2 * part + 2;
    std::copy (input.begin(), input.end(), work.begin());
    std::fill (work.begin() + 2 * part, work.end(), 0.0f);
    fft->performRealOnlyForwardTransform (work.data(), true);
    newest = (newest + 1) % set->parts;
    std::copy_n (work.begin(), stride, history.begin() + newest * stride);
    std::copy_n (input.begin() + part, part, input.begin());
    std::fill (input.begin() + part, input.end(), 0.0f);
    filled = 0;
    computeTail (current, tailNow);
    if (fadeLeft > 0) computeTail (next, tailNext);
}

void DreamerCab::process (float* x, int numSamples) noexcept
{
    const int part = set->part;
    if (fadeLeft == 0 && wanted != current)
    {
        next = wanted;
        fadeLeft = fadeLength;
        computeTail (next, tailNext);   // a IR nova já entra com a cauda do que tocou antes
    }
    for (int pos = 0; pos < numSamples;)
    {
        const int n = juce::jmin (numSamples - pos, part - filled);
        for (int i = 0; i < n; ++i)
            input[(size_t) (part + filled + i)] = std::isfinite (x[pos + i]) ? x[pos + i] : 0.0f;   // um NaN ficaria no espectro

        const auto render = [&] (int index, const std::vector<float>& tail, std::vector<float>& out)
        {
            std::copy_n (tail.begin() + filled, n, out.begin());
            const float* h = set->ir[(size_t) index].data();
            for (int i = 0; i < part; ++i)
                juce::FloatVectorOperations::addWithMultiply (out.data(), input.data() + part + filled - i, h[i], n);
        };
        render (current, tailNow, outNow);
        if (fadeLeft > 0)
        {
            render (next, tailNext, outNext);
            for (int i = 0; i < n; ++i)
            {
                const float g = (float) fadeLeft / (float) fadeLength;
                outNow[(size_t) i] = outNext[(size_t) i] + g * (outNow[(size_t) i] - outNext[(size_t) i]);
                if (fadeLeft > 0) --fadeLeft;
            }
        }
        std::copy_n (outNow.begin(), n, x + pos);
        if (fadeLeft == 0 && next != current)
        {
            current = next;
            std::copy (tailNext.begin(), tailNext.end(), tailNow.begin());
        }
        pos += n;
        filled += n;
        if (filled == part) finishPartition();
    }
}
