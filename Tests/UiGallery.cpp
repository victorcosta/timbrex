// Galeria da UI: monta os componentes em vários estados, confere nome/valor acessíveis e comportamento,
// e grava PNGs (renderização offscreen por software, sem abrir janela).
//   uso: TimbrexUiGallery [pasta-de-saída]     (padrão /tmp/timbrex-ui)

#include <BinaryData.h>
#include <map>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "dsp/DreamerCab.h"
#include "OneShotServer.h"
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Text.h"
#include "ui/AppIcon.h"
#include "ui/Calibration.h"
#include "ui/Icons.h"
#include "ui/LookAndFeel.h"
#include "ui/Preferences.h"
#include "ui/components/BlockCard.h"
#include "ui/components/Footswitch.h"
#include "ui/components/IconButton.h"
#include "ui/components/Knob.h"
#include "ui/components/Meter.h"
#include "ui/components/PathPoint.h"
#include "ui/panels/ChainView.h"
#include "ui/panels/BlockPanel.h"
#include "ui/panels/BlockSelector.h"
#include "ui/panels/LibraryBrowser.h"
#include "ui/panels/Onboarding.h"
#include "ui/panels/PresetBrowser.h"
#include "ui/panels/StatusBar.h"
#include "ui/panels/TopBar.h"

using namespace Theme;

// Acesso de teste ao custo medido dos blocos (friend em PluginProcessor.h e Block.h).
struct TimbrexProcessorTestAccess
{
    static void setLoad (TimbrexProcessor& p, const juce::String& id, float mean, float excess)
    {
        p.findBlock (id)->meanLoad.store (mean);
        p.findBlock (id)->excessLoad.store (excess);
    }
    static void addLateBlocks (TimbrexProcessor& p, int n) { p.lateBlocks.fetch_add (n); }
};

namespace
{
    int failures = 0;

    void check (bool ok, const juce::String& what)
    {
        std::cout << (ok ? "  ok    " : "  FALHA ") << what << "\n";
        if (! ok)
            ++failures;
    }

    void check (bool ok, const char* what) { check (ok, juce::String::fromUTF8 (what)); }   // rótulo literal com acento

    /** Roda a interface até `done`, por no máximo 5 s: no CI um tempo fixo não basta. */
    void waitFor (const std::function<bool()>& done)
    {
        for (int i = 0; i < 100 && ! done(); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
    }

    /** Deixa a interface assentar: 250 ms e pelo menos 7 voltas de um timer igual ao do editor (30 Hz; ele relê a cadeia a cada 3).
        Numa máquina lenta só o tempo não basta: desenhar gasta os 250 ms antes de o editor reagir. */
    void settleUi()
    {
        struct Ticks final : juce::Timer
        {
            Ticks() { startTimerHz (30); }
            void timerCallback() override { ++count; }
            int count = 0;
        } ticks;
        const auto start = juce::Time::getMillisecondCounterHiRes();
        const auto elapsed = [start] { return juce::Time::getMillisecondCounterHiRes() - start; };
        while (elapsed() < 250.0 || (ticks.count < 7 && elapsed() < 5000.0))
            juce::MessageManager::getInstance()->runDispatchLoopUntil (20);
    }

    juce::MouseEvent makeEvent (juce::Component& c, juce::Point<float> pos, juce::ModifierKeys mods = {},
                                juce::Point<float> downPos = {}, bool dragged = false)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), pos, mods,
                 juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                 juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                 juce::MouseInputSource::defaultTiltY, &c, &c, now, downPos, now, 1, dragged };
    }

    void pump() { juce::MessageManager::getInstance()->runDispatchLoopUntil (40); }

    void savePng (juce::Component& c, const juce::File& file, float scale = 2.0f)
    {
        auto image = c.createComponentSnapshot (c.getLocalBounds(), true, scale);
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat().writeImageToStream (image, out);
        std::cout << "  png   " << file.getFullPathName() << " (" << image.getWidth() << "x" << image.getHeight() << ")\n";
    }

    /** Componente que se pinta com uma função: para forçar hover/pressionado chamando paintButton direto. */
    struct Cell final : juce::Component
    {
        Cell (int w, int h, std::function<void (juce::Graphics&)> f) : fn (std::move (f)) { setSize (w, h); }
        void paint (juce::Graphics& g) override { fn (g); }
        std::function<void (juce::Graphics&)> fn;
    };

    /** Quadro com legendas. */
    struct Board final : juce::Component
    {
        struct Caption { juce::String text; juce::Rectangle<int> area; bool heading; };
        std::vector<Caption> captions;
        std::vector<std::unique_ptr<juce::Component>> owned;

        void paint (juce::Graphics& g) override
        {
            g.fillAll (Colours::bgBase);
            for (auto& c : captions)
            {
                g.setFont (font (c.heading ? Type::label : Type::small));
                g.setColour (c.heading ? Colours::accent : Colours::textSecondary);
                g.drawFittedText (c.heading ? labelText (c.text) : c.text, c.area,
                                  c.heading ? juce::Justification::centredLeft : juce::Justification::centred, 2);
            }
        }

        template <typename T>
        T& add (std::unique_ptr<T> c, int x, int y, const juce::String& caption = {}, int captionW = 0)
        {
            auto& ref = *c;
            ref.setTopLeftPosition (x, y);
            addAndMakeVisible (ref);
            if (caption.isNotEmpty())
                captions.push_back ({ caption, { x + ref.getWidth() / 2 - (captionW ? captionW : ref.getWidth()) / 2,
                                                 y + ref.getHeight() + 2, captionW ? captionW : ref.getWidth(), 28 }, false });
            owned.push_back (std::move (c));
            return ref;
        }

        void heading (const juce::String& t, int y, int x = 24) { captions.push_back ({ t, { x, y, 600, 20 }, true }); }
    };

    juce::String ptBr (double v, int decimals, const juce::String& unit)
    {
        return juce::String (v, decimals).replace (".", ",").replace ("-", juce::String::fromUTF8 ("\xe2\x88\x92")) + unit;
    }

    std::unique_ptr<ui::Knob> makeKnob (const juce::String& name, double value, double def, Category cat,
                                        ui::Knob::Size size = ui::Knob::Size::large)
    {
        auto k = std::make_unique<ui::Knob> (name, size);
        k->setRange (-24.0, 24.0, 0.1);
        k->setDoubleClickReturnValue (true, def);
        k->textFromValueFunction = [] (double v) { return ptBr (v, 1, " dB"); };
        k->valueFromTextFunction = [] (const juce::String& t) { return t.replace (",", ".").getDoubleValue(); };
        k->setValue (value, juce::dontSendNotification);
        k->setCategory (cat);
        k->setSize (k->getPreferredSize().x, k->getPreferredSize().y);
        return k;
    }

    // -----------------------------------------------------------------------
    void testBehaviour()
    {
        std::cout << "Comportamento e acessibilidade\n";

        // O JUCE so cria o handler de acessibilidade quando o componente esta numa janela (peer).
        juce::Component host;
        host.setSize (600, 400);
        host.addToDesktop (0);
        host.setVisible (false);
        const bool hasPeer = host.getPeer() != nullptr;
        if (! hasPeer)
            std::cout << "  info  sem janela disponivel: checagens de acessibilidade puladas\n";

        const auto handlerOf = [&] (juce::Component& c) -> juce::AccessibilityHandler*
        {
            host.addAndMakeVisible (c);
            return c.getAccessibilityHandler();
        };
        const auto acc = [&] (bool ok, const juce::String& what) { if (hasPeer) check (ok, what); };

        // fonte Inter embutida, com algarismos tabulares no type.value
        check (Theme::typeface (400)->getName().containsIgnoreCase ("Inter"), "fonte embutida e' a Inter: " + Theme::typeface (400)->getName());
        {
            const auto w = [] (Type t, const char* s) { return juce::GlyphArrangement::getStringWidthInt (font (t), s); };
            check (w (Type::value, "1111") == w (Type::value, "0000"), "type.value usa algarismos tabulares ('1111' e '0000' com a mesma largura)");
            check (w (Type::body, "1111") != w (Type::body, "0000"), "type.body continua proporcional (controle do teste anterior)");
        }

        check (labelText ("repeti\u00e7\u00f5es"_u) == "REPETI\u00c7\u00d5ES"_u, "labelText: caixa alta com acentos ('repeti\u00e7\u00f5es' -> 'REPETI\u00c7\u00d5ES')"_u);

        // contraste >= 4,5:1 dos textos principais
        {
            const auto ratio = [] (juce::Colour a, juce::Colour b)
            {
                const auto lum = [] (juce::Colour c)
                {
                    const auto f = [] (float x) { return x <= 0.03928f ? x / 12.92f : std::pow ((x + 0.055f) / 1.055f, 2.4f); };
                    return 0.2126f * f (c.getFloatRed()) + 0.7152f * f (c.getFloatGreen()) + 0.0722f * f (c.getFloatBlue());
                };
                const auto la = lum (a), lb = lum (b);
                return (juce::jmax (la, lb) + 0.05f) / (juce::jmin (la, lb) + 0.05f);
            };
            bool primary = true, secondary = true;
            for (auto bg : { Colours::bgSunken, Colours::bgBase, Colours::bgRaised, Colours::bgPanel, Colours::bgHover })
            {
                primary   = primary   && ratio (Colours::textPrimary, bg) >= 4.5f;
                secondary = secondary && ratio (Colours::textSecondary, bg) >= 4.5f;
            }
            check (primary && secondary, "text.primary e text.secondary >= 4,5:1 sobre todos os fundos");
            check (ratio (Colours::textOnAccent, Colours::accent) >= 4.5f, "texto sobre acento >= 4,5:1");
            std::cout << "  info  text.muted sobre bg.raised = " << ratio (Colours::textMuted, Colours::bgRaised)
                      << ":1, sobre bg.panel = " << ratio (Colours::textMuted, Colours::bgPanel) << ":1 (abaixo de 4,5)\n";
        }

        // Knob
        {
            auto k = makeKnob ("Gain", 3.5, 0.0, Category::drive);
            k->setTitle ("Input Gain");
            auto* h = handlerOf (*k);
            acc (h != nullptr, "knob tem handler de acessibilidade");
            if (h != nullptr)
            {
                check (h->getTitle() == "Input Gain", "knob: nome acessivel = " + h->getTitle());
                check (h->getValueInterface() != nullptr && h->getValueInterface()->getCurrentValueAsString() == juce::String ("3,5 dB"),
                       "knob: valor lido pelo leitor de tela = '" + (h->getValueInterface() ? h->getValueInterface()->getCurrentValueAsString() : juce::String()) + "'");
                check (h->getRole() == juce::AccessibilityRole::slider, "knob: papel 'slider'");
            }
            check (k->getWantsKeyboardFocus(), "knob aceita foco de teclado");

            k->setValue (0.0, juce::dontSendNotification);
            check (k->keyPressed (juce::KeyPress (juce::KeyPress::rightKey)) && std::abs (k->getValue() - 0.1) < 1e-6, "knob: seta direita aumenta um passo");
            k->mouseDoubleClick (makeEvent (*k, { 36, 36 }));
            check (std::abs (k->getValue()) < 1e-9, "knob: duplo clique volta ao padrao");

            auto plain = makeKnob ("A", 0.0, 0.0, Category::amp);
            auto fine  = makeKnob ("B", 0.0, 0.0, Category::amp);
            const auto drag = [] (ui::Knob& knob, bool shift)
            {
                const auto mods = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | (shift ? juce::ModifierKeys::shiftModifier : 0));
                knob.mouseDown (makeEvent (knob, { 48, 36 }, mods, { 48, 36 }));
                knob.mouseDrag (makeEvent (knob, { 48, 11 }, mods, { 48, 36 }, true));   // 25 px para cima
                const auto v = knob.getValue();
                knob.mouseUp (makeEvent (knob, { 48, 11 }, {}, { 48, 36 }, true));
                return v;
            };
            const double normal = drag (*plain, false), shifted = drag (*fine, true);
            check (normal > 1.0 && shifted > 0.0 && std::abs (normal / shifted - 10.0) < 0.5,
                   "knob: Shift da ajuste fino 10x menor (" + juce::String (normal, 2) + " dB contra " + juce::String (shifted, 2) + " dB)");

            auto typed = makeKnob ("C", 0.0, 0.0, Category::amp);
            typed->mouseDown (makeEvent (*typed, { 48, 36 }, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier)));
            juce::TextEditor* editor = nullptr;
            for (auto* c : typed->getChildren())
                if (auto* te = dynamic_cast<juce::TextEditor*> (c))
                    editor = te;
            check (editor != nullptr && editor->isVisible(), "knob: clique direito abre o campo de valor");
            if (editor != nullptr)
            {
                editor->setText ("-12,0", false);
                editor->onReturnKey();
                check (std::abs (typed->getValue() + 12.0) < 1e-6 && ! editor->isVisible(), "knob: valor digitado ('-12,0') aplicado e campo fechado");
            }
        }

        // Footswitch
        {
            ui::Footswitch fs ("Drive");
            fs.setSize (30, 30);
            auto* h = handlerOf (fs);
            acc (h != nullptr && h->getTitle() == "Turn on/off Drive", "footswitch: nome acessivel = " + (h ? h->getTitle() : juce::String()));
            check (fs.getWantsKeyboardFocus(), "footswitch aceita foco de teclado");
            acc (h != nullptr && h->getActions().invoke (juce::AccessibilityActionType::toggle) && fs.getToggleState(), "footswitch: acao 'toggle' do leitor de tela liga o bloco");
            fs.setToggleState (false, juce::dontSendNotification);
            fs.triggerClick();   // postCommandMessage: assíncrono, pode levar mais de um pump() num runner carregado
            for (int tries = 0; tries < 25 && ! fs.getToggleState(); ++tries)
                pump();
            check (fs.getToggleState(), "footswitch: clique alterna o estado");
        }

        // IconButton
        {
            ui::IconButton b (Icons::Id::undo, "Undo");
            auto* h = handlerOf (b);
            acc (h != nullptr && h->getTitle() == "Undo", "icon button: nome acessivel = Undo");
            check (b.getWantsKeyboardFocus(), "icon button aceita foco de teclado");
            check (b.getWidth() == 32 && b.getHeight() == 32, "icon button: 32x32");
        }

        // Meter
        {
            ui::Meter m ("Input");
            auto* h = handlerOf (m);
            acc (h != nullptr && h->getTitle() == "Input", "medidor: nome acessivel = Input");
            check (m.getWantsKeyboardFocus(), "medidor aceita foco de teclado");
            check (std::abs (ui::Meter::dbToProportion (0.0f) - 1.0f) < 1e-6f && std::abs (ui::Meter::dbToProportion (-48.0f)) < 1e-6f
                       && std::abs (ui::Meter::dbToProportion (-24.0f) - 0.5f) < 1e-6f, "medidor: escala -48..0 dB");

            m.update (0.25f, 0.1f, 0.0, 1000.0);
            check (std::abs (m.getPeakDb() - (-12.04f)) < 0.1f, "medidor: pico 0,25 = -12 dB");
            m.update (0.0f, 0.0f, 0.5, 1500.0);
            check (std::abs (m.getPeakDb() - (-32.04f)) < 0.1f, "medidor: queda suave de 40 dB/s (0,5 s = -20 dB)");
            m.update (1.0f, 0.5f, 0.033, 2000.0);
            check (m.isClipHeld (2000.0) && m.isClipHeld (3999.0) && ! m.isClipHeld (4001.0), "medidor: clip retido por 2 s");
            m.mouseDown (makeEvent (m, { 5, 5 }));
            check (! m.isClipHeld (2100.0), "medidor: clique zera o clip");
            m.update (1.0f, 0.5f, 0.033, 5000.0);
            check (m.keyPressed (juce::KeyPress (juce::KeyPress::returnKey)) && ! m.isClipHeld (5100.0), "medidor: Enter zera o clip");
        }

        // Cartao de bloco
        {
            ui::BlockCard card ("Amp", Category::amp);
            card.setKeyValue ("JCM800 Crunch");
            auto* h = handlerOf (card);
            acc (h != nullptr && h->getTitle() == "Amp" && h->getRole() == juce::AccessibilityRole::button, "cartao: nome acessivel e papel 'button'");
            check (card.getWantsKeyboardFocus(), "cartao aceita foco de teclado");
            check (card.getDescription().contains ("JCM800 Crunch") && card.getDescription().contains (", on"), "cartao: descricao = '" + card.getDescription() + "'");

            int selected = 0;
            card.onSelect = [&] { ++selected; };
            acc (h != nullptr && h->getActions().invoke (juce::AccessibilityActionType::press) && selected == 1, "cartao: acao 'press' seleciona");
            card.keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
            check (selected >= 1, "cartao: Enter seleciona");
            card.setSelected (true);
            acc (card.getAccessibilityHandler() != nullptr && card.getAccessibilityHandler()->getCurrentState().isSelected(), "cartao: estado 'selecionado' exposto ao leitor de tela");

            card.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
            pump();
            check (! card.isBlockOn() && std::abs (card.getAlpha() - 0.5f) < 0.01f && card.getDescription().contains (", off"),
                   "cartao: Espaco desliga, opacidade 50%, descricao atualizada");
            card.setDragging (true);
            check (std::abs (card.getAlpha() - 0.85f) < 0.01f && ! card.getTransform().isIdentity(), "cartao: arrastando = 85% e girado");
            card.setDragging (false);
            check (card.getTransform().isIdentity(), "cartao: soltar desfaz a rotacao");
        }
    }

    // -----------------------------------------------------------------------
    void buildComponentsBoard (const juce::File& dir)
    {
        Board b;
        b.setSize (1100, 1010);
        b.heading ("Knob (L 72 px, S 36 px)", 12);

        int x = 24;
        const int y = 40;
        auto step = [&] (ui::Knob& k) { x += k.getWidth() + 16; };

        auto& k1 = b.add (makeKnob ("Gain", 3.5, 0.0, Category::amp), x, y, "normal"); step (k1);
        auto& k2 = b.add (makeKnob ("Drive", 8.0, 0.0, Category::drive), x, y, "foco de teclado (rotulo vira valor)"); k2.focusGained (juce::Component::focusChangedByTabKey); step (k2);
        auto& k3 = b.add (makeKnob ("Time", -24.0, 0.0, Category::delay), x, y, "no minimo"); step (k3);
        auto& k4 = b.add (makeKnob ("Mix", 24.0, 0.0, Category::reverb), x, y, "no maximo"); step (k4);
        auto& k5 = b.add (makeKnob ("Tone", -10.0, 0.0, Category::eq), x, y, "desabilitado"); k5.setEnabled (false); step (k5);
        auto& k6 = b.add (makeKnob ("Mod", 12.0, 0.0, Category::modulation, ui::Knob::Size::small), x, y + 10, "S (36 px)"); step (k6);
        auto& k7 = b.add (makeKnob ("Pitch", 6.0, 0.0, Category::pitch, ui::Knob::Size::small), x, y + 10, "S"); step (k7);
        auto& k8 = b.add (makeKnob ("Valor", 0.0, 0.0, Category::cabinet), x, y, "clique direito: digitar");
        k8.mouseDown (makeEvent (k8, { 48, 36 }, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier)));

        b.heading ("Footswitch (30 px, LED na cor da categoria)", 196);
        const auto fsCell = [&] (const juce::String& cap, Category cat, bool on, bool over, bool down, bool focus, bool enabled, int cx)
        {
            auto fs = std::make_shared<ui::Footswitch> ("Bloco");
            fs->setCategory (cat);
            fs->setToggleState (on, juce::dontSendNotification);
            fs->setEnabled (enabled);
            if (focus) fs->focusGained (juce::Component::focusChangedByTabKey);
            fs->setSize (44, 44);
            b.add (std::make_unique<Cell> (44, 44, [fs, over, down] (juce::Graphics& g) { fs->paintButton (g, over, down); }), cx, 226, cap, 80);
        };
        fsCell ("ligado", Category::amp, true, false, false, false, true, 24);
        fsCell ("desligado", Category::amp, false, false, false, false, true, 124);
        fsCell ("hover", Category::drive, true, true, false, false, true, 224);
        fsCell ("pressionado", Category::delay, true, true, true, false, true, 324);
        fsCell ("foco de teclado", Category::reverb, true, false, false, true, true, 424);
        fsCell ("desabilitado", Category::modulation, true, false, false, false, false, 524);

        b.heading ("IconButton (32 px, icone de 16 px)", 316);
        const auto ibCell = [&] (const juce::String& cap, Icons::Id icon, bool toggled, bool over, bool down, bool focus, bool enabled, int cx)
        {
            auto btn = std::make_shared<ui::IconButton> (icon, cap);
            btn->setClickingTogglesState (true);
            btn->setToggleState (toggled, juce::dontSendNotification);
            btn->setEnabled (enabled);
            if (focus) btn->focusGained (juce::Component::focusChangedByTabKey);
            b.add (std::make_unique<Cell> (32, 32, [btn, over, down] (juce::Graphics& g) { btn->paintButton (g, over, down); }), cx, 346, cap, 80);
        };
        ibCell ("normal", Icons::Id::undo, false, false, false, false, true, 24);
        ibCell ("hover", Icons::Id::redo, false, true, false, false, true, 124);
        ibCell ("pressionado", Icons::Id::save, false, true, true, false, true, 224);
        ibCell ("ligado (toggle)", Icons::Id::tuner, true, false, false, false, true, 324);
        ibCell ("foco", Icons::Id::settings, false, false, false, true, true, 424);
        ibCell ("desabilitado", Icons::Id::undo, false, false, false, false, false, 524);
        {
            int ix = 640;
            for (auto id : { Icons::Id::chevronLeft, Icons::Id::chevronRight, Icons::Id::plus, Icons::Id::chevronDown, Icons::Id::search, Icons::Id::trash })
            {
                auto d = std::make_shared<Icons::Cached>();
                b.add (std::make_unique<Cell> (32, 32, [d, id] (juce::Graphics& g) { d->draw (g, id, Colours::textSecondary, { 8, 8, 16, 16 }); }), ix, 346);
                ix += 40;
            }
        }

        b.heading ("Medidor (10 px): silencio, -12/-18, -3/-9, clip", 412);
        const auto meterCell = [&] (const juce::String& cap, float peak, float rms, int cx)
        {
            auto m = std::make_unique<ui::Meter> (cap);
            m->update (peak, rms, 0.0, juce::Time::getMillisecondCounterHiRes());
            b.add (std::move (m), cx, 440, cap, 64);
        };
        meterCell ("silencio", 0.001f, 0.0005f, 40);
        meterCell ("-12/-18", 0.25f, 0.125f, 120);
        meterCell ("-3/-9", 0.7f, 0.35f, 200);
        meterCell ("clip", 1.0f, 0.6f, 280);

        b.heading ("Cartao de bloco (132x176, margem de 12 px para sombra e halo)", 628);
        const auto card = [&] (const juce::String& cap, const juce::String& name, Category cat, const juce::String& value, int cx, int cy)
            -> ui::BlockCard&
        {
            auto c = std::make_unique<ui::BlockCard> (name, cat);
            c->setKeyValue (value);
            return b.add (std::move (c), cx, cy, cap);
        };
        const int cy = 652;
        auto& c1 = card ("normal", "Amp", Category::amp, "JCM800 Crunch", 12, cy);
        auto& c2 = card ("hover", "Drive", Category::drive, "Drive 4,2", 168, cy);
        c2.mouseEnter (makeEvent (c2, { 60, 60 }));
        auto& c3 = card ("selecionado", "Delay", Category::delay, "380 ms \u00b7 22%"_u, 324, cy);
        c3.setSelected (true);
        auto& c4 = card ("desligado (50%)", "Hall", Category::reverb, "Mix 18%", 480, cy);
        c4.getFootswitch().setToggleState (false, juce::sendNotification);
        auto& c5 = card ("arrastando", "Cab", Category::cabinet, "4x12 V30 \u00b7 SM57"_u, 636, cy);
        c5.setDragging (true);
        auto& c6 = card ("foco de teclado", "Gate", Category::dynamics, "-62,0 dB", 792, cy);
        c6.focusGained (juce::Component::focusChangedByTabKey);
        auto& c7 = card ("destino + arquivo por cima", "Cab", Category::cabinet, "Arraste um .wav", 948, cy);
        c7.setDropBefore (true);
        c7.setFileDropHint (true);
        (void) c1;

        b.heading ("Icones de bloco (24 px) e cores por categoria", 904);
        {
            int ix = 24;
            for (auto cat : { Category::dynamics, Category::drive, Category::amp, Category::cabinet, Category::eq,
                              Category::modulation, Category::delay, Category::reverb, Category::pitch })
            {
                auto d = std::make_shared<Icons::Cached>();
                b.add (std::make_unique<Cell> (72, 72, [d, cat] (juce::Graphics& g)
                {
                    g.setColour (Colours::bgRaised);
                    g.fillRoundedRectangle (0, 0, 72, 72, Radius::card);
                    d->draw (g, Icons::forCategory (cat), categoryColour (cat), { 24, 14, 24, 24 });
                    g.setColour (categoryColour (cat));
                    g.fillRoundedRectangle (14, 52, 44, 4, 2);
                }), ix, 932);
                ix += 84;
            }
        }

        savePng (b, dir.getChildFile ("componentes.png"));
    }

    // -----------------------------------------------------------------------
    struct Rows final : juce::ListBoxModel
    {
        int getNumRows() override { return 14; }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
        {
            TimbrexLookAndFeel::drawListRow (g, w, h, selected);
            g.setFont (font (Type::body));
            g.setColour (Colours::textPrimary);
            g.drawText (juce::String::fromUTF8 (row % 2 ? "Plexi Lead" : "JCM800 Crunch") + " " + juce::String (row + 1),
                        Space::m, 0, w - 2 * Space::m, h, juce::Justification::centredLeft);
        }
    };

    void buildLookAndFeelBoard (const juce::File& dir, TimbrexLookAndFeel& lnf)
    {
        Board b;
        b.setSize (1100, 780);

        b.heading ("Botoes (TextButton): normal, primario, hover, pressionado, desabilitado, ligado", 12);
        {
            int x = 24;
            const auto button = [&] (const juce::String& cap, bool primary, bool hover, bool down, bool enabled, bool toggled)
            {
                auto btn = std::make_shared<juce::TextButton> (primary ? juce::String ("Save") : juce::String ("Tuner"));
                btn->setLookAndFeel (&lnf);
                if (primary) btn->setColour (juce::TextButton::buttonColourId, Colours::accent);
                btn->setClickingTogglesState (true);
                btn->setToggleState (toggled, juce::dontSendNotification);
                btn->setEnabled (enabled);
                btn->setSize (96, 32);
                b.add (std::make_unique<Cell> (96, 32, [btn, hover, down] (juce::Graphics& g)
                {
                    btn->getLookAndFeel().drawButtonBackground (g, *btn, btn->findColour (juce::TextButton::buttonColourId), hover, down);
                    btn->getLookAndFeel().drawButtonText (g, *btn, hover, down);
                }), x, 40, cap, 110);
                x += 120;
            };
            button ("normal", false, false, false, true, false);
            button ("primario", true, false, false, true, false);
            button ("primario hover", true, true, false, true, false);
            button ("hover", false, true, false, true, false);
            button ("pressionado", false, true, true, true, false);
            button ("desabilitado", false, false, false, false, false);
            button ("ligado (toggle)", false, false, false, true, true);
        }

        b.heading ("Interruptor (ToggleButton)", 110);
        {
            int x = 24;
            for (auto [cap, on, en] : { std::tuple<const char*, bool, bool> { "desligado", false, true }, { "ligado", true, true }, { "desabilitado", true, false } })
            {
                auto t = std::make_unique<juce::ToggleButton> (juce::String ("Enable block"));
                t->setLookAndFeel (&lnf);
                t->setToggleState (on, juce::dontSendNotification);
                t->setEnabled (en);
                t->setSize (150, 24);
                b.add (std::move (t), x, 140, cap);
                x += 190;
            }
        }

        b.heading ("Campo de texto e combo", 210);
        auto& te = b.add (std::make_unique<juce::TextEditor>(), 24, 240);
        te.setLookAndFeel (&lnf);
        te.setSize (220, 34);
        te.setIndents (34, 8);
        te.setText (juce::String::fromUTF8 ("Plexi"), false);
        te.setFont (font (Type::body));
        auto& te2 = b.add (std::make_unique<juce::TextEditor>(), 264, 240);
        te2.setLookAndFeel (&lnf);
        te2.setSize (220, 34);
        te2.setIndents (10, 8);
        te2.setTextToShowWhenEmpty (juce::String::fromUTF8 ("Search captures\xe2\x80\xa6"), Colours::textSecondary);
        te2.setFont (font (Type::body));
        b.add (std::make_unique<Cell> (16, 16, [] (juce::Graphics& g)
        {
            Icons::Cached c;
            c.draw (g, Icons::Id::search, Colours::textMuted, { 0, 0, 16, 16 });
        }), 36, 249);
        auto& combo = b.add (std::make_unique<juce::ComboBox>(), 504, 240);
        combo.setLookAndFeel (&lnf);
        combo.setSize (200, 34);
        combo.addItem ("All", 1);
        combo.addItem ("Favorites", 2);
        combo.setSelectedId (1, juce::dontSendNotification);

        b.heading ("Lista (ListBox) com rolagem", 300);
        Rows rows;
        auto& list = b.add (std::make_unique<juce::ListBox> ("lista", &rows), 24, 330);
        list.setLookAndFeel (&lnf);
        list.setRowHeight (TimbrexLookAndFeel::listRowHeight);
        list.setSize (330, 250);
        list.selectRow (2);
        b.add (std::make_unique<Cell> (330, 250, [] (juce::Graphics& g)
        {
            g.setColour (Colours::line);
            g.drawRoundedRectangle (juce::Rectangle<float> (330, 250).reduced (0.5f), Radius::panel, 1.0f);
        }), 24, 330);

        b.heading ("Menu (feito pelo LookAndFeel) e barra de rolagem", 300, 380);
        b.add (std::make_unique<Cell> (230, 250, [&lnf] (juce::Graphics& g)
        {
            lnf.drawPopupMenuBackground (g, 230, 250);
            struct Item { const char* text; const char* shortcut; bool sep, active, hl, ticked, sub; };
            const Item items[] = { { "Undo", "\xe2\x8c\x98Z", false, true, false, false, false },
                                   { "Redo", "\xe2\x87\xa7\xe2\x8c\x98Z", false, true, true, false, false },
                                   { "", "", true, true, false, false, false },
                                   { "Save preset", "\xe2\x8c\x98S", false, true, false, false, false },
                                   { "Favorite", "", false, true, false, true, false },
                                   { "Add block", "", false, true, false, false, true },
                                   { "Delete", "", false, true, false, false, false } };
            int y = lnf.getPopupMenuBorderSize();
            for (const auto& it : items)
            {
                int w = 0, h = 0;
                lnf.getIdealPopupMenuItemSize (juce::String::fromUTF8 (it.text), it.sep, -1, w, h);
                const auto trash = Icons::create (Icons::Id::trash, Colours::textSecondary);   // TBX-721
                lnf.drawPopupMenuItem (g, { 4, y, 222, h }, it.sep, it.active, it.hl, it.ticked, it.sub, juce::String::fromUTF8 (it.text),
                                       juce::String::fromUTF8 (it.shortcut), juce::String (it.text) == "Delete" ? trash.get() : nullptr, nullptr);
                y += h;
            }
            lnf.drawPopupMenuSectionHeader (g, { 4, y + 4, 222, 24 }, "Dynamics");
        }), 380, 330);
        auto& sb = b.add (std::make_unique<juce::ScrollBar> (true), 640, 330);
        sb.setLookAndFeel (&lnf);
        sb.setSize (10, 250);
        sb.setRangeLimits (0.0, 100.0);
        sb.setCurrentRange (20.0, 35.0);

        b.heading ("Tipografia (Inter)", 600);
        b.add (std::make_unique<Cell> (1000, 150, [] (juce::Graphics& g)
        {
            int y = 0;
            const auto line = [&] (Type t, const juce::String& s, int h)
            {
                g.setFont (font (t));
                g.setColour (t == Type::label || t == Type::small ? Colours::textSecondary : Colours::textPrimary);
                g.drawText (s, 0, y, 1000, h, juce::Justification::centredLeft);
                y += h;
            };
            line (Type::display, juce::String::fromUTF8 ("Amp NAM  \xc2\xb7  28 / 600"), 38);
            line (Type::title, juce::String::fromUTF8 ("Crunch Brit\xc3\xa2nico  \xc2\xb7  18 / 600"), 26);
            line (Type::body, juce::String::fromUTF8 ("Texto geral, itens de lista, acentua\xc3\xa7\xc3\xa3o  \xc2\xb7  14 / 400"), 22);
            line (Type::label, Theme::labelText (juce::String::fromUTF8 ("R\xc3\xb3tulo de knob  \xc2\xb7  12 / 500, caixa alta")), 18);
            line (Type::value, juce::String::fromUTF8 ("-12,0 dB   1111 / 0000 / 8888 (tabular)  \xc2\xb7  13 / 500"), 18);
            line (Type::small, juce::String::fromUTF8 ("Status e dicas  \xc2\xb7  11 / 400"), 16);
        }), 24, 630);

        savePng (b, dir.getChildFile ("lookandfeel.png"));
    }

    void buildTokensBoard (const juce::File& dir)
    {
        Board b;
        b.setSize (1100, 260);
        b.heading ("Tokens de cor (Theme.h)", 12);
        struct Sw { const char* name; juce::Colour c; };
        const Sw base[] = { { "bg.sunken", Colours::bgSunken }, { "bg.base", Colours::bgBase }, { "bg.raised", Colours::bgRaised },
                            { "bg.panel", Colours::bgPanel }, { "bg.hover", Colours::bgHover }, { "line", Colours::line },
                            { "line.strong", Colours::lineStrong }, { "text.primary", Colours::textPrimary },
                            { "text.secondary", Colours::textSecondary }, { "text.muted", Colours::textMuted },
                            { "accent", Colours::accent }, { "accent.hover", Colours::accentHover },
                            { "danger", Colours::danger }, { "success", Colours::success }, { "focus", Colours::focus } };
        const Sw cats[] = { { "dinamica", categoryColour (Category::dynamics) }, { "drive", categoryColour (Category::drive) },
                            { "amp", categoryColour (Category::amp) }, { "gabinete", categoryColour (Category::cabinet) },
                            { "eq", categoryColour (Category::eq) }, { "modulacao", categoryColour (Category::modulation) },
                            { "delay", categoryColour (Category::delay) }, { "reverb", categoryColour (Category::reverb) },
                            { "pitch", categoryColour (Category::pitch) } };
        const auto row = [&] (const Sw* sw, int n, int y)
        {
            for (int i = 0; i < n; ++i)
                b.add (std::make_unique<Cell> (64, 56, [s = sw[i]] (juce::Graphics& g)
                {
                    g.setColour (s.c);
                    g.fillRoundedRectangle (0, 0, 64, 40, 6.0f);
                    g.setColour (Colours::line);
                    g.drawRoundedRectangle (0.5f, 0.5f, 63.0f, 39.0f, 6.0f, 1.0f);
                    g.setFont (font (Type::small));
                    g.setColour (Colours::textSecondary);
                    g.drawText (s.name, 0, 42, 64, 14, juce::Justification::centred);
                }), 24 + i * 70, y);
        };
        row (base, 15, 40);
        row (cats, 9, 140);
        savePng (b, dir.getChildFile ("tokens.png"), 1.5f);
    }

    // -----------------------------------------------------------------------
    // Editor inteiro com o processor de verdade (TBX-304)
    template <typename T>
    std::vector<T*> findAll (juce::Component& root)
    {
        std::vector<T*> out;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            for (auto* child : c.getChildren())
            {
                if (! child->isVisible())
                    continue;
                if (auto* t = dynamic_cast<T*> (child))
                    out.push_back (t);
                walk (*child);
            }
        };
        walk (root);
        return out;
    }

    ui::Knob* knobNamed (juce::Component& root, const juce::String& name);   // definido abaixo; usado já nos shots do editor

    void buildEditorShots (const juce::File& dir)
    {
        std::cout << "Editor\n";
        const auto settle = [] { settleUi(); };   // timer do editor: 10 Hz
        TimbrexProcessor proc;
        proc.prepareToPlay (48000.0, 128);
        const auto model = juce::File (TIMBREX_EXAMPLE_MODELS).getChildFile ("wavenet_a1_standard.nam");
        check (proc.loadBlockFile ("amp1", model).isEmpty(), "captura de exemplo carregada no amp1");
        proc.setBlockEnabled ("room1", false);

        // um pouco de sinal para os medidores e a CPU
        juce::AudioBuffer<float> buffer (2, 128);
        juce::MidiBuffer midi;
        for (int b = 0; b < 40; ++b)
        {
            for (int i = 0; i < 128; ++i)
                buffer.setSample (0, i, 0.3f * std::sin ((float) (b * 128 + i) * 0.06f)), buffer.setSample (1, i, buffer.getSample (0, i));
            proc.processBlock (buffer, midi);
        }

        std::unique_ptr<juce::AudioProcessorEditor> base (proc.createEditor());
        auto& editor = *dynamic_cast<TimbrexEditor*> (base.get());
        editor.setSize (1280, 800);
        settle();

        check (editor.getSelectedBlock() == "amp1", "amp selecionado ao abrir: '" + editor.getSelectedBlock() + "'");
        check (findAll<ui::BlockCard> (editor).size() == 5, "5 cartões na cadeia padrão");
        check (findAll<juce::ToggleButton> (editor).size() == 1, "amp: 1 interruptor (Normalize)");
        const auto reverbOff = [&]
        {
            for (auto* c : findAll<ui::BlockCard> (editor))
                if (c->getName() == "Room")
                    return ! c->isBlockOn();
            return false;
        };
        check (reverbOff(), "reverb desligado no parâmetro aparece desligado no cartão");
        savePng (editor, dir.getChildFile ("editor.png"), 1.0f);

        editor.selectBlock ("delay1");
        settle();

        // TBX-312: volume de saída sempre na cadeia (fora do painel), ligado a ParamIDs::outputGain
        auto* outVol = knobNamed (editor, "Volume");
        check (outVol != nullptr, "volume de saída sempre visível na cadeia");
        if (outVol != nullptr)
        {
            auto* param = proc.apvts.getParameter (ParamIDs::outputGain);
            outVol->setValue (-12.0, juce::sendNotificationSync);
            check (param != nullptr && std::abs (param->convertFrom0to1 (param->getValue()) + 12.0f) < 0.15f,
                   "volume UI → APVTS (-12 dB)");
            param->setValueNotifyingHost (param->convertTo0to1 (0.0f));
            settle();
            check (std::abs (outVol->getValue()) < 0.15, "APVTS → volume UI (0 dB)");
            outVol->setValue (-6.0, juce::sendNotificationSync);   // volta ao padrão
        }

        std::vector<ui::Knob*> delayKnobs;
        for (auto* k : findAll<ui::Knob> (editor))
            if (k->getName() != "Volume")
                delayKnobs.push_back (k);
        check (delayKnobs.size() == 7, "delay: 7 knobs (" + juce::String ((int) delayKnobs.size()) + ")");
        check (! delayKnobs.empty() && delayKnobs[0]->getName() == "Time", "delay: primeiro knob Time");
        check (ui::decimalPoint ("-80.0 dB") == "-80.0 dB" && ui::decimalPoint ("v1.2.x") == "v1.2.x", "decimalPoint mantém ponto decimal para a interface em inglês");
        if (! delayKnobs.empty())
        {
            delayKnobs[0]->setValue (delayKnobs[0]->valueFromTextFunction ("300,5 ms"), juce::sendNotificationSync);
            check (std::abs (delayKnobs[0]->getValue() - 300.0) < 1.5, "knob: '300,5 ms' digitado (vírgula ainda aceita) vira ~300 ms (" + juce::String (delayKnobs[0]->getValue()) + ")");
            delayKnobs[0]->setValue (380.0, juce::sendNotificationSync);
        }
        {   // Tap tempo: toques a ~300 ms escrevem o Time (a batida)
            juce::TextButton* tapButton = nullptr;
            for (auto* b : findAll<juce::TextButton> (editor))
                if (b->getButtonText() == "Tap")
                    tapButton = b;
            check (tapButton != nullptr && tapButton->isVisible(), "delay: botão Tap no painel"_u);
            if (tapButton != nullptr)
            {
                for (int i = 0; i < 3; ++i)
                {
                    tapButton->onClick();
                    juce::Thread::sleep (300);
                }
                const float ms = proc.apvts.getRawParameterValue ("delay1.time")->load();
                check (ms >= 280.0f && ms < 480.0f, "Tap: toques a ~300 ms escrevem o Time (" + juce::String (ms, 0) + " ms)");  // folga: no CI o sleep(300) pode atrasar
                auto* time = proc.apvts.getParameter ("delay1.time");
                time->setValueNotifyingHost (time->convertTo0to1 (380.0f));

                // Rodapé "Echo: N ms" = Time x figura (Division)
                auto echoText = [&]
                {
                    for (auto* l : findAll<juce::Label> (editor))
                        if (l->getText().startsWith ("Echo:"))
                            return l->getText();
                    return juce::String();
                };
                const auto before = echoText();
                auto* division = proc.apvts.getParameter ("delay1.division");
                division->setValueNotifyingHost (division->convertTo0to1 (3.0f));   // 1/8 pontuada
                const auto after = echoText();
                division->setValueNotifyingHost (division->convertTo0to1 (2.0f));   // volta ao padrão 1/4
                check (before == "Echo: 380 ms" && after == "Echo: 285 ms", "delay: rodapé mostra o eco real (\"" + before + "\" em 1/4, \"" + after + "\" em 1/8 pontuada)"_u);
            }
        }
        savePng (editor, dir.getChildFile ("editor-delay.png"), 1.0f);

        {   // TBX-703: Dual Delay. O painel diz de onde vem o BPM, e o Tap só funciona quando o Tempo vale
            struct Host final : juce::AudioPlayHead
            {
                double bpm = 0.0;
                juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; if (bpm > 0.0) p.setBpm (bpm); return p; }
            } host;
            const auto run = [&] { juce::AudioBuffer<float> b (2, 128); b.clear(); juce::MidiBuffer m; proc.setPlayHead (&host); proc.processBlock (b, m); proc.setPlayHead (nullptr); settle(); };
            const auto label = [&] { for (auto* l : findAll<juce::Label> (editor)) if (l->getText().contains ("tempo:")) return l->getText(); return juce::String(); };
            const auto shot = [&] (const char* name)
            {
                savePng (editor, dir.getChildFile (juce::String ("editor-dualdelay-") + name + ".png"), 1.0f);
                editor.setSize (960, 600);
                settle();
                savePng (editor, dir.getChildFile (juce::String ("editor-dualdelay-") + name + "-960.png"), 1.0f);
                bool inside = true;   // nada cortado nem sobreposto no rodapé e no cabeçalho
                juce::Array<juce::Rectangle<int>> used;
                for (auto* c : findAll<juce::Component> (editor))
                    if (c->isVisible() && (dynamic_cast<juce::ComboBox*> (c) != nullptr || dynamic_cast<juce::ToggleButton*> (c) != nullptr || c->getName() == "Tap"))
                        if (auto* panel = c->findParentComponentOfClass<ui::BlockPanel>())
                        {
                            const auto r = panel->getLocalArea (c, c->getLocalBounds());
                            inside = inside && panel->getLocalBounds().reduced (Theme::Space::l).contains (r);
                            for (const auto& u : used)
                                inside = inside && ! u.intersects (r);
                            used.add (r);
                        }
                check (inside && used.size() >= 5, juce::String ("Dual Delay (") + name + ") a 960x600: Tap, Sync, Mode, Division L e Division R inteiros, sem sobreposição"_u);
                editor.setSize (1280, 800);
                settle();
            };
            proc.prepareToPlay (48000.0, 128);
            const auto id = proc.addBlock ("dualdelay");
            editor.selectBlock (id);
            settle();
            const auto button = [&] { for (auto* b : findAll<juce::TextButton> (editor)) if (b->getButtonText() == "Tap") return b; return (juce::TextButton*) nullptr; };
            check (findAll<ui::Knob> (editor).size() == 6 && knobNamed (editor, "Tempo") != nullptr, "Dual Delay: 5 knobs (e o Volume da cadeia)");
            auto* sync = proc.apvts.getParameter (id + ".sync");
            check (label().startsWith ("Timbrex tempo: 120 BPM") && ! button()->isEnabled() && ! knobNamed (editor, "Tempo")->isEnabled(), "com Sync e sem host: o BPM do Timbrex, e Tap e Tempo do bloco desativados ('"_u + label() + "')");
            sync->setValueNotifyingHost (0.0f);
            waitFor ([&] { return label().startsWith ("Manual"); });
            check (label() == "Manual tempo: 120 BPM\nL 375 ms"_u + " · "_u + "R 500 ms" && button() != nullptr && button()->isEnabled(), "sem Sync: Tempo manual, Tap ativo ('"_u + label() + "')");
            shot ("manual");
            for (int i = 0; i < 3; ++i)
            {
                button()->onClick();
                juce::Thread::sleep (300);
            }
            const float bpm = proc.apvts.getRawParameterValue (id + ".tempo")->load();
            check (bpm > 125.0f && bpm < 215.0f, "Tap a ~300 ms escreve o Tempo ("_u + juce::String (bpm, 1) + " BPM)");
            sync->setValueNotifyingHost (1.0f);
            host.bpm = 100.0;
            auto* mode = proc.apvts.getParameter (id + ".mode");
            mode->setValueNotifyingHost (1.0f);
            run();
            waitFor ([&] { return label().startsWith ("Host tempo") && ! button()->isEnabled(); });
            check (label() == "Host tempo: 100 BPM\nL 450 ms, then R +600 ms" && ! button()->isEnabled() && ! knobNamed (editor, "Tempo")->isEnabled() && button()->getTooltip().contains ("Sync"),
                   "com host: diz o BPM dele e desativa Tap e Tempo, com o motivo na dica ('"_u + label() + "')");
            shot ("host");
            host.bpm = 0.0;
            run();
            waitFor ([&] { return label().contains ("last received"); });
            check (label().startsWith ("Host tempo: 100 BPM (last received)") && ! button()->isEnabled(), "host parou de informar: avisa que é o último recebido ('"_u + label() + "')");
            auto* longest = proc.apvts.getParameter (id + ".divl");
            longest->setValueNotifyingHost (longest->convertTo0to1 (10.0f));   // "1/16 dotted", o nome mais comprido
            settle();
            shot ("held");
            sync->setValueNotifyingHost (0.0f);
            settle();
            check (label().startsWith ("Manual tempo: ") && button()->isEnabled() && knobNamed (editor, "Tempo")->isEnabled(), "Sync desligado: volta ao Tempo manual e ao Tap"_u);
            proc.removeBlock (id);
            editor.selectBlock ("delay1");
            settle();
        }

        proc.setBlockEnabled ("room1", true);
        {   // TBX-415: um bloco por tipo de reverb, cada um só com os controles que usa (Room: Decay, Pre-Delay, Mix, Low Damp,
            // High Damp e Mod no rodapé; Spring: sem Pre-Delay, Low Damp e Mod, com Spin; Cloud: com Diffusion), a 1280 e a 960
            std::map<juce::String, int> knobs;
            for (const auto* type : { "room", "hall", "plate", "spring", "cloud" })
            {
                const juce::String id = juce::String (type) + "1";
                if (! proc.getChain().contains (id))
                    proc.addBlock (type);
                editor.selectBlock (id);
                settle();
                knobs[type] = findAll<ui::Knob> (editor).size();
                savePng (editor, dir.getChildFile ("editor-" + id + ".png"), 1.0f);
                editor.setSize (960, 600);
                settle();
                savePng (editor, dir.getChildFile ("editor-" + id + "-960.png"), 1.0f);
                editor.setSize (1280, 800);
                settle();
                if (id != "room1")
                    proc.removeBlock (id);
            }
            check (knobs["hall"] == knobs["room"] && knobs["plate"] == knobs["room"] && knobs["spring"] == knobs["room"] - 1
                   && knobs["cloud"] == knobs["room"] + 1, "reverbs: Spring com 1 knob a menos que a Room (sem Pre-Delay e Low Damp, com Spin), Cloud com 1 a mais (Diffusion)");
        }
        editor.selectBlock ("room1");
        settle();

        const auto added = proc.addBlock ("delay");
        settle();
        check (added == "delay2" && findAll<ui::BlockCard> (editor).size() == 6, "delay2 adicionado aparece como 6º cartão");
        check (! reverbOff(), "reverb religado no parâmetro aparece ligado");
        editor.selectBlock ("cab1");
        settle();
        savePng (editor, dir.getChildFile ("editor-cab.png"), 1.0f);

        editor.setTunerOpen (true);
        check (proc.getTuner().isActive(), "botão do afinador liga o Tuner");
        settle();
        savePng (editor, dir.getChildFile ("editor-afinador.png"), 1.0f);
        editor.setTunerOpen (false);
        check (! proc.getTuner().isActive(), "fechar desliga o Tuner");

        editor.setSize (960, 600);
        editor.selectBlock ("delay1");
        settle();
        savePng (editor, dir.getChildFile ("editor-960x600.png"), 1.0f);
    }
    // -----------------------------------------------------------------------
    // TBX-305 (arrastar e soltar) e os ajustes do painel (chorus, menu do +)
    ui::BlockCard* cardNamed (juce::Component& root, const juce::String& name)
    {
        for (auto* c : findAll<ui::BlockCard> (root))
            if (c->getName() == name)
                return c;
        return nullptr;
    }

    ui::Knob* knobNamed (juce::Component& root, const juce::String& name)
    {
        for (auto* k : findAll<ui::Knob> (root))
            if (k->getName() == name)
                return k;
        return nullptr;
    }

    void testInteractions (const juce::File& dir)
    {
        std::cout << "Arrastar e soltar, chorus e menu do +\n";
        const auto settle = [] { settleUi(); };
        const auto models = juce::File (TIMBREX_EXAMPLE_MODELS);

        TimbrexProcessor proc;
        proc.prepareToPlay (48000.0, 128);
        std::unique_ptr<juce::AudioProcessorEditor> base (proc.createEditor());
        auto& editor = *dynamic_cast<TimbrexEditor*> (base.get());
        editor.setSize (1280, 800);
        settle();

        auto* view = findAll<ui::ChainView> (editor)[0];
        juce::String lastMessage;
        bool lastIsError = false;
        view->onMessage = [&, previous = view->onMessage] (const juce::String& t, bool e) { lastMessage = t; lastIsError = e; previous (t, e); };

        // --- reordenar --------------------------------------------------
        const auto idsOf = [&] { return proc.getChain().joinIntoString (","); };
        check (idsOf() == "gate1,amp1,cab1,delay1,room1", "cadeia padrão: " + idsOf());

        // as posições do teste são pontos do cartão (coordenadas do próprio cartão, como o JUCE entrega)
        const auto centreOf = [] (ui::BlockCard& c) { return c.getBounds().getCentre(); };
        const auto stripOf = [&] (ui::BlockCard& c) -> juce::Component& { return *c.getParentComponent(); };
        const auto event = [&] (ui::BlockCard& c, juce::Point<int> inStrip, juce::Point<int> downInStrip, bool dragged,
                                juce::Component* original = nullptr)
        {
            auto& target = original != nullptr ? *original : static_cast<juce::Component&> (c);
            return makeEvent (target, target.getLocalPoint (&stripOf (c), inStrip).toFloat(), {},
                              target.getLocalPoint (&stripOf (c), downInStrip).toFloat(), dragged);
        };
        const auto drag = [&] (const juce::String& name, int toSlot, bool release, juce::Component* original = nullptr)
        {
            auto& card = *cardNamed (editor, name);
            const auto from = centreOf (card);
            const auto to = juce::Point<int> (24 + toSlot * (132 + 28) + 66, from.y);   // centro do lugar `toSlot`
            view->mouseDown (event (card, from, from, false, original));
            for (int i = 1; i <= 4; ++i)   // vários passos, como um mouse de verdade
            {
                const auto p = from + (to - from) * i / 4;
                view->mouseDrag (event (card, p, from, true, original));
            }
            if (release)
                view->mouseUp (event (card, to, from, true, original));
        };
        const auto cardOrderOk = [&]
        {
            const auto ids = proc.getChain();
            for (int i = 0; i < ids.size(); ++i)
                if (auto* c = cardNamed (editor, ui::blockDisplayName (ids[i])); c == nullptr || c->getX() != 24 - ui::BlockCard::padding + i * (132 + 28))
                    return false;
            return true;
        };

        // clique curto não reordena nem vira arraste
        {
            auto& amp = *cardNamed (editor, "Amp");
            const auto c = centreOf (amp);
            view->mouseDown (event (amp, c, c, false));
            view->mouseDrag (event (amp, c + juce::Point<int> (3, 0), c, true));
            view->mouseUp (event (amp, c + juce::Point<int> (3, 0), c, true));
            check (idsOf() == "gate1,amp1,cab1,delay1,room1" && cardOrderOk(), "movimento de 3 px é clique: a cadeia não muda");
        }
        // arrastar a partir do footswitch só liga/desliga, não arrasta
        drag ("Gate", 3, true, &cardNamed (editor, "Gate")->getFootswitch());
        check (idsOf() == "gate1,amp1,cab1,delay1,room1" && cardOrderOk(), "arrastar pelo footswitch não reordena");

        // arraste no meio do caminho: Gate indo para o 4º lugar (foto com a linha de destino)
        {
            auto& card = *cardNamed (editor, "Gate");
            const auto from = centreOf (card);
            const auto to = juce::Point<int> (24 + 3 * (132 + 28) + 66 + 40, from.y);   // um pouco além do centro do 4º lugar
            view->mouseDown (event (card, from, from, false));
            for (int i = 1; i <= 4; ++i)
                view->mouseDrag (event (card, from + (to - from) * i / 4, from, true));
            check (idsOf() == "gate1,amp1,cab1,delay1,room1", "durante o arraste a cadeia ainda não mudou");
            check (card.getAlpha() < 0.9f && ! card.getTransform().isIdentity(), "cartão arrastado: 85% e girado");
            settle();
            savePng (editor, dir.getChildFile ("arrastar-meio.png"), 1.0f);
            view->mouseUp (event (card, to, from, true));
        }
        check (idsOf() == "amp1,cab1,delay1,gate1,room1", "arrastar o Gate para o 4º lugar chama moveBlock: " + idsOf());
        check (cardOrderOk(), "cartões nas posições novas");
        check (lastMessage.contains ("moved to position 4") && ! lastIsError, "status: '" + lastMessage + "'");
        check (cardNamed (editor, "Gate")->getTransform().isIdentity(), "cartão solto volta reto");
        settle();
        check (idsOf() == "amp1,cab1,delay1,gate1,room1" && cardOrderOk(), "o refresh do editor mantém a nova ordem");

        drag ("Room", 0, true);   // para o começo
        check (idsOf() == "room1,amp1,cab1,delay1,gate1" && cardOrderOk(), "arrastar para o 1º lugar: " + idsOf());
        drag ("Room", 4, true);   // para o fim (além do último vão)
        check (idsOf() == "amp1,cab1,delay1,gate1,room1" && cardOrderOk(), "arrastar para o último lugar: " + idsOf());
        drag ("Delay", 2, true);    // mesmo lugar: nada
        check (idsOf() == "amp1,cab1,delay1,gate1,room1", "soltar no mesmo lugar não muda nada");

        // --- soltar arquivo ---------------------------------------------
        const auto stripPoint = [&] (const juce::String& name) { return view->getLocalPoint (cardNamed (editor, name), cardNamed (editor, name)->getLocalBounds().getCentre()); };
        const auto nam = models.getChildFile ("wavenet_a1_standard.nam");
        const auto wavDir = dir.getChildFile ("drop");
        wavDir.createDirectory();
        const auto ir = wavDir.getChildFile ("ir-teste.wav");
        {
            ir.deleteFile();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (ir), 48000.0, 1, 24, {}, 0));
            if (w != nullptr)
            {
                juce::AudioBuffer<float> b (1, 256);
                b.clear();
                b.setSample (0, 0, 1.0f);
                w->writeFromAudioSampleBuffer (b, 0, 256);
            }
        }
        const auto txt = wavDir.getChildFile ("leia-me.txt");
        txt.replaceWithText ("nao e audio");
        check (nam.existsAsFile() && ir.existsAsFile(), "arquivos de teste existem (.nam de exemplo e IR .wav gerada)");

        const auto amp = stripPoint ("Amp"), cab = stripPoint ("Cab"), delay = stripPoint ("Delay");
        const juce::StringArray namFiles { nam.getFullPathName() }, irFiles { ir.getFullPathName() };

        view->fileDragEnter (namFiles, amp.x, amp.y);
        check (cardNamed (editor, "Amp")->isFileDropHint(), ".nam por cima do Amp: borda tracejada");
        settle();
        savePng (editor, dir.getChildFile ("soltar-nam-por-cima.png"), 1.0f);
        view->fileDragMove (namFiles, cab.x, cab.y);
        check (! cardNamed (editor, "Amp")->isFileDropHint() && ! cardNamed (editor, "Cab")->isFileDropHint(), ".nam por cima do Gabinete: sem borda (não serve)");
        view->fileDragMove (irFiles, cab.x, cab.y);
        check (cardNamed (editor, "Cab")->isFileDropHint(), "IR .wav por cima do Gabinete: borda tracejada");
        view->fileDragExit (irFiles);
        check (! cardNamed (editor, "Cab")->isFileDropHint(), "arquivo saiu: borda some");

        lastMessage = {};
        check (proc.getBlockFile ("amp1") == juce::File(), "amp1 sem captura antes de soltar");
        view->filesDropped (namFiles, amp.x, amp.y);
        check (proc.getBlockFile ("amp1") == nam && ! lastIsError, "soltar .nam no Amp carrega a captura: '" + lastMessage + "'");
        check (editor.getSelectedBlock() == "amp1", "o Amp fica selecionado");

        view->filesDropped (irFiles, cab.x, cab.y);
        check (proc.getBlockFile ("cab1") == ir && ! lastIsError, "soltar .wav no Gabinete carrega a IR: '" + lastMessage + "'");

        const auto refuse = [&] (const juce::StringArray& files, juce::Point<int> where, const juce::String& what, const juce::String& expected)
        {
            lastMessage = {};
            view->filesDropped (files, where.x, where.y);
            check (lastIsError && lastMessage.contains (expected), what + ": '" + lastMessage + "'");
        };
        refuse (irFiles, amp, "soltar .wav no Amp é recusado", "doesn't accept");
        check (proc.getBlockFile ("amp1") == nam, "  e a captura anterior continua");
        refuse (namFiles, cab, "soltar .nam no Gabinete é recusado", "doesn't accept");
        check (proc.getBlockFile ("cab1") == ir, "  e a IR anterior continua");
        refuse ({ txt.getFullPathName() }, amp, "soltar .txt no Amp é recusado", ".nam");
        refuse (namFiles, delay, "soltar arquivo no Delay é recusado", "doesn't take files");
        refuse (namFiles, { amp.x, 4 }, "soltar fora dos cartões é recusado", "Drop the file");

        // um .nam inválido (texto com a extensão certa) chega ao processor, que recusa com a mensagem dele
        const auto fake = wavDir.getChildFile ("falso.nam");
        fake.replaceWithText ("isto nao e uma captura");
        refuse ({ fake.getFullPathName() }, amp, ".nam inválido é recusado pelo processor", "");
        check (proc.getBlockFile ("amp1") == nam, "  e a captura anterior continua");

        // --- chorus: faixa do atraso e realimentação ------------------------
        const auto id = proc.addBlock ("chorus");
        settle();
        editor.selectBlock (id);
        settle();
        check (id == "chorus1" && knobNamed (editor, "Delay") != nullptr && knobNamed (editor, "Feedback") != nullptr, "chorus1 com os knobs Atraso e Realimentação");
        auto* feedback = knobNamed (editor, "Feedback");
        auto* delayKnob = knobNamed (editor, "Delay");
        check (feedback != nullptr && ! feedback->isEnabled(), "modo Chorus: Realimentação desabilitada");
        savePng (editor, dir.getChildFile ("chorus.png"), 1.0f);

        auto* mode = proc.apvts.getParameter ("chorus1.mode");
        mode->setValueNotifyingHost (1.0f);
        settle();
        check (feedback->isEnabled(), "modo Flanger: Realimentação habilitada");
        delayKnob->setValue (20.0, juce::sendNotificationSync);
        check (delayKnob->getValueText() == "10 ms (limit)", "flanger, atraso 20 ms: texto avisa o corte: '" + delayKnob->getValueText() + "'");
        delayKnob->setValue (6.0, juce::sendNotificationSync);
        check (delayKnob->getValueText() == "6.0 ms", "flanger, atraso 6 ms: sem aviso: '" + delayKnob->getValueText() + "'");
        delayKnob->setValue (20.0, juce::sendNotificationSync);
        delayKnob->focusGained (juce::Component::focusChangedByTabKey);   // foco do teclado mostra o valor no lugar do rótulo
        settle();
        savePng (editor, dir.getChildFile ("flanger.png"), 1.0f);
        delayKnob->focusLost (juce::Component::focusChangedByTabKey);

        mode->setValueNotifyingHost (0.0f);
        settle();
        check (! feedback->isEnabled(), "de volta ao Chorus: Realimentação desabilitada de novo");
        check (delayKnob->getValueText() == "20 ms", "chorus, atraso 20 ms: sem aviso: '" + delayKnob->getValueText() + "'");
        delayKnob->setValue (2.0, juce::sendNotificationSync);
        check (delayKnob->getValueText() == "5.0 ms (limit)", "chorus, atraso 2 ms: o DSP usa 5 ms: '" + delayKnob->getValueText() + "'");

        // --- estilos por tipo (wah, chorus) ------------------------------
        check (ui::blockStyle ("wah1").category == Category::eq && ui::categoryName (ui::blockStyle ("wah1").category) == "EQ & Filters", "wah: categoria EQ e filtros (DESIGN.md §3)");
        check (ui::blockStyle ("wah1").subtitle == "Wah filter" && ui::blockStyle ("chorus2").subtitle == "Chorus and flanger", "subtítulos: wah e chorus");
        check (ui::blockStyle ("pitch1").category == Category::pitch && ui::blockStyle ("octaver1").category == Category::pitch, "pitch e octaver: categoria Pitch (TBX-409)");
        check (ui::blockStyle ("pitch1").subtitle == "Pitch shift" && ui::blockStyle ("octaver1").subtitle == "Octaver", "subtítulos: transposição e oitavador");

        // --- menu do clique direito no cartão (TBX-721) -------------------
        {
            const auto chainBefore = proc.getChain();
            auto menu = view->buildBlockMenu ("delay1");
            int count = 0;
            std::function<void()> action;
            bool shape = false;
            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
            {
                ++count;
                const auto& item = it.getItem();
                shape = item.text == "Delete" && item.image != nullptr && item.isEnabled;
                action = item.action;
            }
            check (count == 5 && shape && action != nullptr, "menu do cartão: as ações dos caminhos e, no fim, 'Delete' com ícone de lixeira (TBX-721)"_u);
            if (action != nullptr)
            {
                action();
                check (! proc.getChain().contains ("delay1") && lastMessage == "Block deleted: Delay", "Delete exclui o bloco: '"_u + lastMessage + "'");
                proc.undo();
                check (proc.getChain() == chainBefore, "desfazer devolve o bloco ao lugar"_u);
                view->refresh();
            }
        }

        // --- o + abre o seletor de blocos (TBX-722; os tipos, o limite e a busca estão em testBlockSelector) ---
        check (view->buildBlockMenu ("delay1").getNumItems() == 4, "menu do cartão: 4 itens (o separador não conta)"_u);
    }

    // -----------------------------------------------------------------------
    // TBX-308/309/310: calibração, preferências, escala, atalhos, ordem de Tab, primeira abertura
    juce::File prefsFile;   // preferências de teste (nunca o arquivo do usuário)
    juce::File libraryDir;  // biblioteca de teste (nunca ~/Documents/Timbrex)

    void resetPrefs (bool onboardingDone)
    {
        prefsFile.deleteFile();
        ui::Preferences::set ("libraryFolder", libraryDir.getFullPathName());
        ui::Preferences::setOnboardingDone (onboardingDone);
    }

    /** Processor com a captura de exemplo, pronto para os testes de UI. */
    struct Rig
    {
        Rig()
        {
            proc.prepareToPlay (48000.0, 128);
            proc.loadBlockFile ("amp1", juce::File (TIMBREX_EXAMPLE_MODELS).getChildFile ("wavenet_a1_standard.nam"));
            proc.setBlockEnabled ("room1", false);
        }

        /** Passa `seconds` de seno de amplitude `amp` (já antes do ganho de entrada) e devolve o maior pico lido pelo medidor. */
        float play (float amp, double seconds)
        {
            juce::AudioBuffer<float> buffer (2, 128);
            juce::MidiBuffer midi;
            float peak = 0.0f;
            for (int n = 0; n < (int) (seconds * 48000.0 / 128.0); ++n)
            {
                for (int i = 0; i < 128; ++i)
                    buffer.setSample (0, i, amp * std::sin ((float) (phase++) * 0.06f)), buffer.setSample (1, i, buffer.getSample (0, i));
                proc.processBlock (buffer, midi);
                peak = juce::jmax (peak, proc.getInputPeak());
            }
            return peak;
        }

        TimbrexProcessor proc;
        int phase = 0;
    };

    float dbOf (float linear) { return juce::Decibels::gainToDecibels (linear, -100.0f); }

    std::unique_ptr<TimbrexEditor> makeEditor (TimbrexProcessor& proc)
    {
        std::unique_ptr<juce::AudioProcessorEditor> base (proc.createEditor());
        auto* editor = dynamic_cast<TimbrexEditor*> (base.get());
        base.release();
        return std::unique_ptr<TimbrexEditor> (editor);
    }

    juce::KeyPress key (int code, juce::ModifierKeys mods = {}) { return juce::KeyPress (code, mods, (juce::juce_wchar) code); }

    // Lógica pura da calibração, com sinal sintético (TBX-308)
    void testCalibration()
    {
        std::cout << "Calibração (lógica pura, sinal sintético)\n";
        using namespace ui::calibration;

        // seno de amplitude `amp`: pico = amp; o ganho calculado, aplicado ao sinal, deixa o pico em -12 dBFS
        const auto peakAfter = [] (float amp, float gainDb) { return dbOf (amp * juce::Decibels::decibelsToGain (gainDb)); };

        for (const auto [amp, current] : { std::pair { 0.05f, 0.0f }, std::pair { 0.9f, 6.0f }, std::pair { 0.3f, -10.0f } })
        {
            const float measured = amp * juce::Decibels::decibelsToGain (current);   // o medidor fica depois do ganho
            const auto r = compute (measured, current, -24.0f, 24.0f);
            check (r.has_value() && std::abs (peakAfter (amp, r->gainDb) + 12.0f) < 0.1f && ! r->limited,
                   "pico " + juce::String (dbOf (measured), 1) + " dBFS com ganho " + juce::String (current, 1) + " dB: novo ganho "
                       + (r ? juce::String (r->gainDb, 1) : "-") + " dB deixa o pico em " + (r ? juce::String (peakAfter (amp, r->gainDb), 2) : "-") + " dBFS");
        }
        check (! compute (0.0f, 0.0f, -24.0f, 24.0f).has_value() && ! compute (0.001f, 0.0f, -24.0f, 24.0f).has_value(), "silêncio ou -60 dBFS: sem resultado (não inventa ganho)");
        const auto low = compute (0.01f, 0.0f, -24.0f, 24.0f);
        check (low.has_value() && low->limited && std::abs (low->gainDb - 24.0f) < 1e-4f, "sinal de -40 dBFS: ganho limitado a +24 dB e marcado como limitado");
        const auto hot = compute (1.0f, 20.0f, -24.0f, 24.0f);
        check (hot.has_value() && std::abs (hot->gainDb - 8.0f) < 0.11f, "pico a 0 dBFS com +20 dB: baixa para +8 dB");

        // janela de medição: 5 s de blocos de 128 amostras a 48 kHz
        Session s;
        s.start();
        int blocks = 0;
        for (; ! s.isDone(); ++blocks)
        {
            s.feed (blocks == 700 ? 0.4f : 0.1f, 128.0 / 48000.0);
            if (blocks > 100000) break;
        }
        check (std::abs (s.getElapsed() - 5.0) < 0.01 && std::abs (s.getPeak() - 0.4f) < 1e-6f, "janela de 5 s: "_u + juce::String (s.getElapsed(), 3) + " s, guarda o maior pico (0,4)");
        s.stop();
        s.feed (1.0f, 1.0);
        check (! s.isRunning() && std::abs (s.getPeak() - 0.4f) < 1e-6f, "parada: não acumula");
    }

    void testPreferences()
    {
        std::cout << "Preferências\n";
        prefsFile.deleteFile();
        check (std::abs (ui::Preferences::getUiScale() - 1.0f) < 1e-6f && ! ui::Preferences::isOnboardingDone(), "sem arquivo: escala 100% e primeira abertura pendente");
        ui::Preferences::set ("libraryFolder", "/tmp/biblioteca");
        ui::Preferences::setUiScale (1.5f);
        ui::Preferences::setOnboardingDone (true);
        ui::Preferences::setReducedMotion (true);
        check (std::abs (ui::Preferences::getUiScale() - 1.5f) < 1e-6f && ui::Preferences::isOnboardingDone() && ui::Preferences::getReducedMotion(), "escala, primeira abertura e reduzir movimento são gravadas e lidas de volta");
        check (ui::Preferences::get ("libraryFolder") == "/tmp/biblioteca", "chave de outro módulo (libraryFolder) sobrevive às gravações");
        ui::Preferences::set ("uiScale", "5");
        check (std::abs (ui::Preferences::getUiScale() - 1.0f) < 1e-6f, "escala fora de 75%-200% no arquivo: volta a 100%");
        check (ui::Preferences::getFile().getFileName() == "Timbrex.ui.settings" || ui::Preferences::getFile() == prefsFile, "arquivo de teste em uso: "_u + ui::Preferences::getFile().getFullPathName());
        ui::Preferences::setUiScale (9.0f);
        check (std::abs (ui::Preferences::getUiScale() - 2.0f) < 1e-6f, "gravar 900% limita a 200%");
    }

    /** Fotografia do editor com a escala aplicada: a transformação do editor só aparece quando ele é filho de outro componente. */
    void scaledShot (TimbrexEditor& editor, const juce::File& file)
    {
        juce::Component holder;
        holder.addAndMakeVisible (editor);
        editor.setTopLeftPosition (0, 0);
        holder.setSize (editor.getBoundsInParent().getWidth(), editor.getBoundsInParent().getHeight());
        savePng (holder, file, 1.0f);
    }

    void testScale (const juce::File& dir)
    {
        std::cout << "Escala e redimensionamento (TBX-310)\n";
        const auto settle = [] { settleUi(); };
        resetPrefs (true);
        Rig rig;
        rig.play (0.3f, 0.2);
        auto editor = makeEditor (rig.proc);
        settle();

        const auto scaleOf = [&] { return editor->getTransform().mat00; };
        check (std::abs (editor->getUiScale() - 1.0f) < 1e-6f && editor->getWidth() == 1280 && editor->getHeight() == 800, "padrão: 100%, janela 1280×800");
        auto* c = editor->getConstrainer();
        check (c != nullptr && c->getMinimumWidth() == 960 && c->getMinimumHeight() == 600, "redimensionável com mínimo de 960×600");

        editor->setSize (700, 400);
        editor->setBoundsConstrained ({ 0, 0, 700, 400 });
        check (editor->getWidth() == 960 && editor->getHeight() == 600, "arrastar abaixo do mínimo: segura em 960×600 ("_u + juce::String (editor->getWidth()) + "×" + juce::String (editor->getHeight()) + ")");
        editor->setSize (1280, 800);

        editor->setUiScale (0.75f);
        settle();
        check (std::abs (scaleOf() - 0.75f) < 1e-4f && std::abs (ui::Preferences::getUiScale() - 0.75f) < 1e-6f, "75%: transformação aplicada e escala salva nas preferências");
        check (editor->getWidth() >= 960 && editor->getHeight() >= 600 && std::abs ((float) editor->getWidth() * 0.75f - 1280.0f) < 1.5f, "75%: a janela na tela segue em ~1280 px (área lógica "_u + juce::String (editor->getWidth()) + "×" + juce::String (editor->getHeight()) + ")");
        scaledShot (*editor, dir.getChildFile ("editor-escala-75.png"));

        editor->setUiScale (1.5f);
        settle();
        check (std::abs (scaleOf() - 1.5f) < 1e-4f && editor->getWidth() >= 960 && editor->getHeight() >= 600, "150%: área lógica respeita o mínimo ("_u + juce::String (editor->getWidth()) + "×" + juce::String (editor->getHeight()) + ")");
        scaledShot (*editor, dir.getChildFile ("editor-escala-150.png"));

        editor->setUiScale (2.0f);
        check (editor->getWidth() == 960 && editor->getHeight() == 600 && std::abs (scaleOf() - 2.0f) < 1e-4f, "200%: área lógica no mínimo 960×600 (janela de 1920×1200 na tela)");
        editor->setUiScale (7.0f);
        check (std::abs (editor->getUiScale() - 2.0f) < 1e-6f, "700%: limitado a 200%");
        editor->setUiScale (0.1f);
        check (std::abs (editor->getUiScale() - 0.75f) < 1e-6f, "10%: limitado a 75%");

        // atalhos Cmd/Ctrl + / - / 0
        const juce::ModifierKeys cmd (juce::ModifierKeys::commandModifier);
        editor->setUiScale (1.0f);
        check (editor->keyPressed (key ('=', cmd)) && std::abs (editor->getUiScale() - 1.25f) < 1e-6f, "Cmd+=: 100% -> 125%");
        check (editor->keyPressed (key ('+', cmd.withFlags (juce::ModifierKeys::shiftModifier))) && std::abs (editor->getUiScale() - 1.5f) < 1e-6f, "Cmd+Shift+=: 125% -> 150%");
        check (editor->keyPressed (key ('-', cmd)) && std::abs (editor->getUiScale() - 1.25f) < 1e-6f, "Cmd+-: 150% -> 125%");
        check (editor->keyPressed (key ('0', cmd)) && std::abs (editor->getUiScale() - 1.0f) < 1e-6f, "Cmd+0: volta a 100%");
        editor->setUiScale (2.0f);
        editor->keyPressed (key ('=', cmd));
        check (std::abs (editor->getUiScale() - 2.0f) < 1e-6f, "Cmd+= em 200%: fica em 200%");

        // menu da engrenagem
        editor->setUiScale (1.25f);
        auto menu = editor->buildSettingsMenu();
        juce::StringArray labels;
        int ticked = 0;
        std::function<void (juce::PopupMenu&)> walk = [&] (juce::PopupMenu& m)
        {
            for (juce::PopupMenu::MenuItemIterator it (m); it.next();)
            {
                if (it.getItem().subMenu != nullptr)
                    walk (*it.getItem().subMenu), labels.add (it.getItem().text);
                else if (! it.getItem().isSeparator)
                {
                    labels.add (it.getItem().text);
                    ticked += it.getItem().isTicked && it.getItem().text.endsWith ("%") ? 1 : 0;
                }
            }
        };
        walk (menu);
        std::cout << "  info  menu: " << labels.joinIntoString (" | ").toStdString() << "\n";
        check (labels.contains ("75%") && labels.contains ("100%") && labels.contains ("125%") && labels.contains ("150%") && labels.contains ("175%") && labels.contains ("200%"), "menu: escalas 75% a 200%");
        check (ticked == 1, "menu: só a escala atual (125%) vem marcada");
        for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
            if (it.getItem().subMenu != nullptr)
                for (juce::PopupMenu::MenuItemIterator sub (*it.getItem().subMenu); sub.next();)
                    if (sub.getItem().text == "175%")
                        sub.getItem().action();
        check (std::abs (editor->getUiScale() - 1.75f) < 1e-6f && std::abs (ui::Preferences::getUiScale() - 1.75f) < 1e-6f, "escolher 175% no menu aplica e salva");

        // reabrir lê a escala salva
        editor.reset();
        auto again = makeEditor (rig.proc);
        check (std::abs (again->getUiScale() - 1.75f) < 1e-6f && std::abs (again->getTransform().mat00 - 1.75f) < 1e-4f, "editor novo abre em 175%, como salvo");
        again.reset();
        resetPrefs (true);
    }

    void testShortcuts()
    {
        std::cout << "Atalhos (DESIGN.md §5)\n";
        const auto settle = [] { settleUi(); };
        resetPrefs (true);
        Rig rig;
        auto editor = makeEditor (rig.proc);
        settle();
        auto& proc = rig.proc;
        const auto enabled = [&] (const juce::String& id) { return proc.apvts.getParameter (id + ".bypass")->getValue() < 0.5f; };

        check (editor->getSelectedBlock() == "amp1" && enabled ("amp1"), "amp1 selecionado e ligado");
        check (editor->keyPressed (key (juce::KeyPress::spaceKey)) && ! enabled ("amp1"), "Espaço desliga o bloco selecionado");
        check (editor->keyPressed (key (juce::KeyPress::spaceKey)) && enabled ("amp1"), "Espaço liga de novo");

        // cartão com foco: Enter seleciona, Espaço liga/desliga (uma parada de Tab por cartão)
        auto* gate = cardNamed (*editor, "Gate");
        check (gate != nullptr && gate->getWantsKeyboardFocus() && ! gate->getFootswitch().getWantsKeyboardFocus(), "cartão tem foco do teclado e o footswitch dele não (uma parada por cartão)");
        gate->keyPressed (key (juce::KeyPress::returnKey));
        check (editor->getSelectedBlock() == "gate1", "Enter no cartão do Gate seleciona o bloco");
        const bool gateWas = enabled ("gate1");
        gate->keyPressed (key (juce::KeyPress::spaceKey));
        settle();   // triggerClick do JUCE é assíncrono
        check (enabled ("gate1") != gateWas, "Espaço no cartão do Gate liga/desliga o bloco (estava "_u + juce::String (gateWas ? "ligado" : "desligado") + ")");
        gate->keyPressed (key (juce::KeyPress::spaceKey));
        settle();
        check (enabled ("gate1") == gateWas, "Espaço de novo volta ao estado anterior");

        // Alt+setas: reordenar sem o mouse
        editor->selectBlock ("amp1");
        const juce::ModifierKeys alt (juce::ModifierKeys::altModifier);
        check (editor->keyPressed (key (juce::KeyPress::rightKey, alt)) && proc.getChain().joinIntoString (",") == "gate1,cab1,amp1,delay1,room1", "Alt+→ move o amp uma casa à direita: "_u + proc.getChain().joinIntoString (","));
        check (editor->keyPressed (key (juce::KeyPress::leftKey, alt)) && editor->keyPressed (key (juce::KeyPress::leftKey, alt)) && proc.getChain().joinIntoString (",") == "amp1,gate1,cab1,delay1,room1", "Alt+← duas vezes: amp na primeira posição");
        editor->keyPressed (key (juce::KeyPress::leftKey, alt));
        check (proc.getChain()[0] == "amp1", "Alt+← na primeira posição: não faz nada");

        // afinador: T abre, Esc e T fecham; Cmd+T e Alt+T não
        check (editor->keyPressed (key ('t')) && proc.getTuner().isActive(), "T abre o afinador");
        check (editor->keyPressed (key (juce::KeyPress::escapeKey)) && ! proc.getTuner().isActive(), "Esc fecha o afinador");
        editor->keyPressed (key ('T'));
        check (editor->keyPressed (key ('t')) == true && ! proc.getTuner().isActive(), "T (ou Shift+T) alterna o afinador");
        check (! editor->keyPressed (key ('t', juce::ModifierKeys (juce::ModifierKeys::commandModifier))) && ! proc.getTuner().isActive(), "Cmd+T não abre o afinador");

        // remover
        editor->selectBlock ("delay1");
        check (editor->keyPressed (key (juce::KeyPress::deleteKey)) && ! proc.getChain().contains ("delay1"), "Delete remove o bloco selecionado");
        editor->selectBlock ("room1");
        check (editor->keyPressed (key (juce::KeyPress::backspaceKey)) && ! proc.getChain().contains ("room1"), "Backspace também remove");

        // Cmd+S, Cmd+Z, Shift+Cmd+Z e ← → (preset): em testPresets (TBX-307)
        editor.reset();
    }

    // -----------------------------------------------------------------------
    // TBX-307: navegador de presets, presets de fábrica, modificado, desfazer e arquivo não encontrado
    float renderRms (TimbrexProcessor& proc, double seconds)
    {
        static int phase = 0;
        juce::AudioBuffer<float> buffer (2, 128);
        juce::MidiBuffer midi;
        double sum = 0.0;
        long n = 0;
        for (int b = 0; b < (int) (seconds * 48000.0 / 128.0); ++b)
        {
            for (int i = 0; i < 128; ++i)
                buffer.setSample (0, i, 0.2f * std::sin ((float) (phase++) * 0.06f)), buffer.setSample (1, i, buffer.getSample (0, i));
            proc.processBlock (buffer, midi);
            for (int i = 0; i < 128; ++i)
            {
                const float x = buffer.getSample (0, i);
                if (! std::isfinite (x))
                    return -1.0f;
                sum += (double) x * x;
                ++n;
            }
        }
        return (float) std::sqrt (sum / (double) n);
    }

    // TBX-725: New na barra, no navegador e em Cmd/Ctrl+N; confirmação, desfazer e Save as
    void testNewPreset (const juce::File& dir)
    {
        std::cout << "Preset novo na interface (TBX-725)\n";
        const auto settle = [] { settleUi(); };
        const juce::ModifierKeys cmd (juce::ModifierKeys::commandModifier);
        libraryDir.deleteRecursively();
        resetPrefs (true);
        Rig rig;
        auto& proc = rig.proc;
        auto editor = makeEditor (proc);
        editor->setSize (1280, 800);
        editor->addToDesktop (0);
        editor->setVisible (true);
        settle();
        auto& session = editor->getPresetSession();
        auto& browser = editor->getPresetBrowser();
        auto& confirm = editor->getConfirmBanner();
        auto* topBar = findAll<ui::TopBar> (*editor)[0];
        const auto button = [] (juce::Component& root, const juce::String& text) -> juce::TextButton*
        {
            for (auto* b : findAll<juce::TextButton> (root))
                if (b->getButtonText() == text)
                    return b;
            return nullptr;
        };
        const auto tweak = [&]
        {
            auto* p = proc.apvts.getParameter ("room1.mix");
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getValue() < 0.5f ? 0.8f : 0.2f);
            p->endChangeGesture();
            settle();
        };
        const auto isNew = [&] { return proc.getChain().isEmpty() && topBar->getPresetName() == "Untitled" && ! topBar->isModified() && ! session.isModified() && ! session.canSaveInPlace(); };

        check (session.saveAs ("Base", {}).isEmpty(), "(preset 'Base' salvo)");
        auto* newButton = button (*topBar, "New");
        check (newButton != nullptr && newButton->isVisible() && newButton->getTitle() == "New preset", "barra: botão 'New', nome acessível 'New preset'"_u);
        if (newButton == nullptr) return;

        newButton->onClick();   // sem mudanças: direto
        settle();
        check (isNew() && ! confirm.isVisible() && findAll<ui::BlockCard> (*editor).empty() && findAll<ui::BlockPanel> (*editor).empty(), "New sem mudanças: cadeia vazia, 'Untitled', sem ponto e sem pergunta"_u);
        savePng (*editor, dir.getChildFile ("preset-novo-1280.png"), 1.0f);
        editor->undoRequested();
        settle();
        check (proc.getPresetName() == "Base" && ! topBar->isModified() && session.canSaveInPlace() && ! proc.getChain().isEmpty(), "desfazer volta ao 'Base', sem ponto, e o Save grava nele de novo"_u);

        tweak();   // com mudanças: pergunta
        const auto edited = proc.getPresetJson();
        check (editor->keyPressed (key ('n', cmd)) && confirm.isVisible() && confirm.getText().contains ("Base") && proc.getPresetJson() == edited, "Cmd+N com mudanças pergunta antes ('"_u + confirm.getText() + "')");
        savePng (*editor, dir.getChildFile ("preset-novo-confirmar.png"), 1.0f);
        confirm.getCancelButton().onClick();
        check (! confirm.isVisible() && proc.getPresetJson() == edited && session.isModified(), "Cancel mantém tudo"_u);
        editor->keyPressed (key ('n', cmd));
        confirm.getYesButton().onClick();
        settle();
        check (isNew(), "confirmar começa o preset novo"_u);
        editor->undoRequested();
        settle();
        check (proc.getPresetJson() == edited && topBar->isModified() && session.canSaveInPlace(), "desfazer devolve o 'Base' com as mudanças não salvas e o ponto"_u);
        editor->redoRequested();
        settle();
        check (isNew(), "refazer volta ao preset novo"_u);

        // Save num preset novo pede o nome e cria o arquivo; depois um bloco acende o ponto
        check (editor->keyPressed (key ('s', cmd)) && editor->isPresetBrowserOpen() && browser.getNameField().isEmpty(), "Save abre o 'Save as' com o nome vazio"_u);
        browser.getNameField().setText ("Do Zero", true);
        settle();
        browser.getSaveButton().onClick();
        settle();
        check (libraryDir.getChildFile ("Presets/Do Zero.timbrex").existsAsFile() && proc.getPresetName() == "Do Zero" && session.canSaveInPlace(), "e grava na pasta do usuário"_u);
        proc.addBlock ("amp");
        settle();
        check (topBar->isModified(), "acrescentar um bloco acende o ponto"_u);
        check (session.save().isEmpty(), "(salvo)");

        // pelo navegador, com o seletor de blocos aberto por baixo
        editor->openBlockSelector();
        editor->openPresetBrowser (false);
        auto* browserNew = button (browser, "New");
        check (browserNew != nullptr && browserNew->isVisible() && browserNew->getTitle() == "New preset", "navegador: botão 'New'"_u);
        savePng (*editor, dir.getChildFile ("preset-novo-navegador.png"), 1.0f);
        if (browserNew != nullptr) browserNew->onClick();
        settle();
        check (isNew() && ! editor->isPresetBrowserOpen() && editor->getBlockSelector() == nullptr, "New no navegador começa o preset e fecha o navegador e o seletor"_u);

        editor->setSize (960, 600);
        settle();
        bool overlap = false;
        for (auto* a : topBar->getChildren())
            for (auto* b : topBar->getChildren())
                overlap = overlap || (a != b && a->isVisible() && b->isVisible() && a->getBounds().intersects (b->getBounds())) || ! topBar->getLocalBounds().contains (a->getBounds());
        check (! overlap, "a 960 px nada se sobrepõe nem sai da barra"_u);
        savePng (*editor, dir.getChildFile ("preset-novo-960.png"), 1.0f);
        editor.reset();
        resetPrefs (true);
    }

    // TBX-726: excluir presets no navegador (lixeira da linha, Delete/Backspace e clique direito), com confirmação; restaurar os de fábrica
    void testDeletePresets (const juce::File& dir)
    {
        std::cout << "Excluir presets na interface (TBX-726)\n";
        const auto settle = [] { settleUi(); };
        const juce::ModifierKeys cmd (juce::ModifierKeys::commandModifier);
        libraryDir.deleteRecursively();
        resetPrefs (true);
        const auto trash = libraryDir.getSiblingFile ("trash");
        trash.createDirectory();
        bool trashWorks = true;
        const auto fakeTrash = [&] (const juce::File& f)   // nada vai para a Lixeira de verdade, e nada de fora da biblioteca de teste é tocado
        {
            return trashWorks && f.isAChildOf (libraryDir) && f.moveFileTo (trash.getNonexistentChildFile (f.getFileNameWithoutExtension(), ".timbrex", false));
        };

        Rig rig;
        auto& proc = rig.proc;
        std::unique_ptr<TimbrexEditor> editor;
        juce::ListBox* list = nullptr;
        const auto openEditor = [&]
        {
            editor = makeEditor (proc);
            editor->getPresetSession().moveToTrash = fakeTrash;
            editor->setSize (1280, 800);
            editor->addToDesktop (0);
            editor->setVisible (true);
            list = &editor->getPresetBrowser().getList();
            settle();
        };
        openEditor();
        const auto session = [&]() -> ui::PresetSession& { return editor->getPresetSession(); };
        const auto browser = [&]() -> ui::PresetBrowser& { return editor->getPresetBrowser(); };
        const auto confirm = [&]() -> ui::ConfirmBanner& { return editor->getConfirmBanner(); };
        const auto topName = [&] { return findAll<ui::TopBar> (*editor)[0]->getPresetName(); };
        const auto status = [&] { return findAll<ui::StatusBar> (*editor)[0]; };
        const auto rowOf = [&] (const juce::String& name)
        {
            auto* model = list->getModel();
            for (int r = 0; r < model->getNumRows(); ++r)
                if (model->getNameForRow (r) == name)
                    return r;
            return -1;
        };
        const auto select = [&] (const juce::String& name)
        {
            const int r = rowOf (name);
            check (r >= 0, "linha na lista: "_u + name);
            list->selectRow (r);
        };
        const auto trashButton = [&]() -> ui::IconButton*
        {
            for (auto* b : findAll<ui::IconButton> (browser()))
                if (b->getTitle().startsWith ("Delete preset"))
                    return b;
            return nullptr;
        };
        const auto click = [&] (juce::Button& b) { b.onClick(); settle(); };
        const auto listed = [&] { return browser().getVisibleNames().joinIntoString (" | "); };
        const auto restoreRow = [&] { return rowOf ("Restore factory presets"); };
        const auto snapshot = [&] (const juce::String& file) { savePng (*editor, dir.getChildFile (file), 1.0f); };
        const auto confirmFits = [&]
        {
            const auto width = confirm().getYesButton().getX() - 2 * Theme::Space::m;
            return juce::GlyphArrangement::getStringWidthInt (Theme::font (Theme::Type::body), confirm().getText()) <= width
                && juce::GlyphArrangement::getStringWidthInt (Theme::font (Theme::Type::small), confirm().getDetail()) <= width;
        };

        check (session().saveAs ("Solo da ponte", "Live").isEmpty() && session().saveAs ("Base", {}).isEmpty(), "(dois presets do usuário; 'Base' aberto)"_u);
        const auto base = libraryDir.getChildFile ("Presets/Base.timbrex"), solo = libraryDir.getChildFile ("Presets/Live/Solo da ponte.timbrex");

        editor->openPresetBrowser (false);
        settle();
        auto* button = trashButton();
        check (button != nullptr && button->getTitle() == "Delete preset Base" && findAll<ui::IconButton> (browser()).size() == 1, "lixeira só na linha selecionada, com nome acessível"_u);
        check (button != nullptr && button->getWantsKeyboardFocus() && button->getTooltip().contains ("Delete"), "a lixeira tem foco do teclado e diz o atalho"_u);
        snapshot ("preset-excluir-navegador.png");

        // teclado: Tab chega na lixeira; com o foco nela, as setas continuam na lista
        const auto tabStops = browser().createKeyboardFocusTraverser()->getAllComponents (&browser());
        check (std::find (tabStops.begin(), tabStops.end(), static_cast<juce::Component*> (trashButton())) != tabStops.end(), "Tab alcança a lixeira"_u);
        if (editor->getPeer() != nullptr)
        {
            select ("Ambient");
            trashButton()->grabKeyboardFocus();
            editor->getPeer()->handleKeyPress (juce::KeyPress::downKey, 0);
            settle();
            check (list->getSelectedRow() == rowOf ("Lyrical Solo") && list->hasKeyboardFocus (true), "seta com o foco na lixeira: seleção anda e o foco não se perde"_u);
        }

        {   // o ponteiro parado sobre a lista não desfaz a seleção do teclado; ao andar, volta a escolher
            select ("Ambient");
            const auto spot = list->getRowPosition (rowOf ("British Crunch"), true).getCentre().toFloat();
            browser().mouseMove (makeEvent (*list, spot));
            const bool hovers = list->getSelectedRow() == rowOf ("British Crunch");
            select ("Ambient");
            browser().mouseMove (makeEvent (*list, spot));
            const bool stays = list->getSelectedRow() == rowOf ("Ambient");
            browser().mouseMove (makeEvent (*list, spot.translated (4.0f, 0.0f)));
            check (hovers && stays && list->getSelectedRow() == rowOf ("British Crunch"), "ponteiro parado sobre a lista não rouba a seleção; andando, seleciona"_u);
            browser().close();   // reabrir volta a valer a posição real do ponteiro, e não a deste teste
            editor->openPresetBrowser (false);
            settle();
        }

        // lixeira -> pergunta -> Cancel
        select ("British Crunch");
        check (trashButton() != nullptr && trashButton()->getTitle() == "Delete preset British Crunch", "a lixeira acompanha a seleção"_u);
        click (*trashButton());
        check (confirm().isVisible() && confirm().getText().contains ("British Crunch") && confirm().getDetail().contains ("Restore factory presets")
                   && confirm().getYesButton().getButtonText() == "Delete" && editor->isPresetBrowserOpen(),
               "pergunta antes, sobre o navegador: '"_u + confirm().getText() + "' / '" + confirm().getDetail() + "'");
        check (confirm().isShowing() && editor->getComponentAt (confirm().getBounds().getCentre()) != &browser()
                   && confirm().isParentOf (editor->getComponentAt (editor->getLocalPoint (&confirm().getCancelButton(), confirm().getCancelButton().getLocalBounds().getCentre()))) ,
               "a faixa fica por cima do navegador (recebe o clique)"_u);
        click (confirm().getCancelButton());
        check (! confirm().isVisible() && listed().contains ("British Crunch"), "Cancel não exclui"_u);

        // confirmar: de fábrica
        click (*trashButton());
        click (confirm().getYesButton());
        check (editor->isPresetBrowserOpen() && ! listed().contains ("British Crunch") && restoreRow() >= 0 && topName() == "Base",
               "de fábrica excluído sai da lista; 'Restore factory presets' aparece; o aberto continua: "_u + listed());
        check (list->getSelectedRow() == rowOf ("Modern High Gain"), "a seleção fica no vizinho"_u);
        browser().setSearch ("crunch");
        check (browser().getVisibleNames().isEmpty() && restoreRow() < 0, "a busca não acha o excluído"_u);
        browser().setSearch ({});

        // atalho: Delete e Backspace na lista; Escape cancela
        const bool hasPeer = editor->getPeer() != nullptr;
        for (const int code : { (int) juce::KeyPress::deleteKey, (int) juce::KeyPress::backspaceKey })
        {
            select ("Ambient");
            list->grabKeyboardFocus();
            list->keyPressed (key (code));
            check (confirm().isVisible() && confirm().getText().contains ("Ambient"), "Delete/Backspace na lista pergunta"_u);
            confirm().keyPressed (key (juce::KeyPress::escapeKey));
            check (! confirm().isVisible() && listed().contains ("Ambient") && editor->isPresetBrowserOpen() && (! hasPeer || list->hasKeyboardFocus (true)),
                   "Escape cancela e o foco volta à lista"_u);
        }

        // digitando na busca e no nome: não pergunta e não tira o bloco que está por baixo
        const auto chain = proc.getChain();
        if (hasPeer)
        {
            const auto editors = findAll<juce::TextEditor> (browser());
            check (editors.size() == 2, "(campos de busca e de nome)");
            for (auto* field : editors)
            {
                field->grabKeyboardFocus();
                editor->getPeer()->handleKeyPress (juce::KeyPress::backspaceKey, 0);
                editor->getPeer()->handleKeyPress (juce::KeyPress::deleteKey, 0);
                settle();
                check (! confirm().isVisible() && proc.getChain() == chain && editor->isPresetBrowserOpen(), "Delete/Backspace digitando em '"_u + field->getTitle() + "' não exclui nada");
            }
        }
        check (browser().keyPressed (key (juce::KeyPress::deleteKey)) && editor->keyPressed (key (juce::KeyPress::backspaceKey)) && proc.getChain() == chain,
               "com o navegador aberto, Delete não remove o bloco por baixo"_u);

        // clique direito: menu Delete, como no cartão do bloco
        for (const auto& e : session().scan())
            if (e.file == solo)
            {
                auto menu = browser().buildPresetMenu (e);
                int items = 0;
                for (juce::PopupMenu::MenuItemIterator it (menu); it.next(); ++items)
                {
                    check (it.getItem().text == "Delete" && it.getItem().image != nullptr, "menu do preset: Delete com ícone"_u);
                    it.getItem().action();
                }
                check (items == 1 && confirm().isVisible() && confirm().getText().contains ("Solo da ponte") && confirm().getDetail().contains ("Trash"),
                       "o menu pede a mesma confirmação, avisando da Lixeira: "_u + confirm().getDetail());
            }

        click (confirm().getCancelButton());
        const auto loaded = proc.getPresetName();
        list->getModel()->listBoxItemClicked (rowOf ("Ambient"), makeEvent (*list, {}, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier)));
        juce::PopupMenu::dismissAllActiveMenus();
        settle();
        check (proc.getPresetName() == loaded && editor->isPresetBrowserOpen(), "clique direito abre o menu, não o preset"_u);

        // arquivo que sumiu por fora (Finder) entre a lista e a exclusão
        check (session().saveAs ("Sumido", {}).isEmpty() && session().load (*[&]
                   { for (const auto& e : session().scan()) if (e.file == base) return std::optional (e); return std::optional<ui::PresetSession::Entry>(); }()).ok,
               "(Sumido salvo, Base aberto de novo)"_u);
        browser().refresh();
        select ("Sumido");
        click (*trashButton());
        libraryDir.getChildFile ("Presets/Sumido.timbrex").deleteFile();
        click (confirm().getYesButton());
        check (! listed().contains ("Sumido") && ! status()->hasError() && status()->getMessage().contains ("already gone"), "arquivo que já sumiu: sai da lista: "_u + status()->getMessage());
        for (const auto& e : session().scan())
            if (e.file == solo)
                browser().buildPresetMenu (e), browser().onDelete (e);

        // a Lixeira falhou
        trashWorks = false;
        click (confirm().getYesButton());
        check (solo.existsAsFile() && listed().contains ("Solo da ponte") && status()->hasError() && status()->getMessage().contains ("Trash"),
               "falha na Lixeira: o arquivo fica, continua na lista e a mensagem aparece: "_u + status()->getMessage());
        snapshot ("preset-excluir-falhou.png");
        trashWorks = true;
        select ("Solo da ponte");
        click (*trashButton());
        click (confirm().getYesButton());
        check (! solo.existsAsFile() && trash.getChildFile ("Solo da ponte.timbrex").existsAsFile() && ! listed().contains ("Solo da ponte") && status()->getMessage().contains ("Trash")
                   && ! status()->hasError() && topName() == "Base",
               "do usuário: vai para a Lixeira e sai da lista: "_u + status()->getMessage());

        // o preset aberto, com mudanças não salvas
        browser().close();
        auto* mix = proc.apvts.getParameter ("room1.mix");
        mix->beginChangeGesture();
        mix->setValueNotifyingHost (0.9f);
        mix->endChangeGesture();
        settle();
        const auto cards = findAll<ui::BlockCard> (*editor).size();
        const float mixBefore = mix->getValue();
        const bool couldUndo = proc.canUndo();
        editor->openPresetBrowser (false);
        select ("Base");
        click (*trashButton());
        check (confirm().getDetail().contains ("Untitled") && confirmFits(), "a pergunta avisa que o som fica: "_u + confirm().getDetail());
        snapshot ("preset-excluir-confirmar.png");
        click (confirm().getYesButton());
        check (topName() == "Untitled" && findAll<ui::TopBar> (*editor)[0]->isModified() && browser().getNameField().isEmpty() && ! browser().getSaveButton().isEnabled()
                   && findAll<ui::BlockCard> (*editor).size() == cards && mix->getValue() == mixBefore && proc.canUndo() == couldUndo,
               "excluir o aberto: 'Untitled', mesmo som e histórico, o ponto das mudanças fica e o nome sai do 'Save as'"_u);
        browser().close();
        check (editor->keyPressed (key ('s', cmd)) && editor->isPresetBrowserOpen() && browser().getNameField().isEmpty() && ! base.existsAsFile(), "Save abre o 'Save as'"_u);
        browser().close();
        editor->newPresetRequested();
        check (confirm().isVisible(), "as mudanças continuam protegidas pela confirmação"_u);
        click (confirm().getCancelButton());

        // a pergunta não sobrevive ao navegador
        editor->openPresetBrowser (false);
        select ("Ambient");
        click (*trashButton());
        browser().close();
        check (! confirm().isVisible(), "fechar o navegador cancela a pergunta"_u);
        editor->openPresetBrowser (false);
        select ("Ambient");
        click (*trashButton());
        editor->openPresetBrowser (true);   // Cmd/Ctrl+S passa pela faixa
        check (! confirm().isVisible() && listed().contains ("Ambient"), "reabrir o navegador cancela a pergunta (não fica por baixo dele)"_u);
        browser().close();

        // todos os de fábrica: estado vazio, ← → e reabrir
        editor->openPresetBrowser (false);
        for (const auto& name : ui::PresetSession::factoryNames())
        {
            select (name);
            click (*trashButton());
            click (confirm().getYesButton());
        }
        check (listed().isEmpty() && restoreRow() >= 0, "tudo excluído: lista sem presets, com 'Restore factory presets'"_u);
        snapshot ("preset-excluir-vazio.png");
        browser().close();
        editor->stepPreset (1);
        check (topName() == "Untitled" && ! editor->isPresetBrowserOpen() && status()->getMessage().contains ("No other preset"), "← → sem presets: aviso, sem carregar nada"_u);
        editor.reset();
        openEditor();
        editor->openPresetBrowser (false);
        check (listed().isEmpty() && restoreRow() >= 0, "depois de reabrir o app, os excluídos continuam fora"_u);
        browser().close();

        // primeira abertura sem nenhum de fábrica
        const auto overlay = [&] { return findAll<ui::OnboardingOverlay> (*editor)[0]; };
        editor->openOnboarding();
        overlay()->goTo (2);
        check (overlay()->getPresetButton (0) == nullptr, "passo 3 sem presets de fábrica: sem botões"_u);
        snapshot ("preset-excluir-onboarding-vazio.png");
        overlay()->onFinished();

        // restaurar pela linha da lista, no teclado
        editor->openPresetBrowser (false);
        list->selectRow (restoreRow());
        list->keyPressed (key (juce::KeyPress::returnKey));
        settle();
        check (browser().getVisibleNames().size() == 5 && restoreRow() < 0, "'Restore factory presets' devolve os 5 de fábrica: "_u + listed());

        // onboarding: o índice do botão é o da lista visível
        for (const auto& name : { "Bright Clean", "Ambient" })
        {
            select (name);
            click (*trashButton());
            click (confirm().getYesButton());
        }
        browser().close();
        editor->openOnboarding();
        overlay()->goTo (2);
        check (overlay()->getPresetButton (2) != nullptr && overlay()->getPresetButton (3) == nullptr && overlay()->getPresetButton (0)->getButtonText() == "British Crunch",
               "passo 3 só com os três que restam"_u);
        overlay()->getPresetButton (1)->onClick();
        settle();
        check (proc.getPresetName() == "Modern High Gain", "o segundo botão carrega o preset escrito nele ("_u + proc.getPresetName() + ")");
        overlay()->onFinished();

        // janela mínima
        editor->setSize (960, 600);
        settle();
        editor->openPresetBrowser (false);
        select ("Modern High Gain");
        settle();
        snapshot ("preset-excluir-navegador-960.png");
        click (*trashButton());
        check (confirm().isVisible() && confirmFits() && editor->getLocalBounds().contains (confirm().getBounds()), "a 960×600 a pergunta cabe inteira"_u);
        snapshot ("preset-excluir-confirmar-960.png");
        click (confirm().getCancelButton());

        editor.reset();
        trash.deleteRecursively();
        resetPrefs (true);
    }

    void testPresets (const juce::File& dir)
    {
        std::cout << "Presets, desfazer e arquivo não encontrado (TBX-307)\n";
        const auto settle = [] { settleUi(); };
        const juce::ModifierKeys cmd (juce::ModifierKeys::commandModifier), cmdShift (juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier);
        libraryDir.deleteRecursively();
        resetPrefs (true);

        Rig rig;
        auto& proc = rig.proc;
        proc.getUndoManager().clearUndoHistory();   // o Rig carrega a captura e desliga a reverb como um usuário faria (desfazível); o plugin recém-aberto não tem histórico
        auto editor = makeEditor (proc);
        editor->setSize (1280, 800);
        editor->addToDesktop (0);   // o foco do teclado só existe numa janela
        editor->setVisible (true);
        settle();
        const bool hasPeer = editor->getPeer() != nullptr;
        auto& session = editor->getPresetSession();
        auto& browser = editor->getPresetBrowser();
        auto* topBar = findAll<ui::TopBar> (*editor)[0];

        const auto iconBtn = [&] (const juce::String& title) -> ui::IconButton*
        {
            for (auto* b : findAll<ui::IconButton> (*topBar))
                if (b->getTitle() == title)
                    return b;
            return nullptr;
        };
        const auto textBtn = [&] (juce::Component& root, const juce::String& text) -> juce::TextButton*
        {
            for (auto* b : findAll<juce::TextButton> (root))
                if (b->getButtonText() == text)
                    return b;
            return nullptr;
        };
        const auto nameButton = [&]() -> juce::Button*
        {
            for (auto* b : findAll<juce::Button> (*topBar))
                if (b->getTitle().startsWith ("Preset ") && dynamic_cast<ui::IconButton*> (b) == nullptr)
                    return b;
            return nullptr;
        };
        const auto param = [&] (const juce::String& id) { return proc.apvts.getParameter (id); };
        const auto fileJson = [&] { return proc.getPresetJson().replace ("\r\n", "\n").trim(); };   // o JSON em memória usa CRLF (JUCE); o arquivo sai com LF
        const auto real = [&] (const juce::String& id) { auto* p = param (id); return p->convertFrom0to1 (p->getValue()); };
        const auto tweak = [&] (const juce::String& id, float normalised)   // um gesto de knob
        {
            auto* p = param (id);
            p->beginChangeGesture();
            p->setValueNotifyingHost (normalised);
            p->endChangeGesture();
            settle();
        };
        const auto openEntry = [&] (const juce::String& name)   // digita na busca e dá Enter na lista
        {
            browser.setSearch (name);
            browser.getList().keyPressed (key (juce::KeyPress::returnKey));
            settle();
        };

        // pastas de teste, nunca as do usuário
        check (proc.getLibraryFolder() == libraryDir && session.getFolder() == libraryDir.getChildFile ("Presets"),
               "biblioteca de teste em uso: "_u + session.getFolder().getFullPathName());
        check (nameButton() != nullptr && nameButton()->getTitle() == "Preset Untitled", "barra: seletor com 'Untitled' no começo (" + (nameButton() ? nameButton()->getTitle() : juce::String()) + ")");
        check (! topBar->isModified() && iconBtn ("Undo") != nullptr && ! iconBtn ("Undo")->isEnabled() && ! iconBtn ("Redo")->isEnabled(),
               "sem mudanças: sem ponto, desfazer e refazer desabilitados");

        // --- os 5 presets de fábrica ---
        check (ui::PresetSession::numFactory() == 5, "5 presets de fábrica embutidos");
        const juce::StringArray expectedNames { "Bright Clean", "British Crunch", "Modern High Gain", "Ambient", "Lyrical Solo" };
        check (ui::PresetSession::factoryNames() == expectedNames, "nomes de fábrica: "_u + ui::PresetSession::factoryNames().joinIntoString (" | "));
        const std::pair<const char*, int> resources[] = { { BinaryData::limpo_timbrex, BinaryData::limpo_timbrexSize }, { BinaryData::crunch_timbrex, BinaryData::crunch_timbrexSize },
                                                          { BinaryData::highgain_timbrex, BinaryData::highgain_timbrexSize }, { BinaryData::ambiente_timbrex, BinaryData::ambiente_timbrexSize },
                                                          { BinaryData::solo_timbrex, BinaryData::solo_timbrexSize } };
        check (proc.getBlockFile ("amp1") != juce::File(), "(antes) o amp tem a captura de exemplo carregada");
        for (int i = 0; i < ui::PresetSession::numFactory(); ++i)
        {
            const auto entry = ui::PresetSession::factoryEntry (i);
            const auto parsed = juce::JSON::parse (juce::String::fromUTF8 (resources[i].first, resources[i].second));
            const auto result = session.load (entry);
            juce::StringArray ids;
            for (const auto& b : *parsed["chain"].getArray())
                ids.add (b["id"].toString());
            bool paramsOk = true;
            juce::String firstBad;
            for (const auto& b : *parsed["chain"].getArray())
                if (auto* ps = b["params"].getDynamicObject())
                    for (const auto& nv : ps->getProperties())
                        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (param (b["id"].toString() + "." + nv.name.toString())))
                        {
                            const float actual = ranged->convertFrom0to1 (ranged->getValue());
                            if (std::abs (actual - (float) (double) nv.value) > ranged->getNormalisableRange().interval * 0.5f + 1e-3f)
                                paramsOk = false, firstBad = nv.name.toString();
                        }
                        else
                            paramsOk = false, firstBad = "(desconhecido) " + nv.name.toString();
            check (result.ok && result.warnings.isEmpty() && proc.getChain() == ids && paramsOk && proc.getPresetName() == entry.name,
                   "fábrica '" + entry.name + "' carrega sem erro nem aviso, cadeia " + proc.getChain().joinIntoString (",") + " e parâmetros no valor do arquivo"
                       + (firstBad.isEmpty() ? juce::String() : " (fora: " + firstBad + ")"));
            check (proc.getBlockFile ("amp1") == juce::File() && proc.getMissingFile ("amp1") == juce::File() && ! session.isModified(),
                   "  '" + entry.name + "': amp sem captura (aguarda a do usuário), sem 'arquivo não encontrado', preset limpo (sem ponto)");
            settle();
            const float rms = renderRms (proc, 0.5);
            check (rms > 1e-4f && rms < 2.0f, "  '" + entry.name + "': som feito pelos blocos internos, RMS " + juce::String (rms, 4) + " (finito, não mudo)");
        }

        // o preset de fábrica não desfaz a calibração da entrada nem o volume
        tweak (ParamIDs::inputGain, param (ParamIDs::inputGain)->convertTo0to1 (6.0f));
        tweak (ParamIDs::outputGain, param (ParamIDs::outputGain)->convertTo0to1 (-12.0f));
        check (session.load (ui::PresetSession::factoryEntry (1)).ok && std::abs (real (ParamIDs::inputGain) - 6.0f) < 0.15f && std::abs (real (ParamIDs::outputGain) + 12.0f) < 0.15f,
               "preset de fábrica mantém o ganho de entrada (+6 dB) e o volume (-12 dB) de agora: "_u + juce::String (real (ParamIDs::inputGain), 1) + " / " + juce::String (real (ParamIDs::outputGain), 1));
        check (! proc.canUndo(), "carregar o preset de fábrica deixa o histórico de desfazer vazio");

        // --- ponto de modificado ---
        session.load (ui::PresetSession::factoryEntry (0));   // Limpo Brilhante
        settle();
        check (! topBar->isModified() && topBar->getPresetName() == "Bright Clean" && nameButton()->getTitle() == "Preset Bright Clean", "barra mostra 'Bright Clean' sem ponto");
        savePng (*editor, dir.getChildFile ("preset-barra.png"), 1.0f);
        tweak ("room1.mix", 0.8f);
        check (topBar->isModified() && session.isModified() && nameButton()->getTitle() == "Preset Bright Clean, modified",
               "mexer num knob acende o ponto de modificado ("_u + nameButton()->getTitle() + ")");
        savePng (*editor, dir.getChildFile ("preset-modificado.png"), 1.0f);

        // --- Salvar: preset de fábrica pede nome (Salvar como) ---
        check (! session.canSaveInPlace() && editor->keyPressed (key ('s', cmd)) && editor->isPresetBrowserOpen() && (! hasPeer || browser.getNameField().hasKeyboardFocus (true)),
               "Cmd+S num preset sem arquivo abre o navegador com o foco no nome");
        check (browser.getNameField().getText() == "Bright Clean" && browser.getSaveButton().getButtonText() == "Save", "o campo vem com o nome atual; botão 'Save'");
        browser.getNameField().setText ("", true);
        settle();   // o TextEditor avisa o ouvinte de forma assíncrona
        check (! browser.getSaveButton().isEnabled(), "sem nome o botão fica desabilitado");
        browser.getNameField().setText ("Meu Teste", true);
        settle();
        savePng (*editor, dir.getChildFile ("preset-salvar-como.png"), 1.0f);
        browser.getSaveButton().onClick();
        settle();
        const auto saved = libraryDir.getChildFile ("Presets/Meu Teste.timbrex");
        check (saved.existsAsFile() && ! editor->isPresetBrowserOpen() && proc.getPresetName() == "Meu Teste" && ! session.isModified() && session.canSaveInPlace(),
               "Salvar grava Presets/Meu Teste.timbrex, fecha o navegador, o ponto some e o preset passa a ser do usuário");
        const auto savedJson = juce::JSON::parse (saved.loadFileAsString());
        check (saved.loadFileAsString().trim() == fileJson() && std::abs ((double) savedJson["chain"][7]["params"]["mix"] - 0.8) < 0.011,
               "o arquivo salvo é o JSON do preset de agora (reverb mix 0,8)");
        check (! topBar->isModified(), "barra sem ponto depois de salvar");

        {   // preset de uma versão mais nova (ADR-005, regra 3): nunca por cima sem perguntar
            const auto newer = libraryDir.getChildFile ("Presets/Do Futuro.timbrex");
            auto future = juce::JSON::parse (saved.loadFileAsString());
            future.getDynamicObject()->setProperty ("version", preset::currentVersion + 1);
            future.getDynamicObject()->setProperty ("name", "Do Futuro");
            future.getDynamicObject()->setProperty ("novidade", 1);
            const auto text = juce::JSON::toString (future);
            newer.replaceWithText (text);
            session.scan();
            const auto& all = session.getEntries();
            session.load (*std::find_if (all.begin(), all.end(), [] (const auto& e) { return e.name == "Do Futuro"; }));
            tweak ("room1.mix", 0.3f);
            editor->keyPressed (key ('s', cmd));
            auto& banner = editor->getConfirmBanner();
            check (proc.isPresetFromNewerVersion() && banner.isVisible() && newer.loadFileAsString() == text, "Save num preset de versão mais nova pergunta, sem gravar: "_u + banner.getText());
            banner.getYesButton().onClick();
            settle();
            check (editor->isPresetBrowserOpen() && browser.getNameField().getText() == "Do Futuro (copy)" && browser.getSaveButton().getButtonText() == "Save" && newer.loadFileAsString() == text, "Save a Copy sugere outro nome, e o original fica intacto"_u);
            browser.getSaveButton().onClick();
            settle();
            check (newer.loadFileAsString() == text && libraryDir.getChildFile ("Presets/Do Futuro (copy).timbrex").existsAsFile() && ! proc.isPresetFromNewerVersion(), "a cópia é gravada na versão atual"_u);
            {   // TBX-745: um arquivo sai do disco com o navegador aberto, e a seta relê a pasta. A lista tem de acompanhar, senão desenhar a linha derruba o app
                const auto folder = libraryDir.getChildFile ("Presets");
                for (const auto* name : { "Lista 1", "Lista 2", "Lista 3" })
                    folder.getChildFile (juce::String (name) + ".timbrex").replaceWithText (saved.loadFileAsString());
                session.scan();
                const auto& listed = session.getEntries();
                session.load (*std::find_if (listed.begin(), listed.end(), [] (const auto& e) { return e.name == "Lista 1"; }));
                tweak ("room1.mix", 0.47f);   // com mudanças não salvas a seta pergunta, e o navegador continua aberto
                editor->openPresetBrowser (false);
                settle();
                const bool before = browser.getVisibleNames().contains ("Lista 3");
                for (const auto* name : { "Lista 2", "Lista 3" })
                    folder.getChildFile (juce::String (name) + ".timbrex").deleteFile();
                editor->keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
                settle();
                savePng (*editor, dir.getChildFile ("presets-arquivo-sumiu.png"), 1.0f);
                check (before && editor->isPresetBrowserOpen() && browser.getVisibleNames().contains ("Lista 1") && ! browser.getVisibleNames().contains ("Lista 2") && ! browser.getVisibleNames().contains ("Lista 3"),
                       "arquivo apagado por fora com o navegador aberto: a lista acompanha, sem cair"_u);
                browser.close();
                folder.getChildFile ("Lista 1.timbrex").deleteFile();
                session.scan();
            }
            {   // TBX-744: um bloco que saiu do app também não é apagado do arquivo sem perguntar
                const auto file = libraryDir.getChildFile ("Presets/Com Harmonizer.timbrex");
                const juce::String old (R"({ "format": "timbrex", "version": 5, "name": "Com Harmonizer", "chain": [ { "id": "harmonizer1", "type": "harmonizer" }, { "id": "delay1", "type": "delay" } ] })");
                file.replaceWithText (old);
                session.scan();
                const auto& now = session.getEntries();
                session.load (*std::find_if (now.begin(), now.end(), [] (const auto& e) { return e.name == "Com Harmonizer"; }));
                settle();
                editor->keyPressed (key ('s', cmd));
                check (banner.isVisible() && banner.getText().contains ("without") && file.loadFileAsString() == old, "Save num preset aberto sem um bloco pergunta, sem gravar: "_u + banner.getText());
                banner.getYesButton().onClick();
                settle();
                check (editor->isPresetBrowserOpen() && browser.getNameField().getText() == "Com Harmonizer (copy)" && file.loadFileAsString() == old, "Save a Copy: o arquivo com o Harmonizer fica intacto"_u);
                browser.close();   // o arquivo sai do disco logo abaixo
                settle();
                check (findAll<ui::StatusBar> (*makeEditor (proc))[0]->getMessage().contains ("Harmonizer was removed"), "a janela aberta com uma sessão que tinha o Harmonizer avisa"_u);
                file.deleteFile();
                session.scan();
            }
            proc.loadPresetJson (text);
            check (findAll<ui::StatusBar> (*makeEditor (proc))[0]->getMessage().contains ("newer Timbrex"), "a janela aberta com um estado de versão mais nova avisa"_u);
            newer.deleteFile();
            libraryDir.getChildFile ("Presets/Do Futuro (copy).timbrex").deleteFile();
            session.scan();
            const auto& again = session.getEntries();
            session.load (*std::find_if (again.begin(), again.end(), [] (const auto& e) { return e.name == "Meu Teste"; }));
            settle();
        }

        // Cmd+S de novo: grava por cima, sem abrir nada
        tweak ("room1.mix", 0.3f);
        check (topBar->isModified(), "mexer de novo acende o ponto");
        check (editor->keyPressed (key ('s', cmd)) && ! editor->isPresetBrowserOpen() && ! session.isModified() && saved.loadFileAsString().trim() == fileJson(),
               "Cmd+S em preset do usuário grava por cima (sem navegador) e apaga o ponto");
        settle();
        check (! topBar->isModified(), "barra sem ponto");

        // mais presets: outro na raiz e um numa subpasta
        tweak ("delay1.mix", 0.5f);
        check (session.saveAs ("Outro", {}).isEmpty() && libraryDir.getChildFile ("Presets/Outro.timbrex").existsAsFile(), "saveAs na raiz");
        libraryDir.getChildFile ("Presets/Solos").createDirectory();
        check (session.saveAs ("Solo de Teste", "Solos").isEmpty() && libraryDir.getChildFile ("Presets/Solos/Solo de Teste.timbrex").existsAsFile(), "saveAs em subpasta (Solos/)");
        check (session.saveAs ("a/../../fora", {}).isEmpty() && libraryDir.getChildFile ("Presets/a....fora.timbrex").existsAsFile() && ! libraryDir.getChildFile ("fora.timbrex").existsAsFile(),
               "nome com barras não escapa da pasta de presets (vira 'a....fora')");
        libraryDir.getChildFile ("Presets/a....fora.timbrex").deleteFile();
        check (! session.saveAs ("x", "../..").isEmpty() && ! session.saveAs ("   ", {}).isEmpty() && ! session.saveAs ("???", {}).isEmpty(),
               "pasta fora de Presets/, nome vazio ou só de caracteres inválidos são recusados");

        // --- navegador: lista, busca, pastas ---
        session.load (ui::PresetSession::factoryEntry (1));   // Crunch
        settle();
        nameButton()->onClick();
        settle();
        check (editor->isPresetBrowserOpen(), "clicar no nome abre o navegador");
        const auto names = browser.getVisibleNames();
        check (names.contains ("British Crunch") && names.contains ("Meu Teste") && names.contains ("Solo de Teste") && names.size() == 8,
               "lista: 5 de fábrica, 2 na raiz e 1 na subpasta ("_u + names.joinIntoString (" | ") + ")");
        savePng (*editor, dir.getChildFile ("preset-navegador.png"), 1.0f);
        browser.setSearch ("crunch");
        check (browser.getVisibleNames() == juce::StringArray ("British Crunch"), "busca 'crunch' acha só o Crunch");
        browser.setSearch ("solos");
        check (browser.getVisibleNames() == juce::StringArray ("Solo de Teste"), "busca pelo nome da pasta ('solos') acha o preset da pasta");
        savePng (*editor, dir.getChildFile ("preset-navegador-busca.png"), 1.0f);
        browser.setSearch ("zzz");
        check (browser.getVisibleNames().isEmpty(), "busca sem resultado: lista vazia ('Nenhum preset encontrado')");
        browser.setSearch ({});
        browser.keyPressed (key (juce::KeyPress::escapeKey));
        check (! editor->isPresetBrowserOpen(), "Esc fecha o navegador");

        // abrir pelo navegador (sem mudanças)
        nameButton()->onClick();
        openEntry ("Ambient");
        check (proc.getPresetName() == "Ambient" && ! editor->isPresetBrowserOpen() && ! session.isModified() && proc.getChain().contains ("chorus1"),
               "Enter na busca carrega o preset 'Ambient', fecha o navegador e não deixa ponto");
        nameButton()->onClick();
        openEntry ("Solo de Teste");
        check (proc.getPresetName() == "Solo de Teste" && session.getCurrent() && session.getCurrent()->folder == "Solos", "carrega preset de subpasta pelo navegador (salvar e carregar)");
        check (std::abs (real ("delay1.mix") - 0.5f) < 0.011f, "o preset do usuário voltou com o valor salvo (delay mix 0,5): "_u + juce::String (real ("delay1.mix"), 2));

        // --- confirmar antes de descartar ---
        tweak ("room1.mix", 0.9f);
        nameButton()->onClick();
        openEntry ("Bright");
        check (editor->isPresetBrowserOpen() && browser.hasPending() && proc.getPresetName() == "Solo de Teste" && session.isModified(),
               "com mudanças não salvas, abrir outro preset pede confirmação e não troca ainda");
        savePng (*editor, dir.getChildFile ("preset-confirmar.png"), 1.0f);
        textBtn (browser, "Cancel")->onClick();
        check (! browser.hasPending() && proc.getPresetName() == "Solo de Teste" && session.isModified(), "Cancelar mantém o preset e as mudanças");
        openEntry ("Bright");
        textBtn (browser, "Discard and open")->onClick();
        settle();
        check (proc.getPresetName() == "Bright Clean" && ! editor->isPresetBrowserOpen() && ! session.isModified(), "'Descartar e abrir' carrega o outro e fecha");

        // --- ← → e botões de anterior e próximo ---
        check (editor->keyPressed (key (juce::KeyPress::rightKey)) && proc.getPresetName() == "British Crunch", "→ carrega o próximo de fábrica (British Crunch)");
        check (editor->keyPressed (key (juce::KeyPress::leftKey)) && editor->keyPressed (key (juce::KeyPress::leftKey)) && proc.getPresetName() == "Lyrical Solo",
               "← duas vezes dá a volta até o último (Lyrical Solo)");
        iconBtn ("Next preset")->onClick();
        check (proc.getPresetName() == "Bright Clean", "botão ▶ do último dá a volta ao primeiro");
        iconBtn ("Previous preset")->onClick();
        check (proc.getPresetName() == "Lyrical Solo", "botão ◀ volta");
        session.load (*std::find_if (session.getEntries().begin(), session.getEntries().end(), [] (const auto& e) { return e.name == "Meu Teste"; }));
        check (editor->keyPressed (key (juce::KeyPress::rightKey)) && proc.getPresetName() == "Outro", "→ num preset do usuário anda só pelos da mesma pasta (Meu Teste -> Outro)");
        check (editor->keyPressed (key (juce::KeyPress::rightKey)) && proc.getPresetName() == "Meu Teste", "e dá a volta dentro da pasta");
        tweak ("room1.mix", 0.77f);
        editor->keyPressed (key (juce::KeyPress::rightKey));
        check (editor->isPresetBrowserOpen() && browser.hasPending() && proc.getPresetName() == "Meu Teste", "→ com mudanças não salvas abre o navegador pedindo confirmação");
        browser.keyPressed (key (juce::KeyPress::escapeKey));

        // --- desfazer e refazer ---
        session.load (ui::PresetSession::factoryEntry (0));
        settle();
        check (! iconBtn ("Undo")->isEnabled() && ! iconBtn ("Redo")->isEnabled(), "depois de carregar o preset: desfazer e refazer desabilitados");
        proc.setBlockEnabled ("delay1", ! (param ("delay1.bypass")->getValue() < 0.5f));   // liga o delay (estava desligado no Limpo)
        const auto delayOn = [&] { return param ("delay1.bypass")->getValue() < 0.5f; };
        settle();
        check (delayOn() && iconBtn ("Undo")->isEnabled() && ! iconBtn ("Redo")->isEnabled() && topBar->isModified(), "ligar o delay: desfazer habilita (via change listener) e o ponto acende");
        iconBtn ("Undo")->onClick();
        settle();
        check (! delayOn() && ! iconBtn ("Undo")->isEnabled() && iconBtn ("Redo")->isEnabled() && ! topBar->isModified(), "botão desfazer desliga o delay de novo; refazer habilita; o ponto some");
        iconBtn ("Redo")->onClick();
        settle();
        check (delayOn() && iconBtn ("Undo")->isEnabled() && ! iconBtn ("Redo")->isEnabled(), "botão refazer liga de novo");
        check (editor->keyPressed (key ('z', cmd)) && ! delayOn(), "Cmd+Z desfaz");
        check (editor->keyPressed (key ('z', cmdShift)) && delayOn(), "Shift+Cmd+Z refaz");
        tweak ("delay1.mix", 0.7f);
        const float mixNow = real ("delay1.mix");
        check (editor->keyPressed (key ('z', cmd)) && std::abs (real ("delay1.mix") - mixNow) > 0.1f, "Cmd+Z desfaz o gesto de um knob (delay mix "_u + juce::String (mixNow, 2) + " -> " + juce::String (real ("delay1.mix"), 2) + ")");
        editor->keyPressed (key ('z', cmdShift));
        const auto chainBefore = proc.getChain();
        const auto added = proc.addBlock ("tremolo");
        settle();
        check (added.isNotEmpty() && proc.getChain().size() == chainBefore.size() + 1, "adicionar bloco (desfazível)");
        iconBtn ("Undo")->onClick();
        settle();
        check (proc.getChain() == chainBefore, "desfazer pelo botão tira o bloco adicionado e a cadeia na tela acompanha");
        check (findAll<ui::BlockCard> (*editor).size() == (size_t) chainBefore.size(), "cartões na tela: "_u + juce::String ((int) findAll<ui::BlockCard> (*editor).size()));

        // --- arquivo não encontrado ---
        session.load (ui::PresetSession::factoryEntry (0));
        settle();
        const auto missingName = juce::String ("captura-sumida.nam");
        const auto ghost = libraryDir.getChildFile ("Presets/Com arquivo ausente.timbrex");
        ghost.replaceWithText ("{\"format\":\"timbrex\",\"version\":1,\"name\":\"Com arquivo ausente\",\"chain\":["
                               "{\"id\":\"amp1\",\"type\":\"amp\",\"file\":{\"library\":\"Capturas/" + missingName + "\",\"absolute\":\"/tmp/timbrex-nao-existe/" + missingName + "\"}},"
                               "{\"id\":\"cab1\",\"type\":\"cab\"},{\"id\":\"room1\",\"type\":\"reverb\",\"params\":{\"mix\":0.2}}]}");
        for (const auto& e : session.scan())   // direto na sessão: o navegador tem os testes dele
            if (e.file == ghost)
                session.load (e);
        editor->selectBlock ("amp1");
        settle();
        check (proc.getPresetName() == "Com arquivo ausente" && proc.getMissingFile ("amp1").getFileName() == missingName && proc.getBlockFile ("amp1") == juce::File(),
               "preset que aponta para um .nam inexistente: bloco marcado, nome do arquivo guardado ("_u + proc.getMissingFile ("amp1").getFileName() + ")");
        auto* ampPanel = findAll<ui::BlockPanel> (*editor).empty() ? nullptr : findAll<ui::BlockPanel> (*editor)[0];
        auto* locate = ampPanel != nullptr ? textBtn (*ampPanel, "Locate…"_u) : nullptr;
        check (locate != nullptr && locate->isVisible() && locate->isEnabled(), "painel do amp mostra o botão 'Localizar…'"_u);
        savePng (*editor, dir.getChildFile ("arquivo-nao-encontrado.png"), 1.0f);
        check (! session.isModified(), "carregar o preset com arquivo ausente não deixa o ponto de modificado");

        // um arquivo de verdade para localizar
        const auto found = libraryDir.getChildFile ("Capturas/captura-achada.nam");
        found.getParentDirectory().createDirectory();   // copyFileTo não cria a pasta
        check (juce::File (TIMBREX_EXAMPLE_MODELS).getChildFile ("wavenet_a1_standard.nam").copyFileTo (found), "captura de teste copiada para a biblioteca"_u);
        ampPanel->locate (found);
        settle();
        check (proc.getMissingFile ("amp1") == juce::File() && proc.getBlockFile ("amp1") == found, "Localizar resolve: a captura carrega e a marca some");
        check (textBtn (*ampPanel, "Locate…"_u) == nullptr || ! textBtn (*ampPanel, "Locate…"_u)->isVisible(), "o botão 'Localizar…' some do painel"_u);
        check (session.isModified(), "localizar muda o preset (ponto aceso)");
        savePng (*editor, dir.getChildFile ("arquivo-localizado.png"), 1.0f);
        iconBtn ("Undo")->onClick();
        settle();
        check (proc.getMissingFile ("amp1").getFileName() == missingName, "desfazer a localização volta ao 'arquivo não encontrado'");

        // --- primeira abertura, passo 3 ---
        editor.reset();
        resetPrefs (false);
        Rig rig2;
        auto first = makeEditor (rig2.proc);
        first->setSize (1280, 800);
        settle();
        auto* ov = findAll<ui::OnboardingOverlay> (*first)[0];
        auto* gain = rig2.proc.apvts.getParameter (ParamIDs::inputGain);
        gain->beginChangeGesture();
        gain->setValueNotifyingHost (gain->convertTo0to1 (5.0f));   // o que a calibração do passo 2 faz
        gain->endChangeGesture();
        ov->goTo (2);
        settle();
        check (ov->getPresetButton (0) != nullptr && ov->getPresetButton (4) != nullptr && ov->getPresetButton (4)->isVisible() && ov->getPresetButton (0)->isEnabled(),
               "passo 3: 5 botões de preset inicial, habilitados na primeira vez (a calibração não conta como mudança)");
        savePng (*first, dir.getChildFile ("onboarding-3-presets.png"), 1.0f);
        ov->getPresetButton (1)->setToggleState (true, juce::dontSendNotification);
        ov->getPresetButton (1)->onClick();
        settle();
        check (rig2.proc.getPresetName() == "British Crunch" && ov->getPickedPreset() == 1 && std::abs (gain->convertFrom0to1 (gain->getValue()) - 5.0f) < 0.15f && rig2.proc.getChain().contains ("greendrive1"),
               "escolher 'British Crunch' no passo 3 carrega o preset e mantém o ganho calibrado (+5 dB)");
        savePng (*first, dir.getChildFile ("onboarding-3-escolhido.png"), 1.0f);
        first.reset();

        resetPrefs (true);
        auto again = makeEditor (rig2.proc);
        again->setSize (1280, 800);
        settle();
        auto* chorusMix = rig2.proc.apvts.getParameter ("room1.mix");
        chorusMix->beginChangeGesture();
        chorusMix->setValueNotifyingHost (0.95f);
        chorusMix->endChangeGesture();
        settle();
        again->openOnboarding();
        auto* ov2 = findAll<ui::OnboardingOverlay> (*again)[0];
        ov2->goTo (2);
        check (! ov2->getPresetButton (0)->isEnabled(), "refazendo a primeira abertura com mudanças não salvas: botões de preset desabilitados (não descarta em silêncio)");
        savePng (*again, dir.getChildFile ("onboarding-3-bloqueado.png"), 1.0f);
        again.reset();
        resetPrefs (true);
    }

    void testFocusAndAccessibility (const juce::File& dir)
    {
        std::cout << "Ordem de Tab e acessibilidade (TBX-309)\n";
        const auto settle = [] { settleUi(); };
        resetPrefs (true);
        Rig rig;
        rig.play (0.2f, 0.2);
        auto editor = makeEditor (rig.proc);
        editor->setSize (1280, 800);
        editor->selectBlock ("delay1");
        editor->addToDesktop (0);
        editor->setVisible (true);
        settle();
        const bool hasPeer = editor->getPeer() != nullptr;
        if (! hasPeer)
            std::cout << "  info  sem janela disponível: checagens de acessibilidade e foco real puladas\n";

        // ordem de Tab: barra superior -> cadeia -> painel -> medidor de CPU, da esquerda para a direita
        const auto traverser = editor->createKeyboardFocusTraverser();
        const auto order = traverser->getAllComponents (editor.get());
        const auto regionOf = [&] (juce::Component* c)
        {
            if (c->findParentComponentOfClass<ui::TopBar>() != nullptr)    return 0;
            if (c->findParentComponentOfClass<ui::ChainView>() != nullptr) return 1;
            if (c->findParentComponentOfClass<ui::BlockPanel>() != nullptr) return 2;
            if (c->findParentComponentOfClass<ui::StatusBar>() != nullptr) return 3;   // o medidor de CPU, por último
            return 4;
        };
        const auto xOf = [&] (juce::Component* c) { return editor->getLocalPoint (c, c->getLocalBounds().getCentre()).x; };
        juce::StringArray names;
        bool regionsOk = true, leftToRight = true;
        for (size_t i = 0; i < order.size(); ++i)
        {
            const auto title = order[i]->getTitle().isNotEmpty() ? order[i]->getTitle() : order[i]->getName();
            names.add (juce::String (regionOf (order[i])) + ":" + title);
            if (i > 0 && regionOf (order[i]) < regionOf (order[i - 1]))
                regionsOk = false;
            if (i > 0 && regionOf (order[i]) == regionOf (order[i - 1]) && regionOf (order[i]) < 2 && xOf (order[i]) < xOf (order[i - 1]))
                leftToRight = false;
        }
        std::cout << "  info  ordem de Tab (região:nome): " << names.joinIntoString (" > ").toStdString() << "\n";
        const auto count = [&] (int region) { return (int) std::count_if (order.begin(), order.end(), [&] (auto* c) { return regionOf (c) == region; }); };
        check (count (0) >= 2 && count (1) >= 7 && count (2) >= 4 && count (3) == 1 && count (4) == 0, "Tab alcança barra ("_u + juce::String (count (0)) + "), cadeia (" + juce::String (count (1)) + ") e painel (" + juce::String (count (2)) + "), nada fora delas");
        check (regionsOk, "ordem de Tab: barra superior, depois cadeia, depois painel");
        check (leftToRight, "ordem de Tab: esquerda para a direita na barra e na cadeia");

        // painel: o nome do bloco (Change Model, TBX-722) e o footswitch de ligar primeiro, como no cabeçalho, depois os knobs na
        // ordem da tela, os botões de arquivo por último
        std::vector<juce::Component*> panelOrder;
        for (auto* c : order)
            if (regionOf (c) == 2)
                panelOrder.push_back (c);
        check (panelOrder.size() >= 2 && panelOrder[0]->getTitle() == "Change Model" && dynamic_cast<ui::Footswitch*> (panelOrder[1]) != nullptr,
               "painel: o primeiro foco é o nome do bloco (Change Model), depois o liga/desliga"_u);
        bool knobsAfter = true;
        for (size_t i = 1; i < panelOrder.size(); ++i)
            if (dynamic_cast<ui::Knob*> (panelOrder[i]) != nullptr && i > 1 && dynamic_cast<ui::Knob*> (panelOrder[i - 1]) != nullptr && xOf (panelOrder[i]) < xOf (panelOrder[i - 1]))
                knobsAfter = false;
        check (knobsAfter, "painel: os knobs seguem da esquerda para a direita");

        // todo controle focável tem nome acessível
        if (hasPeer)
        {
            int unnamed = 0;
            juce::StringArray bad;
            for (auto* c : order)
            {
                auto* h = c->getAccessibilityHandler();
                if (h == nullptr || h->getTitle().isEmpty())
                    ++unnamed, bad.add (c->getName() + " (" + juce::String (typeid (*c).name()) + ")");
            }
            check (unnamed == 0, "todo componente focável tem handler e nome acessível ("_u + juce::String ((int) order.size()) + " conferidos; sem nome: " + bad.joinIntoString (", ") + ")");

            // knobs do painel (+ volume de saída na cadeia): nome e valor lidos pelo leitor de tela
            int panelKnobs = 0, wrong = 0;
            bool outVolOk = false;
            for (auto* k : findAll<ui::Knob> (*editor))
            {
                auto* h = k->getAccessibilityHandler();
                auto* value = h != nullptr ? h->getValueInterface() : nullptr;
                const bool ok = h != nullptr && value != nullptr && h->getTitle() == k->getName() && k->getName().isNotEmpty()
                                && value->getCurrentValueAsString() == k->getValueText() && value->getCurrentValueAsString().isNotEmpty();
                if (! ok)
                    ++wrong;
                if (k->getName() == "Volume")
                    outVolOk = ok;
                else
                    ++panelKnobs;
            }
            check (panelKnobs == 7 && wrong == 0, "delay: 7 knobs com nome e valor acessíveis iguais ao que está na tela");
            check (outVolOk, "volume de saída: nome e valor acessíveis iguais ao que está na tela");
            if (auto* time = knobNamed (*editor, "Time"))
            {
                time->setValue (250.0, juce::sendNotificationSync);
                auto* value = time->getAccessibilityHandler()->getValueInterface();
                check (time->getAccessibilityHandler()->getTitle() == "Time" && value->getCurrentValueAsString().contains ("250") && value->getCurrentValueAsString().contains ("ms"),
                       "knob 'Tempo' a 250 ms: o leitor de tela lê '"_u + time->getAccessibilityHandler()->getTitle() + "' e '" + value->getCurrentValueAsString() + "'");
                check (time->getAccessibilityHandler()->getRole() == juce::AccessibilityRole::slider, "knob: papel 'slider' para o leitor de tela");
            }
        }

        // foco real do teclado (anel visível), uma foto por tipo de controle
        if (hasPeer)
        {
            const auto shot = [&] (juce::Component* c, const juce::String& file, const juce::String& what)
            {
                c->grabKeyboardFocus();
                settle();
                check (c->hasKeyboardFocus (false), what + ": recebeu o foco do teclado"_u);
                savePng (*editor, dir.getChildFile (file), 1.0f);
            };
            shot (cardNamed (*editor, "Gate"), "foco-cartao.png", "cartão Gate"_u);
            shot (knobNamed (*editor, "Time"), "foco-knob.png", "knob Tempo");
            for (auto* b : findAll<juce::TextButton> (*editor))
                if (b->getButtonText() == "Tuner")
                    shot (b, "foco-botao.png", "botão Afinador"_u);
        }
        editor->removeFromDesktop();
        editor.reset();
    }

    void testOnboarding (const juce::File& dir)
    {
        std::cout << "Primeira abertura e calibração (TBX-308)\n";
        const auto settle = [] { settleUi(); };
        const auto overlayOf = [] (TimbrexEditor& e) { auto all = findAll<ui::OnboardingOverlay> (e); return all.empty() ? nullptr : all[0]; };
        const auto findButton = [] (juce::Component& root, const juce::String& text) -> juce::TextButton*
        {
            for (auto* b : findAll<juce::TextButton> (root))
                if (b->getButtonText() == text)
                    return b;
            return nullptr;
        };

        // abre sozinha na primeira vez; concluir grava e não volta
        resetPrefs (false);
        Rig rig;
        auto editor = makeEditor (rig.proc);
        editor->setSize (1280, 800);
        settle();
        auto* ov = overlayOf (*editor);
        check (editor->isOnboardingOpen() && ov != nullptr && ov->getStep() == 0, "sem 'onboardingDone': abre no passo 1");
        check (! editor->keyPressed (key ('t')) && ! rig.proc.getTuner().isActive(), "com o overlay aberto, os atalhos do editor ficam parados");

        // passo 1: nível ao vivo
        ov->feedInput (0.0f, 0.033);
        savePng (*editor, dir.getChildFile ("onboarding-1-sem-sinal.png"), 1.0f);
        for (int i = 0; i < 10; ++i)
            ov->feedInput (0.15f, 0.033);
        savePng (*editor, dir.getChildFile ("onboarding-1-entrada.png"), 1.0f);

        findButton (*ov, "Continue")->onClick();
        check (ov->getStep() == 1 && findButton (*ov, "Back") != nullptr && findButton (*ov, "Start measuring") != nullptr, "Continue leva ao passo 2, com Back e 'Start measuring'");
        savePng (*editor, dir.getChildFile ("onboarding-2.png"), 1.0f);

        // calibração de ponta a ponta: seno de -26 dBFS entra pelo processor, o overlay mede 5 s e ajusta o ganho de entrada
        auto* gain = rig.proc.apvts.getParameter (ParamIDs::inputGain);
        check (std::abs (gain->convertFrom0to1 (gain->getValue())) < 1e-4f, "ganho de entrada começa em 0 dB");
        rig.play (0.05f, 0.3);
        ov->startMeasuring();
        check (ov->isMeasuring(), "'Start measuring' inicia a janela de 5 s");
        const double tick = 0.0333;   // o timer do editor, 30 Hz
        const int samplesPerTick = (int) (tick * 48000.0);
        bool shotRunning = false;
        for (double t = 0.0; t < 5.5 && ov->isMeasuring(); t += tick)
        {
            // o medidor devolve o maior pico desde a última leitura
            const float peak = rig.play (0.05f, samplesPerTick / 48000.0);
            ov->feedInput (peak, tick);
            if (! shotRunning && t > 3.0)
                shotRunning = true, savePng (*editor, dir.getChildFile ("onboarding-2-medindo.png"), 1.0f);
        }
        check (! ov->isMeasuring() && ov->getResult().has_value() && ov->hasMeasured(), "após 5 s a medição termina com resultado");
        const float newGain = gain->convertFrom0to1 (gain->getValue());
        check (ov->getResult().has_value() && std::abs (newGain - ov->getResult()->gainDb) < 0.15f && std::abs (newGain - 14.0f) < 0.5f,
               "ganho de entrada do APVTS ajustado para "_u + juce::String (newGain, 1) + " dB (esperado ~+14 dB para um pico de -26 dBFS)"_u);
        rig.play (0.05f, 0.3);   // deixa a rampa de ganho assentar
        const float after = dbOf (rig.play (0.05f, 0.3));
        check (std::abs (after + 12.0f) < 0.3f, "medido no processor com o ganho novo: pico em "_u + juce::String (after, 2) + " dBFS (alvo -12)");
        check (ov->getResultText().contains ("Peak measured") && ov->getResultText().contains ("set to"), "resultado em inglês: '"_u + ov->getResultText() + "'");
        savePng (*editor, dir.getChildFile ("onboarding-2-resultado.png"), 1.0f);

        // sinal alto: baixa o ganho
        ov->startMeasuring();
        for (double t = 0.0; t < 5.5 && ov->isMeasuring(); t += tick)
            ov->feedInput (rig.play (0.05f, samplesPerTick / 48000.0), tick);   // ainda com +14 dB: pico atual ~ -12
        check (std::abs (gain->convertFrom0to1 (gain->getValue()) - newGain) < 0.2f, "medir de novo com o pico já em -12 dBFS: ganho quase não muda ("_u + juce::String (gain->convertFrom0to1 (gain->getValue()), 1) + " dB)");

        // sem sinal: não mexe no ganho e orienta
        const float before = gain->getValue();
        ov->startMeasuring();
        for (double t = 0.0; t < 5.5 && ov->isMeasuring(); t += tick)
            ov->feedInput (0.0f, tick);
        check (! ov->getResult().has_value() && std::abs (gain->getValue() - before) < 1e-6f && ov->getResultText().contains ("No signal"), "sem sinal: ganho intocado e mensagem '"_u + ov->getResultText() + "'");
        savePng (*editor, dir.getChildFile ("onboarding-2-sem-sinal.png"), 1.0f);

        // passo 3 e concluir
        findButton (*ov, "Continue")->onClick();
        check (ov->getStep() == 2 && findButton (*ov, "Finish") != nullptr, "passo 3 tem 'Finish'");
        savePng (*editor, dir.getChildFile ("onboarding-3.png"), 1.0f);
        check (! ui::Preferences::isOnboardingDone(), "antes de concluir, a preferência ainda não foi gravada");
        findButton (*ov, "Finish")->onClick();
        check (! editor->isOnboardingOpen() && ui::Preferences::isOnboardingDone(), "Finish fecha e grava 'onboardingDone'");
        editor.reset();

        auto second = makeEditor (rig.proc);
        check (! second->isOnboardingOpen(), "segunda abertura: sem o overlay");
        auto settingsMenu = second->buildSettingsMenu();
        for (juce::PopupMenu::MenuItemIterator it (settingsMenu); it.next();)
            if (it.getItem().text.startsWith ("Calibrate"))
                it.getItem().action();
        check (second->isOnboardingOpen() && overlayOf (*second)->getStep() == 0, "Settings > Calibrate the input reabre no passo 1");
        second->keyPressed (key (juce::KeyPress::escapeKey));
        overlayOf (*second)->keyPressed (key (juce::KeyPress::escapeKey));
        check (! second->isOnboardingOpen(), "Esc no overlay pula");
        second.reset();

        // pular no passo 1
        resetPrefs (false);
        auto third = makeEditor (rig.proc);
        check (third->isOnboardingOpen(), "preferência limpa: abre de novo");
        findButton (*overlayOf (*third), "Skip")->onClick();
        check (! third->isOnboardingOpen() && ui::Preferences::isOnboardingDone(), "Skip fecha e conta como feita");
        third.reset();

        // Tab fica dentro do overlay
        resetPrefs (false);
        auto fourth = makeEditor (rig.proc);
        fourth->setSize (1280, 800);
        auto* o4 = overlayOf (*fourth);
        const auto trav = fourth->createKeyboardFocusTraverser();
        auto* skipBtn = findButton (*o4, "Skip");
        auto* nextComp = trav->getNextComponent (skipBtn);
        check (nextComp != nullptr && (nextComp == o4 || o4->isParentOf (nextComp)), "Tab a partir de 'Skip' continua dentro do overlay: "_u + (nextComp ? nextComp->getName() : juce::String ("nenhum")));
        auto* last = findButton (*o4, "Continue");
        // no último, o JUCE volta ao primeiro do contêiner de foco (Component::moveKeyboardFocusToSibling)
        const auto inside = trav->getAllComponents (last->findKeyboardFocusContainer());
        check (trav->getNextComponent (last) == nullptr && last->findKeyboardFocusContainer() == o4 && ! inside.empty() && o4->isParentOf (inside.front()),
               "Tab no último botão volta para o primeiro do overlay, sem ir para o editor");
        fourth.reset();
        resetPrefs (true);
    }

    // ------------------------------------------------------------------------------------
    // TBX-306: biblioteca de capturas e IRs (índice em segundo plano, navegador no painel do amp e do gabinete)
    void writeIr (const juce::File& f, int samples)
    {
        f.getParentDirectory().createDirectory();
        f.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), 48000.0, 1, 24, {}, 0));
        juce::AudioBuffer<float> b (1, samples);
        b.clear();
        b.setSample (0, 0, 1.0f);
        if (w != nullptr)
            w->writeFromAudioSampleBuffer (b, 0, samples);
    }

    /** Espera a varredura terminar e o aviso chegar na thread da interface. */
    bool waitForScan (ui::LibraryIndex& index)
    {
        for (int i = 0; i < 100 && index.isScanning(); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (100);
        return ! index.isScanning();
    }

    /** Texto de cada botão visível cabe inteiro (o LookAndFeel corta com "…" o que não cabe; TBX-311). */
    void checkButtonsFit (juce::Component& root, const juce::String& where)
    {
        juce::StringArray cut;
        for (auto* b : findAll<juce::TextButton> (root))
            if (b->getWidth() > Theme::Size::iconButton && juce::GlyphArrangement::getStringWidthInt (Theme::font (Theme::Type::value), b->getButtonText()) > b->getWidth() - 2 * Theme::Space::m)
                cut.add (b->getButtonText() + " (" + juce::String (b->getWidth()) + " px)");
        check (cut.isEmpty(), where + ": texto dos botões cabe inteiro" + (cut.isEmpty() ? juce::String() : " — cortados: " + cut.joinIntoString (", ")));
    }

    // TBX-311: painel com muitos knobs (EQ) e o Delay na janela normal e na mínima: nada sai da área nem se sobrepõe
    // TBX-722: seletor de blocos no lugar do painel (Add Block e Change Model), com busca global
    void testBlockSelector (const juce::File& dir)
    {
        std::cout << "Seletor de blocos (TBX-722)\n";
        const auto settle = [] { settleUi(); };
        Rig rig;
        auto& proc = rig.proc;
        auto editor = makeEditor (proc);
        editor->setSize (1280, 800);
        editor->addToDesktop (0);   // o foco do teclado só existe numa janela
        editor->setVisible (true);
        settle();
        const bool hasPeer = editor->getPeer() != nullptr;

        // catálogo derivado dos tipos registrados (nada de lista própria)
        const auto catalog = ui::BlockSelector::catalog (proc);
        bool same = catalog.size() == blockTypes().size();
        for (size_t i = 0; same && i < catalog.size(); ++i)
            same = catalog[i].typeId == blockTypes()[i].id && catalog[i].name == juce::String::fromUTF8 (blockTypes()[i].displayName)
                   && catalog[i].category == ui::blockStyle (blockTypes()[i].id).category;
        check (same, "catálogo = blockTypes(), com nome e categoria do BlockStyle ("_u + juce::String ((int) catalog.size()) + " modelos)");

        // o + abre o seletor no lugar do painel; a cadeia não muda de tamanho
        auto* chainView = findAll<ui::ChainView> (*editor)[0];
        const auto chainBounds = chainView->getBounds();
        const auto panelBounds = findAll<ui::BlockPanel> (*editor)[0]->getBounds();
        juce::Button* plus = nullptr;
        for (auto* btn : findAll<juce::Button> (*chainView))
            if (btn->getTitle() == "Add Block") plus = btn;
        check (plus != nullptr, "botão + com o nome acessível 'Add Block'"_u);
        if (plus != nullptr) plus->triggerClick();
        settle();
        auto* sel = editor->getBlockSelector();
        check (sel != nullptr && sel->isVisible() && ! sel->isChangeMode() && sel->getBounds() == panelBounds.reduced (Theme::Space::l),
               "o + abre o seletor (Add Block) exatamente na caixa do painel"_u);
        check (chainView->getBounds() == chainBounds && findAll<ui::BlockPanel> (*editor).empty(), "a cadeia fica igual; o painel some enquanto o seletor está aberto"_u);
        if (sel == nullptr) return;
        check ((! hasPeer || sel->getSearchField().hasKeyboardFocus (true)) && sel->getSearchField().getTextToShowWhenEmpty() == "Search effects...",
               "a busca abre com o foco, com 'Search effects...'"_u);
        savePng (*editor, dir.getChildFile ("seletor-add-1280.png"), 1.0f);

        // categorias: navega sem fechar
        sel->selectCategory (Theme::Category::drive);
        check (sel->isVisible() && sel->getVisibleModels() == juce::StringArray { "greendrive", "bbdrive", "centauro", "odc", "rato", "yellowdist", "cruncher", "bigfuzz", "boost" }, "categoria Drive: Green Drive, BB Drive, Centauro, ODC, Rato, Yellow Distortion, Cruncher, Big Fuzz e Boost ("_u + sel->getVisibleModels().joinIntoString (",") + ")");
        savePng (*editor, dir.getChildFile ("seletor-drive-1280.png"), 1.0f);
        sel->selectCategory (Theme::Category::reverb);
        check (sel->getVisibleModels() == juce::StringArray { "room", "hall", "plate", "spring", "cloud" }, "categoria Reverb: os cinco reverbs"_u);

        // busca global
        sel->setQuery ("verb");
        check (sel->getVisibleModels() == juce::StringArray { "room", "hall", "plate", "spring", "cloud" } && sel->isShowingSearchResults(), "busca 'verb' acha os reverbs pelo nome da categoria"_u);
        sel->setQuery ("GREEN");
        check (sel->getVisibleModels() == juce::StringArray { "greendrive" }, "busca sem diferenciar maiúsculas ('GREEN')"_u);
        sel->setQuery ("zzz nada");
        check (sel->getVisibleModels().isEmpty() && sel->getEmptyText() == "No matching effects", "sem resultado: 'No matching effects'"_u);
        sel->setQuery ({});
        check (! sel->isShowingSearchResults() && sel->getSelectedCategory() == Theme::Category::reverb, "limpar a busca volta às categorias"_u);

        // limite de instâncias
        sel->selectCategory (Theme::Category::delay);
        check (sel->isModelEnabled ("delay") && sel->getUsageText ("delay") == "1 of 4 in use", "Delay: '1 of 4 in use' e habilitado"_u);
        for (int i = 0; i < 3; ++i)
            proc.addBlock ("delay");
        sel->refresh();
        check (! sel->isModelEnabled ("delay") && sel->getUsageText ("delay") == "4 of 4 in use", "4 delays: 'Delay' desabilitado ('4 of 4 in use')"_u);
        for (const auto* id : { "delay4", "delay3", "delay2" })
            proc.removeBlock (id);
        sel->refresh();
        check (sel->isModelEnabled ("delay"), "tirou os delays: volta a ficar habilitado"_u);

        // escolher adiciona no fim, fecha, seleciona e mostra os controles do bloco novo
        sel->selectCategory (Theme::Category::drive);
        sel->choose ("greendrive");
        settle();
        check (editor->getBlockSelector() == nullptr && proc.getChain()[proc.getChain().size() - 1] == "greendrive1" && editor->getSelectedBlock() == "greendrive1"
                   && ! findAll<ui::BlockPanel> (*editor).empty(), "escolher o Green Drive adiciona no fim, fecha e mostra os controles dele"_u);

        // a última categoria fica lembrada
        editor->openBlockSelector();
        settle();
        sel = editor->getBlockSelector();
        check (sel != nullptr && sel->getSelectedCategory() == Theme::Category::drive, "abrir de novo: a última categoria (Drive) já vem selecionada"_u);
        if (sel == nullptr) return;

        // as teclas não vazam para os atalhos do editor (trocar preset, excluir o bloco escondido, afinador, ligar/desligar)
        const auto chainBefore = proc.getChain();
        const auto selectedBefore = editor->getSelectedBlock();
        const float bypassBefore = proc.apvts.getRawParameterValue (selectedBefore + ".bypass")->load();
        for (auto k : { juce::KeyPress (juce::KeyPress::leftKey), juce::KeyPress (juce::KeyPress::rightKey), juce::KeyPress (juce::KeyPress::deleteKey),
                        juce::KeyPress (juce::KeyPress::backspaceKey), juce::KeyPress ('t'), juce::KeyPress (juce::KeyPress::spaceKey) })
            editor->keyPressed (k);
        settle();
        check (editor->getBlockSelector() != nullptr && proc.getChain() == chainBefore && editor->getSelectedBlock() == selectedBefore
                   && ! proc.getTuner().isActive() && proc.apvts.getRawParameterValue (selectedBefore + ".bypass")->load() == bypassBefore,
               "com o seletor aberto, setas, Delete, T e Espaço não mexem no preset, na cadeia, no afinador nem no bloco escondido"_u);

        // Enter com a busca vazia não adiciona nada
        sel->getSearchField().keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
        settle();
        check (editor->getBlockSelector() != nullptr && proc.getChain() == chainBefore, "Enter com a busca vazia não adiciona nada"_u);

        // setas andam nos cartões (com janela: o foco só existe nela)
        if (hasPeer)
        {
            sel->selectCategory (Theme::Category::reverb);
            if (auto* first = sel->getTile ("room"))
            {
                first->grabKeyboardFocus();
                first->keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
                check (sel->getTile ("hall") != nullptr && sel->getTile ("hall")->hasKeyboardFocus (false), "seta para a direita vai ao próximo cartão (Room -> Hall)"_u);
            }
        }

        // Escape pela busca fecha sem mudar nada
        sel->getSearchField().keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
        settle();
        check (editor->getBlockSelector() == nullptr && proc.getChain() == chainBefore && ! findAll<ui::BlockPanel> (*editor).empty(), "Escape fecha sem mudar nada"_u);

        // Change Model pelo nome do bloco no painel
        juce::Button* modelButton = nullptr;
        for (auto* btn : findAll<juce::Button> (*findAll<ui::BlockPanel> (*editor)[0]))
            if (btn->getTitle() == "Change Model") modelButton = btn;
        check (modelButton != nullptr, "o nome do bloco no painel é um botão 'Change Model'"_u);
        if (modelButton != nullptr)
        {
            if (hasPeer) modelButton->grabKeyboardFocus();
            modelButton->triggerClick();
        }
        settle();
        sel = editor->getBlockSelector();
        check (sel != nullptr && sel->isChangeMode() && sel->getSelectedCategory() == Theme::Category::drive && sel->isCurrent ("greendrive"),
               "Change Model abre com a categoria do bloco e o modelo atual marcado"_u);
        if (sel == nullptr) return;
        savePng (*editor, dir.getChildFile ("seletor-change-1280.png"), 1.0f);
        if (hasPeer)   // fechar sem escolher devolve o foco a quem abriu
        {
            sel->getSearchField().keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
            settle();
            juce::Button* again = nullptr;
            for (auto* btn : findAll<juce::Button> (*findAll<ui::BlockPanel> (*editor)[0]))
                if (btn->getTitle() == "Change Model") again = btn;
            check (again != nullptr && again->hasKeyboardFocus (false), "Escape devolve o foco ao nome do bloco (quem abriu)"_u);
            if (again != nullptr) again->triggerClick();
            settle();
            sel = editor->getBlockSelector();
            if (sel == nullptr) return;
        }
        const int index = proc.getChain().indexOf ("greendrive1");
        sel->choose ("bbdrive");
        settle();
        check (editor->getBlockSelector() == nullptr && proc.getChain()[index] == "bbdrive1" && ! proc.getChain().contains ("greendrive1")
                   && editor->getSelectedBlock() == "bbdrive1", "trocar para o BB Drive: mesma posição, fecha e seleciona o BB Drive"_u);

        // clicar num bloco da cadeia fecha; o ✕ fecha
        editor->openBlockSelector();
        settle();
        for (auto* card : findAll<ui::BlockCard> (*editor))
            if (card->getName() == "Delay" && card->onSelect) { card->onSelect(); break; }
        settle();
        check (editor->getBlockSelector() == nullptr && editor->getSelectedBlock() == "delay1", "clicar num bloco da cadeia fecha o seletor e seleciona o bloco"_u);
        editor->openBlockSelector();
        settle();
        if (auto* s2 = editor->getBlockSelector())
            s2->getCloseButton().triggerClick();
        settle();
        check (editor->getBlockSelector() == nullptr, "o botão de fechar fecha"_u);

        // 960x600 (cadeia compacta): dentro da janela, abaixo da cadeia
        editor->setSize (960, 600);
        editor->openBlockSelector();
        settle();
        sel = editor->getBlockSelector();
        check (sel != nullptr && editor->getLocalBounds().contains (sel->getBounds()) && sel->getY() >= chainView->getBottom() && sel->getHeight() >= 370,
               "960x600: o seletor cabe na janela, abaixo da cadeia compacta ("_u + (sel != nullptr ? juce::String (sel->getHeight()) : juce::String()) + " px)");
        savePng (*editor, dir.getChildFile ("seletor-add-960.png"), 1.0f);
        if (sel != nullptr) sel->getCloseButton().triggerClick();
        settle();
        editor->openBlockSelector ("delay1");
        settle();
        savePng (*editor, dir.getChildFile ("seletor-change-960.png"), 1.0f);
        if (auto* s3 = editor->getBlockSelector()) s3->getCloseButton().triggerClick();
        settle();
    }

    // TBX-702: medidor na barra de status, aviso no seletor, confirmação e recusa, com custos postos à mão
    // Contraste WCAG entre duas cores opacas
    double contrast (juce::Colour a, juce::Colour b)
    {
        const auto luminance = [] (juce::Colour c)
        {
            const auto lin = [] (float v) { return v <= 0.04045f ? v / 12.92 : std::pow ((v + 0.055) / 1.055, 2.4); };
            return 0.2126 * lin (c.getFloatRed()) + 0.7152 * lin (c.getFloatGreen()) + 0.0722 * lin (c.getFloatBlue());
        };
        const double la = luminance (a), lb = luminance (b);
        return (juce::jmax (la, lb) + 0.05) / (juce::jmin (la, lb) + 0.05);
    }

    // Medidor e painel de CPU (ADR-008, Revisão §2): textos, contadores, teclado e legibilidade na janela mínima
    void testCpuMeter (const juce::File& dir)
    {
        std::cout << "Medidor de CPU: barra, painel e janela minima (TBX-702)\n";
        const auto settle = [] { settleUi(); };

        // leitura: cores e marcador
        using namespace Theme::Colours;
        for (const auto& [name, text] : { std::pair { "normal", textSecondary }, { "fixo", textMuted }, { "aviso", accent }, { "risco", danger } })
            check (contrast (text, bgRaised) >= 4.5, juce::String ("contraste do texto ") + name + " na barra: " + juce::String (contrast (text, bgRaised), 1) + ":1 (mínimo 4,5)"_u);
        for (const auto& [name, text] : { std::pair { "normal", textSecondary }, { "aviso", accent }, { "risco", danger } })
            check (contrast (text, bgHover) >= 4.5 && contrast (text, bgPanel) >= 4.5, juce::String ("contraste do texto ") + name + " com o mouse em cima e no painel: " + juce::String (contrast (text, bgHover), 1) + ":1");
        check (contrast (textPrimary, bgSunken) >= 3.0 && contrast (textPrimary, bgRaised) >= 3.0, "marcador de pico contra o contorno e o fundo: "_u + juce::String (contrast (textPrimary, bgRaised), 1) + ":1 (mínimo 3)"_u);

        Rig rig;
        auto& proc = rig.proc;
        proc.prepareToPlay (48000.0, 32);
        auto editor = makeEditor (proc);
        editor->setSize (960, 600);
        editor->addToDesktop (0);
        editor->setVisible (true);
        settle();
        auto* bar = findAll<ui::StatusBar> (*editor)[0];
        auto& meter = bar->getCpuMeter();

        // o pior caso de largura: estimativa, calibração e contagem ao mesmo tempo, com mensagem
        const auto reading = [] (float average, float peak, float estimatedPeak, bool calibrating, int misses, bool device, bool plugin)
        {
            ui::CpuReading r;
            r.sampleRate = 48000.0;
            r.average = average;
            r.peak = peak;
            r.estimate = budget::check (0.0f, estimatedPeak);
            r.calibrating = calibrating;
            r.misses = misses;
            r.fromDevice = device;
            r.plugin = plugin;
            return r;
        };
        struct Case { const char* file; ui::CpuReading cpu; const char* message; bool isError; };
        const Case cases[] {
            { "medidor-folga", reading (0.12f, 0.16f, 0.18f, false, 0, true, false), "", false },
            { "medidor-calibrando", reading (0.18f, 0.18f, 0.30f, true, 0, true, false), "", false },
            { "medidor-aviso", reading (0.52f, 0.54f, 0.78f, false, 0, true, false), "Close to the CPU limit (estimated peak ~78%).", false },
            { "medidor-pior", reading (0.98f, 1.24f, 1.18f, true, 1234, false, true), "Dropouts are likely (estimated peak ~118%). Click the CPU meter for details.", true },
        };
        for (const auto& c : cases)
        {
            bar->update (32, 80, reading (0.0f, 0.0f, 0.0f, false, 0, c.cpu.fromDevice, false));   // zera a contagem anterior
            bar->showMessage (c.message, c.isError);
            bar->update (32, 80, c.cpu);
            const int textRight = meter.getX() + meter.getPreferredWidth();
            const int messageWidth = juce::GlyphArrangement::getStringWidthInt (Theme::font (Theme::Type::small), c.message) + (c.isError ? 20 : 0);
            check (meter.getRight() <= bar->getWidth() && textRight < bar->getMessageArea().getX() && messageWidth <= bar->getMessageArea().getWidth(),
                   juce::String (c.file) + " em 960 px: medidor inteiro ('" + meter.getText() + "') e " + juce::String (bar->getMessageArea().getWidth()) + " px para a mensagem, que ocupa " + juce::String (messageWidth));
            for (const float scale : { 0.75f, 1.0f, 1.5f, 2.0f })
                savePng (*bar, dir.getChildFile (juce::String (c.file) + "-960-" + juce::String (juce::roundToInt (scale * 100.0f)) + ".png"), scale);
        }
        bar->showMessage ({}, false);

        // painel: abre pelo teclado, cabe na janela mínima, diz tudo, e Escape devolve o foco
        auto& panel = editor->getCpuPanel();
        meter.grabKeyboardFocus();
        static_cast<juce::Component&> (meter).keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
        settle();
        check (panel.isVisible() && panel.hasKeyboardFocus (true), "Enter no medidor abre o painel, com o foco nele"_u);
        // pelo caminho real das teclas: Espaço abre sem mexer no bloco, Tab alcança o Reset e não sai do painel
        const auto press = [&] (int key, juce::ModifierKeys mods = {}) { editor->getPeer()->handleKeyPress (juce::KeyPress (key, mods, 0)); settle(); };
        panel.close();
        meter.grabKeyboardFocus();
        const auto* bypass = proc.apvts.getRawParameterValue (editor->getSelectedBlock() + ".bypass");
        const float bypassBefore = bypass->load();
        press (juce::KeyPress::spaceKey);
        check (panel.isVisible() && juce::approximatelyEqual (bypass->load(), bypassBefore), "Espaço no medidor abre o painel e não liga nem desliga o bloco"_u);
        press (juce::KeyPress::tabKey);
        check (panel.getResetButton().hasKeyboardFocus (false), "Tab alcança o Reset"_u);
        press (juce::KeyPress::tabKey);
        check (panel.hasKeyboardFocus (true), "Tab não sai do painel"_u);
        TimbrexProcessorTestAccess::addLateBlocks (proc, 3);
        panel.getResetButton().grabKeyboardFocus();
        press (juce::KeyPress::spaceKey);
        check (proc.getLateBlocks() == 0 && panel.isVisible(), "Espaço no Reset zera a contagem"_u);
        {
            const auto resetAt = panel.getResetButton().getBounds();
            panel.set (reading (0.52f, 0.68f, 0.78f, false, 0, false, false));
            const auto grown = panel.getResetButton().getBounds();
            panel.set (reading (0.12f, 0.16f, 0.18f, false, 0, false, false));
            check (grown != resetAt && panel.getResetButton().getBounds() == grown, "a sugestão que some não tira o Reset do lugar"_u);
        }

        // o contador do dispositivo: reabrir ou trocar não perde o total nem conta duas vezes
        ui::DeviceMisses device;
        check (device.read ("A", 5) == 5 && device.read ("A", 7) == 7 && device.read ("A", 2) == 9 && device.read ("B", 4) == 13 && device.read ("B", 4) == 13,
               "dropouts do dispositivo: soma ao reabrir e ao trocar"_u);
        device.reset();
        check (device.read ("B", 4) == 0 && device.read ("B", 6) == 2, "dropouts do dispositivo: depois do Reset, só os novos"_u);
        for (const auto& [file, cpu] : { std::pair { "painel-app", reading (0.52f, 0.68f, 0.78f, false, 3, true, false) },
                                         { "painel-sem-contador", reading (0.12f, 0.16f, 0.18f, true, 0, false, false) },
                                         { "painel-plugin", reading (0.81f, 0.97f, 1.18f, false, 1234, false, true) } })
        {
            panel.set (cpu);
            const auto text = panel.getDescription();
            check (editor->getLocalBounds().contains (panel.getBox()) && panel.getBox().contains (panel.getResetButton().getBounds()),
                   juce::String (file) + ": cabe em 960x600 (" + juce::String (panel.getBox().getWidth()) + "x" + juce::String (panel.getBox().getHeight()) + ")");
            check (text.contains ("It isn't your computer's total CPU use") && text.contains ("conservative") && text.contains ("doesn't guarantee") && text.contains ("Estimated peak: ~"),
                   juce::String (file) + ": explica o valor, a estimativa conservadora e que não é garantia"_u);
            check (cpu.plugin ? text.contains ("Late blocks, since reset: 1234") && text.contains ("not your host's dropouts") && text.contains ("Your host and other plugins")
                              : cpu.fromDevice ? text.contains ("Dropouts, since reset: 3") && text.contains ("reported by the audio device")
                                               : text.contains ("doesn't report dropouts") && text.contains ("Late blocks, since reset: 0") && text.contains ("calibrating"),
                   juce::String (file) + ": o contador diz o que conta"_u);
            savePng (*editor, dir.getChildFile (juce::String (file) + "-960.png"), 1.0f);
            savePng (*editor, dir.getChildFile (juce::String (file) + "-960-75.png"), 0.75f);
        }
        check (panel.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)) && ! panel.isVisible() && meter.hasKeyboardFocus (false), "Escape fecha e devolve o foco ao medidor"_u);

        // sugestão: no plugin, a mudança é no host; nunca promete
        budget::Check c = budget::check (0.0f, 0.9f);
        c.betterBuffer = 128;
        c.betterPeak = 0.58f;
        check (ui::budgetAdvice (c, 48000.0, false) == "A 128-sample buffer may help (estimated ~58%), with more latency."
                   && ui::budgetAdvice (c, 48000.0, true).contains ("in your host may help") && ui::budgetAdvice ({}, 96000.0, false).contains ("adds latency"),
               "sugestões: estimativa, host e o preço em latência"_u);

        // Reset zera só a contagem; ela passa dos 10 s da barra
        TimbrexProcessorTestAccess::addLateBlocks (proc, 7);
        settle();
        meter.triggerClick();
        settle();
        check (panel.getDescription().contains ("Late blocks, since reset: 7") && meter.getText().contains ("Late blocks 7"), "a contagem aparece na barra e no painel"_u);
        panel.getResetButton().triggerClick();
        settle();
        check (proc.getLateBlocks() == 0 && panel.getDescription().contains ("since reset: 0") && ! meter.getText().contains ("Late"), "Reset zera a contagem nos dois"_u);
        panel.close();
    }

    /** Clique de verdade, pela janela: passa por hit test, foco e mouse listeners, que triggerClick() e onSelect() pulam. */
    void realClick (juce::Component& window, juce::Component& target, juce::Point<int> at, int button = juce::ModifierKeys::leftButtonModifier)
    {
        auto* peer = window.getPeer();
        const auto pos = window.getLocalPoint (&target, at).toFloat();
        for (const auto mods : { juce::ModifierKeys(), juce::ModifierKeys (button), juce::ModifierKeys() })
            peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, pos, mods, juce::MouseInputSource::defaultPressure,
                                    juce::MouseInputSource::defaultOrientation, juce::Time::currentTimeMillis());
    }

    // TBX-503: os quatro botões de cena, com teclas, menu, confirmação e desfazer
    void testScenesUi (const juce::File& dir)
    {
        std::cout << "Cenas na barra superior (TBX-503)\n";
        const auto settle = [] { settleUi(); };
        Rig rig;
        auto& proc = rig.proc;
        proc.prepareToPlay (48000.0, 128);
        auto editor = makeEditor (proc);
        editor->setSize (960, 600);
        settle();
        auto& bar = *findAll<ui::TopBar> (*editor)[0];
        const auto buttons = findAll<ui::SceneButton> (bar);
        auto& banner = editor->getConfirmBanner();
        const auto value = [&] (const char* id) { return proc.apvts.getRawParameterValue (id)->load(); };
        const auto turn = [&] (const char* id, float real) { auto* p = proc.apvts.getParameter (id); p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 (real)); p->endChangeGesture(); settle(); };
        const auto press = [&] (char c) { editor->keyPressed (juce::KeyPress (c, {}, (juce::juce_wchar) c)); settle(); };
        const auto selected = [&] { for (int i = 0; i < 4; ++i) if (buttons[(size_t) i]->getToggleState()) return i; return -1; };
        const auto message = [&] { return findAll<ui::StatusBar> (*editor)[0]->getMessage(); };
        // os itens do menu: texto, "!" = desativado
        const auto items = [&] (int scene)
        {
            juce::StringArray out;
            auto menu = editor->buildSceneMenu (scene);
            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                out.add (it.getItem().isSeparator ? "-" : it.getItem().text + (it.getItem().isEnabled ? "" : "!"));
            return out.joinIntoString ("|");
        };
        const auto choose = [&] (int scene, const juce::String& text)
        {
            auto menu = editor->buildSceneMenu (scene);
            bool found = false;
            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                if (it.getItem().text == text && it.getItem().isEnabled)
                {
                    found = true;
                    it.getItem().action();
                }
            check (found, "  (menu: " + text + ")");
            settle();
        };

        check (buttons.size() == 4 && selected() == 0 && ! buttons[0]->followsA() && buttons[1]->followsA() && buttons[3]->followsA(), "quatro cenas, com a A selecionada e as outras seguindo a A");
        check (buttons[1]->getTitle() == "Scene B, same as A" && buttons[1]->getTooltip().contains ("(2)") && buttons[1]->getTooltip().contains ("Same as A until you edit it") && buttons[0]->getTitle() == "Scene A", "nome acessível e dica dizem a tecla e que a cena segue a A");
        {
            const auto readA = buttons[0]->createAccessibilityHandler(), readB = buttons[1]->createAccessibilityHandler();
            check (readA->getCurrentState().isChecked() && ! readB->getCurrentState().isChecked() && readB->getActions().contains (juce::AccessibilityActionType::showMenu), "leitor de tela: qual está escolhida, e a ação de menu");
        }
        for (auto* b : findAll<juce::TextButton> (bar))
            check (b->getButtonText() != "A" && b->getButtonText() != "B", "o A/B saiu");
        savePng (*editor, dir.getChildFile ("cenas-960.png"), 1.0f);

        buttons[1]->onClick();
        settle();
        check (selected() == 1 && proc.getScene() == 1 && message().contains ("Scene B") && ! bar.isModified(), "clique: vai para a B, sem acender o ponto ('" + message() + "')");
        turn ("delay1.mix", 0.4f);
        check (! buttons[1]->followsA() && buttons[1]->getTitle() == "Scene B" && bar.isModified(), "editar a B: a borda tracejada some e o ponto acende");
        press ('3');
        check (selected() == 2 && value ("delay1.mix") < 0.01f && buttons[2]->followsA(), "tecla 3: vai para a C, igual à A");
        press ('2');
        check (selected() == 1 && std::abs (value ("delay1.mix") - 0.4f) < 0.01f, "tecla 2: a B guardou o ajuste");
        {   // cartão e painel acompanham
            const auto shows = [&] (const char* text) { const auto cards = findAll<ui::BlockCard> (*editor); return std::any_of (cards.begin(), cards.end(), [&] (auto* c) { return (c->getTitle() + c->getDescription()).contains (text); }); };
            editor->selectBlock ("delay1");
            settle();
            const auto knob = [&] { for (auto* k : findAll<ui::Knob> (*editor)) if (k->getTitle() == "Mix") return k->getValue(); return -1.0; };
            const bool inB = shows ("40%") && std::abs (knob() - 0.4) < 0.01;
            press ('3');
            check (inB && ! shows ("40%") && knob() < 0.01, "o cartão e o knob do painel mostram o valor de cada cena");
            press ('2');
        }

        check (items (1) == "Copy B to A|Copy B to C|Copy B to D|Copy B to all scenes|-|Reset Scene", "menu da B editada: " + items (1));
        check (items (3) == "Copy D to B|Copy D to C|-|Reset Scene!", "menu da D, que segue a A: " + items (3));
        check (items (0) == "Copy A to B|Copy A to C|Copy A to D|Copy A to all scenes|-|Reset Scene!", "menu da A: " + items (0));

        press ('1');
        const auto before = proc.getPresetJson();
        choose (1, "Reset Scene");
        check (banner.isVisible() && banner.getText() == "Reset Scene B to match Scene A?" && proc.getPresetJson() == before, "Reset pergunta antes: " + banner.getText());
        savePng (*editor, dir.getChildFile ("cenas-reset-960.png"), 1.0f);
        banner.getCancelButton().onClick();
        settle();
        check (! banner.isVisible() && proc.getPresetJson() == before && ! proc.sceneFollowsA (1), "Cancel: nada muda");
        choose (1, "Reset Scene");
        banner.getYesButton().onClick();
        settle();
        check (selected() == 0 && buttons[1]->followsA() && message() == "Scene B reset to match Scene A" && ! bar.isModified(), "confirmado: a B volta a seguir a A, a A segue selecionada e o ponto apaga");
        editor->undoRequested();
        settle();
        check (selected() == 0 && ! buttons[1]->followsA() && message() == "Undone", "desfazer o reset devolve a B, sem trocar de cena");

        choose (0, "Copy A to C");
        check (! banner.isVisible() && ! buttons[2]->followsA() && message() == "Scene A copied to C", "copiar para uma cena que seguia a A não pergunta");
        choose (0, "Copy A to C");
        check (! banner.isVisible(), "nem quando os ajustes já são iguais");
        choose (0, "Copy A to all scenes");
        check (banner.isVisible() && banner.getText() == "Replace Scene B with a copy of Scene A?", "copiar por cima de uma editada pergunta, e diz qual: " + banner.getText());
        banner.getYesButton().onClick();
        settle();
        check (! proc.scenesDiffer (0, 1) && ! proc.sceneFollowsA (3) && message() == "Scene A copied to all scenes", "confirmado: copiada para todas");
        editor->undoRequested();
        settle();
        check (proc.scenesDiffer (0, 1) && proc.sceneFollowsA (3), "um desfazer só devolve as três");
        choose (1, "Copy B to A");
        banner.getYesButton().onClick();
        settle();
        check (std::abs (value ("delay1.mix") - 0.4f) < 0.01f && message().contains ("Also changed: D, same as A"), "copiar por cima da A diz quem mudou junto: '" + message() + "'");
        editor->undoRequested();

        press ('2');
        turn ("delay1.mix", 0.6f);
        press ('4');
        editor->undoRequested();
        settle();
        check (selected() == 1 && message() == "Undone in Scene B" && std::abs (value ("delay1.mix") - 0.4f) < 0.01f, "desfazer um ajuste vai para a cena dele e avisa: '" + message() + "'");

        choose (1, "Reset Scene");
        const bool asking = banner.isVisible();
        editor->requestLoadPreset (ui::PresetSession::factoryEntry (0));
        settle();
        check (asking && ! banner.isVisible(), "abrir um preset fecha a pergunta");

        // o navegador de presets está aberto; depois, o afinador
        const auto pressIn = [&] (char c) { return editor->keyPressed (juce::KeyPress (c, {}, (juce::juce_wchar) c)); };
        pressIn ('1');
        settle();
        const bool heldByBrowser = editor->isPresetBrowserOpen() && selected() == 1;
        editor->getPresetBrowser().close();
        editor->setTunerOpen (true);
        pressIn ('1');
        settle();
        const bool heldByTuner = selected() == 1;
        editor->setTunerOpen (false);
        press ('1');
        check (heldByBrowser && heldByTuner && selected() == 0, "1 a 4 não agem por baixo do navegador nem do afinador");

        {   // a pergunta envelhece se as cenas mudam
            press ('2');
            turn ("delay1.mix", 0.7f);
            choose (1, "Reset Scene");
            turn ("delay1.mix", 0.5f);
            const auto now = proc.getPresetJson();
            banner.getYesButton().onClick();
            settle();
            check (proc.getPresetJson() == now && message().contains ("changed in the meantime"), "as cenas mudaram com a pergunta aberta: não faz, e avisa ('"_u + message() + "')");
        }
        {   // textos do Copy
            press ('3'); turn ("delay1.mix", 0.3f);
            press ('4'); turn ("delay1.mix", 0.2f);
            choose (0, "Copy A to all scenes");
            check (banner.getText() == "Replace Scenes B, C and D with a copy of Scene A?", "plural: " + banner.getText());
            banner.getCancelButton().onClick();
            settle();
            press ('1');
            choose (0, "Copy A to B");
            banner.getYesButton().onClick();
            choose (3, "Reset Scene");
            banner.getYesButton().onClick();
            choose (1, "Copy B to A");
            check (! banner.isVisible() && message() == "Scene B copied to A", "copiar uma cena igual por cima da A não diz que outras mudaram: '"_u + message() + "'");
        }
        {   // o campo de valor aberto num knob é da cena de antes
            press ('2'); turn ("delay1.mix", 0.4f);
            press ('1');
            for (auto* k : findAll<ui::Knob> (*editor))
                if (k->getTitle() == "Mix")
                {
                    editor->addToDesktop (0);
                    editor->setVisible (true);
                    juce::Process::makeForegroundProcess();
                    settle();
                    juce::TextEditor* field = nullptr;   // escondido até o clique direito
                    for (auto* child : k->getChildren())
                        if (auto* editorField = dynamic_cast<juce::TextEditor*> (child))
                            field = editorField;
                    k->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), {}, juce::ModifierKeys::rightButtonModifier, 0, 0, 0, 0, 0, k, k, {}, {}, {}, 1, false));
                    const bool open = field->isVisible();
                    buttons[1]->onClick();
                    settle();
                    check (open && ! field->isVisible() && std::abs (value ("delay1.mix") - 0.4f) < 0.01f, "trocar de cena fecha o campo de valor aberto num knob");
                    editor->removeFromDesktop();
                }
        }
        {   // com o foco pelo Tab, Espaço é do botão
            const bool delayOn = value ("delay1.bypass") < 0.5f;
            check (buttons[3]->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)), "Espaço num botão de cena em foco é dele");
            settle();
            check (selected() == 3 && delayOn == (value ("delay1.bypass") < 0.5f), "  e troca de cena sem mexer no bloco");
        }

        {   // cliques de verdade, numa janela
            Rig live;
            auto window = makeEditor (live.proc);
            window->setSize (1280, 800);
            window->setAlwaysOnTop (true);   // o clique só chega à janela que está na frente, e com o app em primeiro plano
            window->addToDesktop (0);
            window->setTopLeftPosition (-400, 220);   // os botões longe do canto em que o sistema põe as notificações: o que estiver por cima leva o clique
            window->setVisible (true);
            juce::Process::makeForegroundProcess();
            settle();
            const auto scenes = findAll<ui::SceneButton> (*window);
            const auto centre = scenes[1]->getLocalBounds().getCentre();
            window->grabKeyboardFocus();
            realClick (*window, *scenes[1], centre);
            settle();
            check (live.proc.getScene() == 1 && ! scenes[1]->hasKeyboardFocus (true), "clique do mouse: troca de cena sem levar o foco do teclado (botão em "_u + scenes[1]->getScreenBounds().toString()
                       + ", tela " + juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->totalArea.toString() + (juce::Process::isForegroundProcess() ? ")" : ", app em segundo plano)"));
            int asked = -1;   // o menu em si some se o app não estiver na frente
            findAll<ui::TopBar> (*window)[0]->onSceneMenu = [&] (int scene) { asked = scene; };
            realClick (*window, *scenes[2], centre, juce::ModifierKeys::rightButtonModifier);
            settle();
            check (live.proc.getScene() == 1 && asked == 2, "clique direito: pede o menu da cena sem trocar para ela");
        }

        {   // fechar e reabrir a janela do plugin
            Rig again;
            auto first = makeEditor (again.proc);
            first->selectScene (3);
            again.proc.setBlockEnabled ("delay1", false);
            first.reset();
            auto second = makeEditor (again.proc);
            settle();
            const auto scenes = findAll<ui::SceneButton> (*second);
            check (scenes[3]->getToggleState() && ! scenes[3]->followsA() && scenes[1]->followsA(), "janela fechada e reaberta: a mesma cena, com os ajustes dela");
        }

        bool opened = false;
        buttons[2]->onMenu = [&] { opened = true; };
        check (buttons[2]->keyPressed (juce::KeyPress (juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0)) && opened, "Shift+F10 abre o menu");

        for (const int width : { 960, 1280 })   // nada se sobrepõe na barra
        {
            editor->setSize (width, 600);
            settle();
            bool clear = true;
            std::vector<juce::Component*> row;
            for (auto* c : bar.getChildren())
                row.push_back (c);
            for (auto* a : row)
                for (auto* b : row)
                    if (a != b && a->isVisible() && b->isVisible() && (a->getBounds().intersects (b->getBounds()) || a->getWidth() < 24))
                        clear = false;
            check (clear && buttons[3]->getRight() < bar.getWidth(), juce::String (width) + " px: os botões da barra não se sobrepõem");
        }
        editor->setSize (1280, 800);
        settle();
        savePng (*editor, dir.getChildFile ("cenas-1280.png"), 1.0f);
    }

    // TBX-708: montar, editar, salvar e reabrir os dois caminhos pela interface
    void testPathsUi (const juce::File& dir)
    {
        std::cout << "Caminhos paralelos na interface (TBX-708)\n";
        resetPrefs (true);
        Rig rig;
        auto& proc = rig.proc;
        proc.prepareToPlay (48000.0, 128);
        proc.loadPresetJson (R"({ "format": "timbrex", "version": 4, "chain": [ { "id": "gate1", "type": "gate" }, { "id": "amp1", "type": "amp" }, { "id": "cab1", "type": "cab" }, { "id": "hall1", "type": "hall", "params": { "mix": 0.3 } } ] })");
        auto editor = makeEditor (proc);
        editor->setSize (1280, 800);
        const auto settle = [] { settleUi(); settleUi(); };
        settle();
        auto& view = *findAll<ui::ChainView> (*editor)[0];
        auto& banner = editor->getConfirmBanner();
        const auto message = [&] { return findAll<ui::StatusBar> (*editor)[0]->getMessage(); };
        const auto shape = [&] { const auto m = proc.getModel(); return m.segment (0).joinIntoString (",") + "|" + m.segment (1).joinIntoString (",") + "|" + m.segment (2).joinIntoString (",") + "|" + m.segment (3).joinIntoString (","); };
        const auto items = [] (juce::PopupMenu menu) { juce::StringArray out; for (juce::PopupMenu::MenuItemIterator it (menu); it.next();) if (! it.getItem().isSeparator) out.add (it.getItem().text + (it.getItem().isEnabled ? "" : "!")); return out.joinIntoString ("|"); };
        const auto choose = [&] (juce::PopupMenu menu, const juce::String& text)
        {
            bool found = false;
            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                if (it.getItem().text == text && it.getItem().isEnabled) { found = true; it.getItem().action(); }
            check (found, "  (menu: " + text + ")");
            settle();
        };
        const auto addTo = [&] (const juce::String& button, const juce::String& type)
        {
            for (auto* b : findAll<juce::Button> (view))
                if (b->getTitle() == button) { b->onClick(); break; }
            settle();
            check (editor->getBlockSelector() != nullptr, "  (" + button + " abre o seletor)");
            editor->chooseModel ({}, type);
            settle();
        };
        const auto point = [&] (const juce::String& title) -> ui::PathPoint* { for (auto* q : findAll<ui::PathPoint> (*editor)) if (q->getTitle() == title) return q; return nullptr; };
        const auto turn = [&] (const char* id, float real) { auto* q = proc.apvts.getParameter (id); q->beginChangeGesture(); q->setValueNotifyingHost (q->convertTo0to1 (real)); q->endChangeGesture(); settle(); };
        const auto inside = [&] (const char* where)   // nada se sobrepõe na faixa, e tudo cabe na altura
        {
            juce::StringArray bad;
            std::vector<std::pair<juce::String, juce::Rectangle<int>>> all;
            for (auto* c : findAll<ui::BlockCard> (view)) all.push_back ({ c->getTitle(), view.getLocalArea (c, c->getLocalBounds().reduced (ui::BlockCard::padding)) });
            for (auto* q : findAll<ui::PathPoint> (view)) all.push_back ({ q->getTitle(), view.getLocalArea (q, q->getLocalBounds().reduced (3)) });
            for (auto* b : findAll<juce::Button> (view)) if (b->getTitle().startsWith ("Add")) all.push_back ({ b->getTitle(), view.getLocalArea (b, b->getLocalBounds()) });
            for (size_t i = 0; i < all.size(); ++i)
            {
                if (all[i].second.getY() < 0 || all[i].second.getBottom() > view.getHeight()) bad.add (all[i].first + " fora");
                for (size_t k = i + 1; k < all.size(); ++k) if (all[i].second.intersects (all[k].second)) bad.add (all[i].first + " x " + all[k].first);
            }
            check (bad.isEmpty(), juce::String::fromUTF8 (where) + ": nada se sobrepõe nem sai da faixa "_u + bad.joinIntoString (", "));
        };

        check (items (view.buildBlockMenu ("amp1")) == "Add Parallel Path|Split to L and R|Run in Parallel with Gate|Delete", "menu do cartão numa cadeia simples: "_u + items (view.buildBlockMenu ("amp1")));
        check (findAll<ui::PathPoint> (*editor).empty(), "cadeia simples: sem Split nem Mix"_u);

        // o caso de referência, só pela tela
        choose (view.buildBlockMenu ("amp1"), "Add Parallel Path");
        check (shape() == "gate1|amp1|amp2|cab1,hall1" && point ("Split") != nullptr && point ("Mix") != nullptr && message().contains ("copy of Amp"), "Add Parallel Path: "_u + shape() + " ('" + message() + "')");
        view.run (path::movePoint (proc.getLayout(), proc.apvts, 0, path::Point::mix, 1));   // o Mix passa pelo Cab: um em cada caminho
        settle();
        check (shape() == "gate1|amp1,cab1|amp2,cab2|hall1", "o Mix por cima do Cab dá um Cab a cada caminho: "_u + shape());
        addTo ("Add Block to Path A", "delay");
        addTo ("Add Block to Path B", "chorus");
        check (shape() == "gate1|amp1,cab1,delay1|amp2,cab2,chorus1|hall1" && editor->getSelectedBlock() == "chorus1", "o + de cada caminho: "_u + shape());
        point ("Mix")->onClick();
        settle();
        const auto knob = [&] (const juce::String& name) -> ui::Knob* { for (auto* k : findAll<ui::Knob> (*editor)) if (k->getTitle() == name) return k; return nullptr; };
        check (editor->getSelectedBlock() == path::mixId && knob ("Level A") != nullptr && knob ("Pan B") != nullptr && knob ("Delay A") != nullptr && knob ("Delay B") != nullptr && knob ("Delay A")->getTooltip().contains ("comb filtering") && knob ("Pan B")->isEnabled(), "o Mix abre o painel com Level, Pan e Delay"_u);
        turn ("mix1.pana", -1.0f);
        turn ("mix1.panb", 1.0f);
        turn ("mix1.delaya", 4.2f);
        check (point ("Mix")->getDescription().contains ("4.2 ms"), "o cartão do Mix mostra Delay A quando diferente de zero: "_u + point ("Mix")->getDescription());
        turn ("mix1.delaya", 40.0f); turn ("mix1.delayb", 40.0f); turn ("mix1.levelb", -12.5f); turn ("mix1.invertb", 1.0f);   // o texto mais longo
        savePng (*editor, dir.getChildFile ("caminhos-haas-1280.png"), 1.0f);
        turn ("mix1.delayb", 0.0f); turn ("mix1.levelb", 0.0f); turn ("mix1.invertb", 0.0f);
        turn ("mix1.delaya", 0.0f);
        check (point ("Mix")->getDescription().contains ("Path A 0.0 dB, L100. Path B 0.0 dB, R100. Stereo Out"), "o cartão do Mix diz os ajustes: "_u + point ("Mix")->getDescription());
        ui::BlockCard* ampCard = nullptr;
        for (auto* card : findAll<ui::BlockCard> (*editor))
            if (card->getTitle() == "Amp") ampCard = card;
        bool cardMenu = false;
        if (ampCard != nullptr)
            ampCard->onMenu = [&] { cardMenu = true; };
        const auto cardHandler = ampCard != nullptr ? ampCard->createAccessibilityHandler() : nullptr;
        const auto mixHandler = point ("Mix") != nullptr ? point ("Mix")->createAccessibilityHandler() : nullptr;
        check (ampCard != nullptr && ampCard->keyPressed (juce::KeyPress (juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0)) && cardMenu
                   && cardHandler != nullptr && cardHandler->getActions().contains (juce::AccessibilityActionType::showMenu)
                   && mixHandler != nullptr && mixHandler->getActions().contains (juce::AccessibilityActionType::showMenu),
               "cartão e Mix têm menu por Shift+F10 e pelo leitor de tela"_u);
        {   // o leitor de tela só anuncia o que funciona, e diz qual ponto está escolhido
            using Action = juce::AccessibilityActionType;
            const auto split = point ("Split")->createAccessibilityHandler();
            check (! split->getActions().contains (Action::press) && ! split->getActions().contains (Action::showMenu) && split->getRole() != juce::AccessibilityRole::button && split->getHelp().contains ("Alt+Left"),
                   "Split: sem as ações de apertar e de menu, que ele não tem, e com a dica das teclas"_u);
            check (mixHandler->getActions().contains (Action::press) && mixHandler->getRole() == juce::AccessibilityRole::button && mixHandler->getCurrentState().isSelected(), "Mix: aperta, e diz que está selecionado"_u);
        }
        inside ("1280x800");
        savePng (*editor, dir.getChildFile ("caminhos-1280.png"), 1.0f);
        {   // indicador
            const auto flow = [&] (const char* name) { for (auto* c : findAll<ui::BlockCard> (view)) if (c->getTitle() == name) return ui::signalFormat (c->getSignalBadge().getFlow(), " > "); return juce::String(); };
            check (flow ("Amp") == "Mono In > Mono Out" && flow ("Chorus") == "Mono In > Stereo Out" && flow ("Hall") == "Stereo In > Stereo Out", "indicador: cada caminho por si, e o Hall recebe estéreo ("_u + flow ("Amp") + ", " + flow ("Chorus") + ", " + flow ("Hall") + ")");
            turn ("mix1.pana", 0.0f); turn ("mix1.panb", 0.0f);
            proc.setBlockEnabled ("chorus1", false); settle();
            check (flow ("Hall") == "Mono In > Stereo Out", "caminhos mono no centro: o Hall recebe mono"_u);
            proc.undo(); proc.undo(); proc.undo(); settle();
            check (flow ("Hall") == "Stereo In > Stereo Out", "  e desfazer volta"_u);
        }
        editor->setSize (960, 600);
        settle();
        inside ("960x600");
        savePng (*editor, dir.getChildFile ("caminhos-960.png"), 1.0f);

        // salvar e reabrir pela interface
        auto& session = editor->getPresetSession();
        check (session.saveAs ("Two Rigs", {}).isEmpty(), "  (salvo)");
        const auto json = proc.getPresetJson();
        editor->newPresetRequested();
        settle();
        check (proc.getChain().isEmpty() && findAll<ui::PathPoint> (*editor).empty(), "New Preset: sem caminhos"_u);
        session.scan();
        for (const auto& e : session.getEntries()) if (e.name == "Two Rigs") editor->requestLoadPreset (e);
        settle();
        check (proc.getPresetJson() == json && point ("Mix") != nullptr && shape() == "gate1|amp1,cab1,delay1|amp2,cab2,chorus1|hall1", "reaberto pela interface: igual"_u);
        for (const auto& e : session.getEntries()) if (e.name == "Two Rigs") e.file.deleteFile();
        editor->setSize (1280, 800);
        settle();

        // perguntas
        editor->selectBlock (path::mixId);
        choose (view.buildMixMenu(), "Remove Mix (A to L, B to R)");
        check (point ("Mix") != nullptr && message().contains ("Remove the blocks after the Mix first"), "com o Hall depois, não tira o Mix e explica: "_u + message());
        const auto beforeAsk = shape();
        view.run (path::movePoint (proc.getLayout(), proc.apvts, 0, path::Point::mix, 1));
        settle();
        check (banner.isVisible() && banner.getText() == "Copy Hall to both paths?" && banner.getYesButton().getButtonText() == "Copy to Both Paths" && shape() == beforeAsk, "Mix por cima do Hall, com os caminhos abertos, pergunta: "_u + banner.getText() + " " + banner.getDetail());
        savePng (*editor, dir.getChildFile ("caminhos-pergunta.png"), 1.0f);
        banner.getCancelButton().onClick();
        settle();
        check (shape() == beforeAsk, "Cancel: nada muda"_u);

        // teclado
        const auto key = [&] (int code, int mods) { return juce::KeyPress (code, juce::ModifierKeys (mods), 0); };
        editor->selectBlock ("delay1");
        editor->keyPressed (key (juce::KeyPress::downKey, juce::ModifierKeys::altModifier));
        settle();
        check (shape() == "gate1|amp1,cab1|amp2,cab2,delay1,chorus1|hall1" && editor->getSelectedBlock() == "delay1", "Alt+baixo leva o bloco para o caminho B: "_u + shape());
        for (int i = 0; i < 2; ++i) editor->keyPressed (key (juce::KeyPress::rightKey, juce::ModifierKeys::altModifier));
        settle();
        check (shape() == "gate1|amp1,cab1|amp2,cab2,chorus1|delay1,hall1", "Alt+direita anda e atravessa o Mix: "_u + shape());
        point ("Mix")->keyPressed (key (juce::KeyPress::leftKey, juce::ModifierKeys::altModifier));
        settle();
        check (message().contains ("different blocks here"), "Alt+esquerda no Mix, com caminhos diferentes, explica: "_u + message());
        editor->undoRequested(); editor->undoRequested(); editor->undoRequested();
        settle();
        check (shape() == beforeAsk, "desfazer volta: "_u + shape());

        // sem Mix
        choose (view.buildBlockMenu ("hall1"), "Delete");
        choose (view.buildMixMenu(), "Remove Mix (A to L, B to R)");
        check (point ("Mix") == nullptr && point ("Path A, left output") != nullptr && ! banner.isVisible(), "sem blocos depois e com os Pans nos extremos: tira o Mix sem perguntar"_u);
        point ("Path B, right output")->onClick();
        settle();
        check (editor->getSelectedBlock() == path::mixId && knob ("Level B")->isEnabled() && knob ("Delay A")->isEnabled() && knob ("Delay B")->isEnabled() && ! knob ("Pan A")->isEnabled() && knob ("Pan A")->getTooltip().contains ("not even from host automation"), "sem Mix o painel mantém Level e Delay, desativa Pan e explica o motivo"_u);
        check (point ("Path B, right output")->getDescription().contains ("Stereo path, summed to mono"), "a saída avisa que o caminho estéreo vira mono"_u);
        turn ("mix1.delayb", 7.5f);
        check (point ("Path B, right output")->getDescription().contains ("7.5 ms"), "sem Mix a saída B mostra Delay B ativo"_u);
        turn ("mix1.delayb", 40.0f); turn ("mix1.levelb", -12.5f); turn ("mix1.invertb", 1.0f);
        savePng (*editor, dir.getChildFile ("caminhos-haas-sem-mix-1280.png"), 1.0f);
        turn ("mix1.delayb", 0.0f); turn ("mix1.levelb", 0.0f); turn ("mix1.invertb", 0.0f);
        inside ("sem Mix, 1280x800");
        savePng (*editor, dir.getChildFile ("caminhos-sem-mix-1280.png"), 1.0f);
        editor->setSize (960, 600);
        settle();
        inside ("sem Mix, 960x600");
        savePng (*editor, dir.getChildFile ("caminhos-sem-mix-960.png"), 1.0f);
        editor->setSize (1280, 800);
        settle();
        for (auto* b : findAll<juce::TextButton> (view)) if (b->getButtonText() == "Add Mix") b->onClick();
        settle();
        check (point ("Mix") != nullptr && editor->getSelectedBlock() == path::mixId && knob ("Pan A")->isEnabled() && std::abs (knob ("Pan A")->getValue() + 1.0) < 0.01, "Add Mix: volta com A em L, e o painel mostra o Pan"_u);

        // caminho vazio, e um caminho a menos
        for (const char* id : { "amp2", "cab2", "chorus1" }) proc.removeBlock (id);
        settle();
        inside ("caminho B vazio");
        savePng (*editor, dir.getChildFile ("caminhos-dry.png"), 1.0f);
        choose (view.buildMixMenu(), "Remove Path B");
        check (banner.isVisible() && banner.getText().contains ("Mix settings"), "Remove Path B com ajustes do Mix pede confirmação"_u);
        banner.getYesButton().onClick();
        settle();
        check (shape() == "gate1,amp1,cab1,delay1|||" && findAll<ui::PathPoint> (*editor).empty() && editor->getSelectedBlock() != path::mixId, "Remove Path B volta à fila: "_u + shape());
        bool tabOrderReset = true;
        for (auto* card : findAll<ui::BlockCard> (*editor))
            tabOrderReset = tabOrderReset && card->getExplicitFocusOrder() == 0;
        for (auto* b : findAll<juce::Button> (view))
            if (b->getTitle().startsWith ("Add")) tabOrderReset = tabOrderReset && b->getExplicitFocusOrder() == 0;
        check (tabOrderReset, "ao voltar à fila, os cartões voltam à ordem natural de Tab"_u);

        {   // arrastar de verdade, com o mouse
            Rig live;
            live.proc.loadPresetJson (json);
            auto window = makeEditor (live.proc);
            window->setSize (1280, 800);
            window->setAlwaysOnTop (true);
            window->addToDesktop (0);
            window->setTopLeftPosition (-100, 220);
            window->setVisible (true);
            juce::Process::makeForegroundProcess();
            settle();
            const auto drag = [&] (juce::Component& from, juce::Point<int> to)
            {
                auto* peer = window->getPeer();
                const auto a = window->getLocalPoint (&from, from.getLocalBounds().getCentre()).toFloat() - juce::Point<float> (30.0f, 0.0f) * (from.getWidth() > 100 ? 1.0f : 0.0f), b = to.toFloat();
                const auto send = [&] (juce::Point<float> at, int mods) { peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, at, juce::ModifierKeys (mods), juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, juce::Time::currentTimeMillis()); };
                send (a, 0);
                send (a, juce::ModifierKeys::leftButtonModifier);
                for (int i = 1; i <= 8; ++i) send (a + (b - a) * ((float) i / 8.0f), juce::ModifierKeys::leftButtonModifier);
                send (b, 0);
                settle();
            };
            const auto centre = [&] (const juce::String& name) { for (auto* c : findAll<ui::BlockCard> (*window)) if (c->getTitle() == name) return window->getLocalPoint (c, c->getLocalBounds().getCentre()); return juce::Point<int>(); };
            const auto liveShape = [&] { const auto m = live.proc.getModel(); return m.segment (0).joinIntoString (",") + "|" + m.segment (1).joinIntoString (",") + "|" + m.segment (2).joinIntoString (",") + "|" + m.segment (3).joinIntoString (","); };
            drag (*cardNamed (*window, "Delay"), centre ("Chorus") + juce::Point<int> (-90, 0));
            check (liveShape() == "gate1|amp1,cab1|amp2,cab2,delay1,chorus1|hall1", "arrastar um cartão para o outro caminho: "_u + liveShape());
            live.proc.undo(); settle();
            ui::PathPoint* split = nullptr;
            for (auto* q : findAll<ui::PathPoint> (*window)) if (q->getTitle() == "Split") split = q;
            drag (*split, centre ("Gate") + juce::Point<int> (-40, 0));
            check (window->getConfirmBanner().isVisible() || liveShape().startsWith ("|gate1,"), "arrastar o Split por cima do Gate: "_u + liveShape() + " " + window->getConfirmBanner().getText());
        }
    }

    // TBX-506: o tempo na barra, o painel, a tecla B e o Sync nos painéis (ADR-012)
    void testTempoUi (const juce::File& dir)
    {
        std::cout << "Tempo global (TBX-506)\n";
        resetPrefs (true);
        ui::Preferences::set ("tempoMode", "preset");
        const auto settle = [] { settleUi(); };
        const juce::KeyPress keyB ('b', {}, 'b'), escape (juce::KeyPress::escapeKey);
        const auto withType = [] (juce::AudioProcessor::WrapperType type) { juce::AudioProcessor::setTypeOfNextNewPlugin (type); };
        const auto message = [] (TimbrexEditor& e) { return findAll<ui::StatusBar> (e)[0]->getMessage(); };
        {
            withType (juce::AudioProcessor::wrapperType_Standalone);
            Rig rig;
            withType (juce::AudioProcessor::wrapperType_Undefined);
            auto& proc = rig.proc;
            auto editor = makeEditor (proc);
            auto& session = editor->getPresetSession();
            auto& bar = *findAll<ui::TopBar> (*editor)[0];
            auto& box = bar.getTempo();
            auto& panel = editor->getTempoPanel();

            for (const auto size : { juce::Point<int> (1280, 800), juce::Point<int> (1100, 700), juce::Point<int> (960, 600) })
            {
                editor->setSize (size.x, size.y);
                settle();
                bool apart = true;
                for (auto* a : bar.getChildren())
                    for (auto* b : bar.getChildren())
                        apart = apart && bar.getLocalBounds().contains (a->getBounds()) && (a == b || ! a->getBounds().intersects (b->getBounds()));
                check (apart && bar.getPresetBox().getWidth() >= 200 && ! bar.getPresetBox().intersects (box.getBounds()), "barra a "_u + juce::String (size.x) + " px: nada se sobrepõe, e o preset tem " + juce::String (bar.getPresetBox().getWidth()) + " px");
                savePng (*editor, dir.getChildFile ("tempo-barra-" + juce::String (size.x) + ".png"), size.x == 1100 ? 1.0f : 2.0f);
            }

            check (session.load (ui::PresetSession::factoryEntry (0)).ok, "(preset de fábrica)"_u);
            settle();
            check (box.getView().bpm == "120" && box.getView().source == "Preset" && ! box.getView().locked && box.getValueButton().getTitle() == "Tempo 120 BPM, Preset", "abre em 120 BPM, modo Preset, com a origem no nome acessível"_u);

            editor->openTempoPanel();
            settle();
            savePng (*editor, dir.getChildFile ("tempo-painel-960.png"), 1.0f);
            check (panel.isVisible() && editor->getLocalBounds().contains (panel.getBox()) && ! panel.getFollowButton().isVisible() && panel.getField().getText() == "120", "painel no app: cabe a 960x600, sem Follow host tempo"_u);
            const auto type = [&] (const char* text) { panel.getField().setText (text, false); panel.getField().onReturnKey(); settle(); };
            type ("300");
            check (panel.isVisible() && panel.getField().getText() == "120" && proc.getTempo().bpm == 120.0 && message (*editor) == "Enter 40 to 240 BPM", "300: não vale, o campo volta e a barra de status diz a faixa"_u);
            type ("");
            check (proc.getTempo().bpm == 120.0 && panel.getField().getText() == "120", "vazio: não muda nada"_u);
            type ("9.6.1");
            check (proc.getTempo().bpm == 120.0, "dois pontos decimais: não vale"_u);
            type ("96,5");
            check (! panel.isVisible() && proc.getTempo().bpm == 96.5 && box.getView().bpm == "96.5" && session.isModified(), "96,5 com vírgula: vale, fecha e marca o preset"_u);
            editor->undoRequested();
            settle();
            check (proc.getTempo().bpm == 120.0 && ! session.isModified(), "desfazer volta a 120"_u);
            editor->openTempoPanel();
            panel.getField().setText ("77", false);
            panel.getField().onEscapeKey();
            check (! panel.isVisible() && proc.getTempo().bpm == 120.0, "Escape cancela o que se digitou"_u);

            // Tap: o botão no momento em que desce, e a tecla B
            const auto wait = [] (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); };
            check (box.getTapButton().getTriggeredOnMouseDown() && panel.getTapButton().getTriggeredOnMouseDown(), "o Tap conta quando o botão desce"_u);
            for (int i = 0; i < 4; ++i) { editor->keyPressed (keyB); wait (400); }
            check (std::abs (proc.getTempo().bpm - 150.0) < 15.0, "tecla B a cada 400 ms: perto de 150 BPM ("_u + juce::String (proc.getTempo().bpm) + ")");
            const double tapped = proc.getTempo().bpm;
            wait (2100);
            editor->keyPressed (juce::KeyPress ('b', juce::ModifierKeys::altModifier, 'b'));
            editor->openPresetBrowser (false);
            for (int i = 0; i < 3; ++i) { editor->keyPressed (keyB); wait (300); }
            editor->getPresetBrowser().close();
            check (proc.getTempo().bpm == tapped, "B não age com Alt nem com o navegador de presets aberto"_u);
            wait (2100);
            editor->openTempoPanel();
            for (int i = 0; i < 4; ++i) { panel.keyPressed (keyB); wait (500); }
            check (std::abs (proc.getTempo().bpm - 120.0) < 10.0 && panel.isVisible() && panel.getField().getText() == box.getView().bpm, "com o painel aberto, B também toca, e o campo acompanha"_u);
            panel.keyPressed (escape);

            // digitando de verdade: o campo abre com o número selecionado, e uma letra não pode apagá-lo
            wait (2100);
            editor->openTempoPanel();
            const auto shown = panel.getField().getText();
            const double bpmBefore = proc.getTempo().bpm;
            panel.getField().selectAll();
            panel.getField().insertTextAtCaret ("x");
            check (panel.getField().getText() == shown, "uma letra no campo não apaga o BPM"_u);
            for (int i = 0; i < 4; ++i) { panel.getField().insertTextAtCaret ("b"); wait (300); }
            check (std::abs (proc.getTempo().bpm - 200.0) < 25.0 && proc.getTempo().bpm != bpmBefore && panel.getField().getText() == box.getView().bpm, "B com o foco no campo toca o tempo ("_u + juce::String (proc.getTempo().bpm) + ")");
            panel.getField().selectAll();
            panel.getField().insertTextAtCaret ("12");
            panel.getField().insertTextAtCaret ("b");
            check (panel.getField().getText() == "12", "no meio da digitação, B não muda o que se escreve"_u);
            panel.getField().onEscapeKey();

            // Global e Preset: trocar de modo não muda o BPM nem marca um preset sem BPM salvo
            session.load (ui::PresetSession::factoryEntry (1));
            settle();
            const double before = proc.getTempo().bpm;
            editor->openTempoPanel();
            panel.getGlobalButton().triggerClick();
            settle();
            check (proc.isTempoGlobal() && proc.getTempo().bpm == before && box.getView().source == "Global" && ! session.isModified(), "Global: o BPM fica, e o preset sem BPM salvo não é marcado"_u);
            panel.getPresetButton().triggerClick();
            settle();
            check (! proc.isTempoGlobal() && proc.getTempo().bpm == before && ! session.isModified(), "de volta a Preset: idem"_u);

            // "Use 96": volta ao BPM salvo no preset
            const auto file = dir.getChildFile ("tempo96.timbrex");
            proc.setTempo (96.0);
            proc.savePreset (file);
            check (proc.getPresetBpm() == 96.0, "salvar em Preset grava o BPM de agora, e ele passa a ser o do preset"_u);
            panel.getGlobalButton().triggerClick();
            settle();
            proc.setTempo (130.0);
            panel.getPresetButton().triggerClick();
            settle();
            check (panel.getNote() == "Saved in this preset: 96 BPM" && panel.getActionButton().isVisible() && panel.getActionButton().getButtonText() == "Use 96" && proc.getTempo().bpm == 130.0, "de Global para Preset: 130 continua, e o painel oferece 'Use 96'"_u);
            savePng (*editor, dir.getChildFile ("tempo-painel-salvo.png"), 1.0f);
            panel.getActionButton().onClick();
            settle();
            check (proc.getTempo().bpm == 96.0 && ! panel.getActionButton().isVisible(), "'Use 96' volta a 96 e some"_u);
            panel.keyPressed (escape);
            file.deleteFile();

            // Sync nos painéis: o controle substituído se apaga, e o painel diz o que o BPM dá
            proc.setTempo (120.0);
            const auto label = [&] { juce::String t; for (auto* l : findAll<juce::Label> (*editor)) if (l->getText().contains (" Hz") || l->getText().startsWith ("Echo")) t = l->getText(); return t; };
            const auto knobEnabled = [&] (const char* name) { for (auto* k : findAll<ui::Knob> (*editor)) if (k->getTitle() == name || k->getName() == name) return k->isEnabled(); return false; };
            const auto setTo = [&] (const juce::String& id, float value) { auto* q = proc.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (value)); };
            for (const auto& [kind, own, expected] : { std::tuple { "tremolo", "Rate", "120 BPM · 4.00 Hz" }, { "chorus", "Rate", "120 BPM · 0.50 Hz" }, { "phaser", "Rate", "120 BPM · 0.50 Hz" }, { "rotary", "", "120 BPM · 1.00 Hz" }, { "delay", "Time", "Echo: 500 ms" } })
            {
                proc.newPreset();
                const auto id = proc.addBlock (kind);
                settle();
                editor->selectBlock (id);
                if (juce::String (kind) == "delay") { setTo (id + ".time", 300.0f); setTo (id + ".division", 2.0f); }
                if (juce::String (kind) == "rotary") setTo (id + ".speed", 0.0f);
                proc.setTempo (120.0);
                waitFor ([&] { return juce::String (kind) != "delay" || label() == "Echo: 300 ms"; });
                const bool offOk = (juce::String (own).isEmpty() || knobEnabled (own)) && (juce::String (kind) == "delay" ? label() == "Echo: 300 ms" : label().isEmpty());
                setTo (id + ".sync", 1.0f);
                waitFor ([&] { return label() == juce::String::fromUTF8 (expected); });
                check (offOk && label() == juce::String::fromUTF8 (expected) && (juce::String (own).isEmpty() || ! knobEnabled (own)), juce::String (kind) + ": com Sync, '" + label() + "' e o controle próprio apagado");
                const auto card = [&] { for (auto* c : findAll<ui::BlockCard> (*editor)) if (c->getDescription().contains (", on")) return c->getDescription(); return juce::String(); };
                check (juce::String (kind) == "delay" ? card().startsWith ("1/4") : juce::String (kind) == "tremolo" || juce::String (kind) == "phaser" ? card().startsWith ("1/") : card().isNotEmpty(),
                       juce::String (kind) + ": o cartão mostra a figura, e não o knob apagado ("_u + card() + ")");
                bool inside = true;
                for (const int width : { 1280, 960 })
                {
                    editor->setSize (width, width == 960 ? 600 : 800);
                    settle();
                    auto* blockPanel = findAll<ui::BlockPanel> (*editor)[0];
                    juce::Array<juce::Rectangle<int>> used;
                    for (auto* c : blockPanel->getChildren())
                        if (c->isVisible() && ! c->getBounds().isEmpty() && (dynamic_cast<juce::Button*> (c) != nullptr || dynamic_cast<juce::ComboBox*> (c) != nullptr || dynamic_cast<juce::Label*> (c) != nullptr))
                        {
                            for (const auto& u : used) inside = inside && ! u.intersects (c->getBounds());
                            inside = inside && blockPanel->getLocalBounds().contains (c->getBounds());
                            used.add (c->getBounds());
                        }
                    savePng (*editor, dir.getChildFile ("tempo-" + juce::String (kind) + "-" + juce::String (width) + ".png"), 1.0f);
                }
                check (inside, juce::String (kind) + ": nada cortado nem sobreposto a 1280 e a 960"_u);
            }
        }

        {   // no plugin: a DAW manda, para de informar, manda um valor inválido
            struct Host final : juce::AudioPlayHead
            {
                double bpm = 0.0;
                juce::Optional<PositionInfo> getPosition() const override { PositionInfo p; if (bpm != 0.0) p.setBpm (bpm); return p; }
            } host;
            withType (juce::AudioProcessor::wrapperType_VST3);
            Rig rig;
            withType (juce::AudioProcessor::wrapperType_Undefined);
            auto& proc = rig.proc;
            auto editor = makeEditor (proc);
            editor->setSize (1280, 800);
            auto& box = findAll<ui::TopBar> (*editor)[0]->getTempo();
            auto& panel = editor->getTempoPanel();
            const auto run = [&] { juce::AudioBuffer<float> b (2, 128); b.clear(); juce::MidiBuffer m; proc.setPlayHead (&host); proc.processBlock (b, m); proc.setPlayHead (nullptr); };
            const auto source = [&] { return box.getView().source; };

            run(); settle();
            check (source() == "Preset" && box.getTapButton().isEnabled(), "DAW que nunca informou: vale o do Timbrex, com o Tap"_u);
            host.bpm = 300.0;
            run();
            waitFor ([&] { return source() == "Host"; });
            check (box.getView().bpm == "300" && ! box.getTapButton().isEnabled() && box.getTapButton().getTooltip().contains ("DAW"), "300 BPM da DAW: segue, com o Tap apagado e o motivo na dica"_u);
            editor->keyPressed (keyB);
            check (message (*editor).startsWith ("Your DAW sets the tempo"), "B com a DAW no comando: diz por que não age"_u);
            editor->openTempoPanel();
            settle();
            check (panel.getFollowButton().isVisible() && ! panel.getField().isEnabled() && ! panel.getGlobalButton().isEnabled(), "painel no plugin: Follow host tempo, e o resto apagado"_u);
            savePng (*editor, dir.getChildFile ("tempo-painel-daw.png"), 1.0f);

            run();
            host.bpm = 0.0;
            run();
            check (proc.getTempo().source == TimbrexProcessor::Tempo::Source::host, "parou de informar agora: ainda 'Host', para não piscar"_u);
            waitFor ([&] { return source() == "Host (last)"; });
            check (source() == "Host (last)" && message (*editor) == "Your DAW stopped sending the tempo. Keeping 300 BPM." && panel.getNote() == message (*editor), "depois de 0,5 s: 'Host (last)', com o aviso na barra de status e no painel"_u);
            savePng (*editor, dir.getChildFile ("tempo-painel-daw-parou.png"), 1.0f);
            host.bpm = 1200.0;
            run();
            waitFor ([&] { return box.getView().refused.isNotEmpty(); });
            check (box.getView().refused == "1200" && box.getView().bpm == "300" && box.getValueButton().getTooltip().contains ("1200") && box.getValueButton().getTooltip().contains ("20 to 999"), "1200 BPM: não vale, fica 300, e a dica diz o valor e a faixa"_u);
            panel.getActionButton().onClick();
            settle();
            check (! proc.isFollowingHost() && proc.getTempo().bpm == 300.0 && source() == "Preset" && box.getTapButton().isEnabled(), "'Use Timbrex tempo': o BPM que soava fica, e o Tap volta"_u);
            panel.keyPressed (escape);
        }
        ui::Preferences::set ("tempoMode", "preset");
    }

    // TBX-736: consulta de versão nova
    void testUpdatesUi (const juce::File& dir)
    {
        std::cout << "Consulta de atualização (TBX-736)\n";
        using State = update::Result::State;
        update::useAddress ("http://127.0.0.1:1/latest");   // nada da galeria vai à internet
        resetPrefs (true);
        const auto settle = [] { settleUi(); };
        Rig rig;
        auto editor = makeEditor (rig.proc);
        editor->setSize (1280, 800);
        settle();
        auto& panel = editor->getUpdatePanel();
        auto& gear = findAll<ui::TopBar> (*editor)[0]->getSettingsButton();
        const auto menuItem = [&] (const juce::String& text) -> std::optional<juce::PopupMenu::Item>
        {
            auto menu = editor->buildSettingsMenu();
            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                if (it.getItem().text == text)
                    return it.getItem();
            return {};
        };

        const auto installed = menuItem ("Timbrex " + update::installed().toString());
        check (installed && ! installed->isEnabled, "menu Settings: mostra a versão instalada"_u);
        check (menuItem ("Check for updates...") && menuItem ("Check for updates automatically") && menuItem ("Check for updates automatically")->isTicked, "no app: consulta a pedido, e a automática ligada de fábrica"_u);
        {
            juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
            Rig plugin;
            juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
            auto window = makeEditor (plugin.proc);
            juce::StringArray items;
            auto menu = window->buildSettingsMenu();
            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                items.add (it.getItem().text);
            check (items.contains ("Check for updates...") && ! items.contains ("Check for updates automatically"), "no plugin: só a pedido"_u);
        }
        check (! gear.hasDot() && gear.getTitle() == "Settings", "sem versão nova: sem ponto"_u);

        menuItem ("Check for updates...")->action();
        check (panel.isVisible() && panel.getMessage() == "Checking for updates...", "abre o painel já consultando"_u);
        savePng (*editor, dir.getChildFile ("atualizacao-consultando.png"), 1.0f);
        for (int i = 0; i < 100 && panel.getMessage().startsWith ("Checking"); ++i)
            settle();
        check (panel.getMessage() == "Couldn't check for updates. Check your internet connection." && ! gear.hasDot(), "sem internet: diz o que conferir e deixa tentar de novo"_u);
        savePng (*editor, dir.getChildFile ("atualizacao-sem-internet.png"), 1.0f);

        juce::String opened;
        panel.onOpenPage = [&] (const juce::String& page) { opened = page; };
        panel.getPageButton().onClick();
        check (opened == update::releasesPage, "View on GitHub sem versão nova: a página das releases"_u);

        for (const auto state : { State::upToDate, State::noRelease, State::limited, State::failed })
        {
            panel.showResult ({ state, update::installed(), {} });
            check (panel.getMessage() == update::Result { state, {}, {} }.message() && panel.getNotes().isEmpty() && panel.getDescription().contains (panel.getMessage()), "estado: '"_u + panel.getMessage() + "'");
        }
        panel.showResult ({ State::upToDate, update::installed(), {} });
        savePng (*editor, dir.getChildFile ("atualizacao-em-dia.png"), 1.0f);

        juce::String notes ("• Four scenes per preset (A, B, C and D), with instant switching.\n• Switching presets and scenes lets the previous delays and reverbs ring out."_u);
        for (int i = 0; i < 20; ++i)
            notes << "\n" << juce::String::fromUTF8 ("•") << " Another change, number " << (i + 1);
        panel.showResult ({ State::available, { 9, 1, 0 }, notes });
        check (panel.getMessage() == "Version 9.1.0 is available" && panel.getNotes().contains ("Four scenes") && panel.getDescription().contains ("latest version 9.1.0"), "versão nova: número e notas, também para o leitor de tela"_u);
        panel.getPageButton().onClick();
        check (opened == juce::String (update::releasesPage) + "/tag/v9.1.0", "View on GitHub abre a página dela"_u);
        savePng (*editor, dir.getChildFile ("atualizacao-disponivel-1280.png"), 1.0f);
        editor->setSize (960, 600);
        settle();
        check (editor->getLocalBounds().contains (panel.getBox()), "cabe em 960x600"_u);
        savePng (*editor, dir.getChildFile ("atualizacao-disponivel-960.png"), 1.0f);
        const int scene = rig.proc.getScene();
        const bool kept = panel.keyPressed (juce::KeyPress ('2', {}, '2'));
        check (kept && panel.isVisible() && rig.proc.getScene() == scene, "as teclas do app não agem por baixo do painel"_u);
        panel.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
        check (! panel.isVisible(), "Escape fecha"_u);

        {   // do servidor até o ponto; e uma falha depois não apaga o que se sabia
            OneShotServer server ([] (auto& s) { OneShotServer::send (s, OneShotServer::http ("200 OK", R"({ "tag_name": "v9.2.0", "body": "- New" })")); });
            update::useAddress (server.address());
            editor->checkForUpdates();
            for (int i = 0; i < 100 && panel.getMessage().startsWith ("Checking"); ++i)
                settle();
            check (panel.getMessage() == "Version 9.2.0 is available" && panel.getNotes() == "• New"_u && gear.hasDot() && ui::Preferences::getUpdateFound() == "9.2.0", "consulta de verdade: painel, ponto e preferência"_u);
            update::useAddress ("http://127.0.0.1:1/latest");
            panel.getCheckButton().onClick();
            for (int i = 0; i < 100 && panel.getMessage().startsWith ("Checking"); ++i)
                settle();
            check (panel.getMessage().startsWith ("Couldn't") && gear.hasDot(), "falhar depois não apaga o ponto"_u);
            panel.close();
        }

        // o ponto no Settings: o que a última consulta achou, até instalar
        ui::Preferences::setUpdateFound ("9.1.0");
        {
            auto again = makeEditor (rig.proc);
            auto& button = findAll<ui::TopBar> (*again)[0]->getSettingsButton();
            check (button.hasDot() && button.getTitle() == "Settings, Version 9.1.0 is available" && button.getTooltip().startsWith ("Version 9.1.0 is available"), "versão nova: ponto no Settings, com nome e dica"_u);
            settle();
            savePng (*again, dir.getChildFile ("atualizacao-ponto.png"), 1.0f);
        }
        ui::Preferences::setUpdateFound (update::installed().toString());
        check (! findAll<ui::TopBar> (*makeEditor (rig.proc))[0]->getSettingsButton().hasDot(), "depois de instalada, o ponto some"_u);

        // a automática: só no app
        resetPrefs (true);
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Standalone);
        Rig app;
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_VST3);
        Rig dawPlugin;
        juce::AudioProcessor::setTypeOfNextNewPlugin (juce::AudioProcessor::wrapperType_Undefined);
        makeEditor (dawPlugin.proc)->checkForUpdatesIfDue();
        check (ui::Preferences::getLastUpdateCheck() == 0, "o plugin nunca consulta sozinho"_u);
        editor = makeEditor (app.proc);
        ui::Preferences::setUpdateChecks (false);
        editor->checkForUpdatesIfDue();
        check (ui::Preferences::getLastUpdateCheck() == 0, "desligada nas preferências: não consulta"_u);
        ui::Preferences::setUpdateChecks (true);
        editor->checkForUpdatesIfDue();
        const auto first = ui::Preferences::getLastUpdateCheck();
        juce::Thread::sleep (5);
        for (int i = 0; i < 20; ++i)
            settle();
        editor->checkForUpdatesIfDue();
        check (first > 0 && ui::Preferences::getLastUpdateCheck() == first && ! editor->getUpdatePanel().isVisible() && findAll<ui::StatusBar> (*editor)[0]->getMessage().indexOf ("update") < 0,
               "automática: uma por dia, mesmo depois de falhar, e em silêncio"_u);
        editor.reset();   // antes do processador dela, que foi criado depois
        update::useAddress ({});
        resetPrefs (true);
    }

    void testBudgetUi (const juce::File& dir)
    {
        std::cout << "Orcamento de CPU na interface (TBX-702)\n";
        using Access = TimbrexProcessorTestAccess;
        const auto settle = [] { settleUi(); };
        Rig rig;
        auto& proc = rig.proc;
        proc.prepareToPlay (48000.0, 128);
        for (const auto& id : proc.getChain())
            proc.removeBlock (id);
        proc.addBlock ("greendrive");
        proc.addBlock ("delay");
        const auto setExcess = [&] (float excess) { Access::setLoad (proc, "greendrive1", 0.0288f, excess); };
        setExcess (0.0f);

        auto editor = makeEditor (proc);
        editor->setSize (1280, 800);
        editor->addToDesktop (0);
        editor->setVisible (true);
        settle();
        auto* bar = findAll<ui::StatusBar> (*editor)[0];
        auto& meter = bar->getCpuMeter();
        check (bar->getDescription().contains ("CPU average 0%") && bar->getDescription().contains ("peak 0%") && bar->getDescription().contains ("estimated peak ~"),
               "status: média, pico e estimativa para o leitor de tela ('"_u + bar->getDescription() + "')");
        check (meter.getText() == "CPU 0%"_u + " · Calibrating…"_u, "com folga e um bloco sem medida: só a média e a calibração ('"_u + meter.getText() + "')");
        Access::setLoad (proc, "delay1", 0.003f, 0.0f);
        waitFor ([&] { return meter.getText() == "CPU 0%"; });
        check (meter.getText() == "CPU 0%", "tudo medido e com folga: só a média ('"_u + meter.getText() + "')");
        savePng (*bar, dir.getChildFile ("status-folga.png"), 2.0f);

        setExcess (0.75f);
        settle();
        check (meter.getText().contains ("Est. peak ~7") && bar->getMessage().contains ("Close to the CPU limit") && bar->getMessage().contains ("~7"), "a cadeia passou de 70 %: avisa ('"_u + bar->getMessage() + "')");
        savePng (*bar, dir.getChildFile ("status-perto-do-limite.png"), 2.0f);

        // 85 a 100 %: pergunta antes, e o seletor continua aberto
        setExcess (0.82f);
        editor->openBlockSelector();
        auto* sel = editor->getBlockSelector();
        sel->selectCategory (Theme::Category::drive);
        check (sel->isModelEnabled ("yellowdist") && sel->getBudgetText ("yellowdist") == "May cause dropouts", "seletor: o Yellow aparece com 'May cause dropouts'"_u);
        savePng (*editor, dir.getChildFile ("seletor-orcamento-1280.png"), 1.0f);
        const auto before = proc.getChain();
        sel->choose ("yellowdist");
        settle();
        auto& banner = editor->getConfirmBanner();
        check (banner.isVisible() && proc.getChain() == before && editor->getBlockSelector() != nullptr, "pede confirmação sem mexer na cadeia ('"_u + banner.getText() + "')");
        savePng (*editor, dir.getChildFile ("orcamento-confirmar-1280.png"), 1.0f);
        editor->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
        check (! banner.isVisible() && editor->getBlockSelector() != nullptr && proc.getChain() == before, "Escape cancela só a pergunta"_u);
        // só com o teclado: a pergunta abre no Cancel, Tab vai ao "Add Anyway" e Enter confirma
        sel->choose ("yellowdist");
        settle();
        check (banner.getCancelButton().hasKeyboardFocus (false), "a pergunta abre com o foco no Cancel"_u);
        editor->getPeer()->handleKeyPress (juce::KeyPress (juce::KeyPress::tabKey));
        check (banner.getYesButton().hasKeyboardFocus (false), "Tab vai do Cancel ao 'Add Anyway'"_u);
        editor->getPeer()->handleKeyPress (juce::KeyPress (juce::KeyPress::returnKey));
        settle();
        check (proc.getChain().contains ("yellowdist1") && editor->getSelectedBlock() == "yellowdist1" && editor->getBlockSelector() == nullptr, "'Add Anyway' adiciona e fecha o seletor"_u);
        // o "sim" vale para essa carga: não repete a pergunta, até ela subir mais de 5 pontos; a medida que oscila não conta
        setExcess (0.70f);
        settle();
        setExcess (0.82f);
        settle();
        editor->chooseModel ({}, "boost");
        check (! banner.isVisible() && proc.getChain().contains ("boost1") && bar->getMessage().contains ("Dropouts are possible"),
               "pouco acima do aceito: faz sem perguntar, e avisa ('"_u + bar->getMessage() + "')");
        settle();
        editor->chooseModel ({}, "cruncher");
        check (banner.isVisible() && ! proc.getChain().contains ("cruncher1"), "as pequenas somadas passam de 5 pontos: pergunta de novo ('"_u + banner.getText() + "')");
        banner.getCancelButton().triggerClick();
        settle();
        proc.removeBlock ("yellowdist1");
        proc.removeBlock ("boost1");
        settle();
        editor->chooseModel ({}, "yellowdist");
        check (banner.isVisible() && ! proc.getChain().contains ("yellowdist1"), "tirar o bloco não deixa crédito: acrescentar de novo pergunta"_u);
        banner.getYesButton().triggerClick();   // aceita ~92 %
        settle();
        setExcess (0.38f);   // a medida assentou com folga (~48 %); um Green Drive igual leva a ~90 %, perto do aceito, mas é um salto grande
        settle();
        editor->chooseModel ({}, "greendrive");
        check (banner.isVisible() && ! proc.getChain().contains ("greendrive2"), "com folga, o 'sim' antigo não encobre um salto grande ('"_u + banner.getText() + "')");
        banner.getCancelButton().triggerClick();
        settle();
        proc.removeBlock ("yellowdist1");
        settle();

        // >= 100 %: pergunta mais forte, com o que tentar, e o usuário pode seguir
        setExcess (0.96f);
        editor->openBlockSelector();
        sel = editor->getBlockSelector();
        sel->selectCategory (Theme::Category::drive);
        check (sel->isModelEnabled ("yellowdist") && sel->getBudgetText ("yellowdist") == "Likely dropouts", "seletor: acima de 100 % aparece 'Likely dropouts' e pode ser escolhido"_u);
        savePng (*editor, dir.getChildFile ("seletor-acima-1280.png"), 1.0f);
        sel->choose ("yellowdist");
        settle();
        check (banner.isVisible() && banner.isStrongWarning() && banner.getText().contains ("is likely to cause dropouts (estimated peak ~10") && banner.getDetail().contains ("may help (estimated ~"),
               "acima de 100 %: pergunta mais forte ('"_u + banner.getText() + " " + banner.getDetail() + "')");
        editor->setSize (960, 600);
        settle();
        savePng (*editor, dir.getChildFile ("orcamento-acima-960.png"), 1.0f);
        for (const auto& [text, type] : { std::pair { banner.getText(), Theme::Type::body }, { banner.getDetail(), Theme::Type::small },
                                          { ui::budgetAdvice ({}, 96000.0, false), Theme::Type::small } })
            check (juce::GlyphArrangement::getStringWidthInt (Theme::font (type), text) <= banner.getYesButton().getX() - 2 * Theme::Space::m,
                   "o texto cabe inteiro na faixa em 960 px ('"_u + text + "')");
        banner.getYesButton().triggerClick();
        settle();
        check (proc.getChain().contains ("yellowdist1"), "acima de 100 %, 'Add Anyway' adiciona"_u);

        // com a trava das preferências, recusa a edição; preset, desfazer e refazer passam
        ui::Preferences::setBlockOverload (true);
        proc.removeBlock ("yellowdist1");
        setExcess (0.96f);
        const auto held = proc.getChain();
        editor->openBlockSelector();
        sel = editor->getBlockSelector();
        sel->selectCategory (Theme::Category::drive);
        check (! sel->isModelEnabled ("yellowdist") && sel->getBudgetText ("yellowdist") == "Blocked above 100%", "trava: o cartão fica indisponível e diz por quê"_u);
        sel->choose ("yellowdist");
        settle();
        check (proc.getChain() == held && ! banner.isVisible() && bar->hasError() && bar->getMessage().contains ("You can turn this off in Settings"), "trava: recusa e diz onde desligar ('"_u + bar->getMessage() + "')");
        editor->closeBlockSelector();
        editor->undoRequested();
        const bool undone = proc.getChain().contains ("yellowdist1");
        editor->redoRequested();
        check (undone && ! proc.getChain().contains ("yellowdist1"), "trava: desfazer e refazer não são barrados"_u);
        proc.undo();
        const auto heavyPreset = proc.getPresetJson();
        proc.redo();
        check (proc.loadPresetJson (heavyPreset).ok && proc.getChain().contains ("yellowdist1"), "trava: preset não é barrado"_u);
        proc.removeBlock ("yellowdist1");
        proc.setStateInformation (heavyPreset.toRawUTF8(), (int) heavyPreset.getNumBytesAsUTF8());
        check (proc.getChain().contains ("yellowdist1"), "trava: sessão do host não é barrada"_u);
        proc.removeBlock ("yellowdist1");
        ui::Preferences::setBlockOverload (false);
        settle();

        // no limite de instâncias: o cartão diz, e clicar nele também
        for (int n = 1; n <= 4; ++n)
            proc.addBlock ("tremolo");
        editor->openBlockSelector();
        sel = editor->getBlockSelector();
        sel->selectCategory (Theme::Category::modulation);
        const auto full = proc.getChain();
        sel->choose ("tremolo");
        check (proc.getChain() == full && editor->getBlockSelector() != nullptr && bar->getMessage() == "Tremolo: all 4 are in use. Delete one to add another.",
               "limite de 4: mensagem clara ('"_u + bar->getMessage() + "')");
        check (sel->getUsageText ("tremolo") == "4 of 4 in use" && dynamic_cast<juce::Button*> (sel->getTile ("tremolo"))->getTooltip().contains ("Delete one"), "limite de 4: o cartão mostra '4 of 4 in use' e a dica"_u);
        editor->closeBlockSelector();
        for (int n = 1; n <= 4; ++n)
            proc.removeBlock ("tremolo" + juce::String (n));

        // Change Model: trocar por um mais leve é sempre possível
        editor->openBlockSelector ("greendrive1");
        check (editor->getBlockSelector()->isModelEnabled ("boost") && editor->getBlockSelector()->getBudgetText ("boost").isEmpty(), "Change Model: trocar por um mais leve cabe"_u);
        editor->closeBlockSelector();

        // arquivo solto no cartão, entre 85 e 100 %: a pergunta fica, e a resposta tem mensagem
        editor->setSize (1280, 800);
        proc.addBlock ("amp");
        setExcess (0.87f);
        settle();
        const auto capture = dir.getChildFile ("orcamento.nam");
        check (juce::File (TIMBREX_EXAMPLE_MODELS).getChildFile ("lstm.nam").copyFileTo (capture), "captura de teste copiada"_u);
        auto* view = findAll<ui::ChainView> (*editor)[0];
        const auto drop = [&]
        {
            auto* card = cardNamed (*editor, "Amp");
            const auto at = view->getLocalPoint (card, card->getLocalBounds().getCentre());
            proc.clearBlockFile ("amp1");
            proc.prepareToPlay (48000.0, 64);   // outro buffer: esquece o "sim" anterior
            settle();
            proc.prepareToPlay (48000.0, 128);
            setExcess (0.87f);
            settle();
            view->filesDropped ({ capture.getFullPathName() }, at.x, at.y);
            settle();
        };
        drop();
        check (banner.isVisible() && proc.getBlockFile ("amp1") == juce::File() && editor->getSelectedBlock() == "amp1", "soltar a captura no cartão pede confirmação ('"_u + banner.getText() + "')");
        savePng (*editor, dir.getChildFile ("orcamento-soltar-1280.png"), 1.0f);
        banner.getYesButton().triggerClick();
        settle();
        check (proc.getBlockFile ("amp1") == capture && bar->getMessage().contains ("Capture loaded") && ! bar->hasError(), "'Load Anyway' carrega e avisa ('"_u + bar->getMessage() + "')");

        drop();
        proc.removeBlock ("delay1");
        settle();
        check (! banner.isVisible(), "a cadeia mudou: a pergunta velha some"_u);

        drop();
        proc.addBlock ("delay");
        banner.getYesButton().onClick();   // antes de o timer fechar a pergunta
        check (proc.getBlockFile ("amp1") == juce::File() && bar->hasError(), "'Load Anyway' de uma pergunta velha não age ('"_u + bar->getMessage() + "')");

        settle();
        drop();
        capture.deleteFile();
        banner.getYesButton().triggerClick();
        settle();
        check (bar->hasError() && bar->getMessage().contains ("not found"), "'Load Anyway' com o arquivo apagado diz o erro ('"_u + bar->getMessage() + "')");
        proc.removeBlock ("amp1");

        // preset de fábrica acima do limite: abre e avisa (a 192 kHz/32, onde os modelos custam 4x mais)
        proc.prepareToPlay (192000.0, 32);
        for (int n = 1; n <= 4; ++n)
            proc.addBlock ("yellowdist");
        settle();
        check (bar->hasError() && bar->getMessage().contains ("Dropouts are likely"), "cadeia acima de 100 %: aviso que fica ('"_u + bar->getMessage() + "')");
    }

    // TBX-724: com a janela baixa (< 700 px de altura lógica) a cadeia fica compacta e o painel de baixo ganha altura
    void testCompactChain (const juce::File& dir)
    {
        std::cout << "Cadeia compacta (TBX-724)\n";
        const auto settle = [] { settleUi(); };
        Rig rig;
        auto& proc = rig.proc;
        auto editor = makeEditor (proc);
        auto cardHeight = [&]
        {
            const auto cards = findAll<ui::BlockCard> (*editor);
            return cards.empty() ? 0 : cards[0]->getHeight() - 2 * ui::BlockCard::padding;
        };
        auto panelHeight = [&] { auto panels = findAll<ui::BlockPanel> (*editor); return panels.empty() ? 0 : panels[0]->getHeight(); };

        editor->setSize (1280, 800);
        settle();
        check (cardHeight() == Theme::Size::cardHeight, "1280x800: cartões no tamanho padrão ("_u + juce::String (cardHeight()) + " px)");

        editor->setSize (960, 600);
        editor->selectBlock ("amp1");
        settle();
        check (cardHeight() == Theme::Size::cardHeightCompact, "960x600: cartões compactos ("_u + juce::String (cardHeight()) + " px)");
        check (panelHeight() >= 390, "960x600: o painel de baixo com "_u + juce::String (panelHeight()) + " px (era ~260)");
        {
            auto* view = findAll<juce::Viewport> (*findAll<ui::BlockPanel> (*editor)[0])[0];
            check (view->getViewedComponent()->getHeight() <= view->getHeight(), "960x600: os 6 knobs do Amp cabem sem rolar"_u);
        }

        // no cartão compacto continuam valendo selecionar e o footswitch; nada sai do cartão
        auto cards = findAll<ui::BlockCard> (*editor);
        bool inside = ! cards.empty();
        for (auto* c : cards)
            inside = inside && c->getLocalBounds().reduced (ui::BlockCard::padding).contains (c->getFootswitch().getBounds().reduced (4));
        check (inside, "cartão compacto: o footswitch fica dentro do cartão"_u);
        if (cards.size() >= 4)
        {
            auto& fs = cards[3]->getFootswitch();   // delay1
            const bool before = fs.getToggleState();
            fs.triggerClick();
            settle();
            check (fs.getToggleState() != before && (proc.apvts.getRawParameterValue ("delay1.bypass")->load() > 0.5f) == before, "cartão compacto: o footswitch liga e desliga"_u);
            fs.triggerClick();
            if (cards[3]->onSelect) cards[3]->onSelect();
            settle();
            check (editor->getSelectedBlock() == "delay1", "cartão compacto: clicar seleciona o bloco"_u);
        }
        savePng (*editor, dir.getChildFile ("editor-compacto-960x600.png"), 1.0f);

        editor->setSize (1280, 800);
        settle();
        check (cardHeight() == Theme::Size::cardHeight, "de volta a 1280x800: cartões no tamanho padrão"_u);
    }

    // TBX-734: a chave do cartão só liga e desliga
    void testToggleOnly()
    {
        std::cout << "Chave sem selecionar (TBX-734)\n";
        resetPrefs (true);
        for (const bool compact : { false, true })
        {
            const juce::String where = compact ? "compacto: " : "padrão: "_u;
            Rig rig;
            auto& proc = rig.proc;
            auto editor = makeEditor (proc);
            editor->setSize (compact ? 960 : 1280, compact ? 600 : 800);
            editor->setAlwaysOnTop (true);   // o clique só chega à janela que está na frente, e com o app em primeiro plano
            editor->addToDesktop (0);
            editor->setVisible (true);
            juce::Process::makeForegroundProcess();
            settleUi();
            const auto on = [&] { return proc.apvts.getRawParameterValue ("delay1.bypass")->load() < 0.5f; };
            auto& amp = *cardNamed (*editor, "Amp");
            auto& delay = *cardNamed (*editor, "Delay");
            auto& chave = delay.getFootswitch();
            const auto clickSwitch = [&] { realClick (*editor, chave, chave.getLocalBounds().getCentre()); settleUi(); };

            realClick (*editor, amp, { ui::BlockCard::padding + 20, ui::BlockCard::padding + 20 });
            settleUi();
            check (editor->getSelectedBlock() == "amp1" && amp.hasKeyboardFocus (false), where + "clicar no cartão seleciona e leva o foco"_u);

            const bool before = on();
            const auto* panel = findAll<ui::BlockPanel> (*editor)[0];
            clickSwitch();
            check (on() != before && delay.isBlockOn() == on(), where + "a chave muda o ligado/desligado"_u);
            check (delay.getDescription().contains (on() ? ", on" : ", off") && std::abs (delay.getAlpha() - (on() ? 1.0f : 0.5f)) < 0.01f, where + "descrição e opacidade acompanham"_u);
            check (editor->getSelectedBlock() == "amp1" && amp.isSelected() && ! delay.isSelected() && findAll<ui::BlockPanel> (*editor)[0] == panel, where + "a seleção e o painel não mudam"_u);
            check (amp.hasKeyboardFocus (false), where + "o foco do teclado não muda"_u);

            editor->undoRequested();
            settleUi();
            check (on() == before && editor->getSelectedBlock() == "amp1", where + "um desfazer volta a chave, sem mudar a seleção"_u);

            editor->openBlockSelector();
            settleUi();
            clickSwitch();
            check (editor->getBlockSelector() != nullptr && on() != before, where + "com o seletor aberto, a chave não o fecha"_u);
            editor->closeBlockSelector();

            if (auto* h = chave.getAccessibilityHandler())
            {
                h->getActions().invoke (juce::AccessibilityActionType::press);
                settleUi();
                check (on() == before && editor->getSelectedBlock() == "amp1", where + "leitor de tela: acionar a chave não seleciona"_u);
            }
            const bool now = on();
            realClick (*editor, delay, { ui::BlockCard::padding + 20, ui::BlockCard::padding + 20 });
            settleUi();
            check (editor->getSelectedBlock() == "delay1" && on() == now, where + "clicar no cartão do Delay seleciona, sem mexer na chave"_u);
            const bool own = on();
            clickSwitch();
            check (editor->getSelectedBlock() == "delay1" && on() != own, where + "a chave do bloco selecionado mantém a seleção"_u);
        }
    }

    // TBX-735: indicador mono/estéreo no cartão
    void testStereoIndicator (const juce::File& dir)
    {
        std::cout << "Indicador mono/estéreo (TBX-735)\n"_u;
        resetPrefs (true);
        Rig rig;
        auto& proc = rig.proc;
        const auto set = [&] (const juce::String& id, float value) { auto* p = proc.apvts.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (value)); };
        for (const auto& id : proc.getChain())
            if (id != "amp1")
                proc.removeBlock (id);
        const auto rotary = proc.addBlock ("rotary"), yellow = proc.addBlock ("yellowdist"), dual = proc.addBlock ("dualdelay");
        proc.moveBlock ("amp1", 3);
        const auto chorus = proc.addBlock ("chorus");
        set (dual + ".mix", 0.3f);
        auto editor = makeEditor (proc);
        editor->setSize (1280, 800);
        editor->setAlwaysOnTop (true);
        editor->addToDesktop (0);
        editor->setVisible (true);
        juce::Process::makeForegroundProcess();
        settleUi();

        const auto badge = [&] (const juce::String& name) -> ui::SignalBadge& { return cardNamed (*editor, name)->getSignalBadge(); };
        const auto tip = [&] (const juce::String& name) { return badge (name).getTooltip(); };
        check (tip ("Rotary") == juce::String::fromUTF8 ("Mono In \xe2\x86\x92 Stereo Out"), "Rotary: " + tip ("Rotary"));
        check (tip ("Yellow Distortion") == juce::String::fromUTF8 ("Stereo In \xe2\x86\x92 Stereo Out\nLeft and right stay separate."), "Yellow Distortion: " + tip ("Yellow Distortion"));
        check (tip ("Amp") == juce::String::fromUTF8 ("Stereo In \xe2\x86\x92 Mono Out\nLeft and right are mixed to mono."), "Amp: " + tip ("Amp"));
        check (cardNamed (*editor, "Amp")->getDescription().endsWith ("Stereo In, Mono Out. Left and right are mixed to mono."), "leitor de tela: "_u + cardNamed (*editor, "Amp")->getDescription());

        set (dual + ".mode", 1.0f);
        settleUi();
        check (tip ("Dual Delay").endsWith ("\nThe effect starts from a mono mix. The dry signal stays stereo."), "Ping-Pong atualiza a dica: "_u + tip ("Dual Delay"));
        savePng (*editor, dir.getChildFile ("indicador-1280x800.png"), 2.0f);
        proc.setBlockEnabled (rotary, false);
        settleUi();
        check (tip ("Rotary").endsWith ("\nOff: the signal passes through unchanged.") && tip ("Yellow Distortion").startsWith ("Mono In") && tip ("Dual Delay").startsWith ("Mono In") && tip ("Amp").startsWith ("Stereo In"), "desligar o Rotary atualiza os seguintes, até o Dual Delay abrir o estéreo"_u);
        set (chorus + ".mix", 0.0f);
        settleUi();
        check (tip ("Chorus").endsWith ("\nMix is 0%: the signal passes through unchanged."), "Mix em 0%: "_u + tip ("Chorus"));
        proc.setBlockEnabled (rotary, true);
        proc.moveBlock ("amp1", 0);
        settleUi();
        check (tip ("Amp").startsWith ("Mono In") && tip ("Rotary").startsWith ("Mono In"), "reordenar atualiza"_u);

        // a dica aparece mesmo na tela
        std::vector<juce::TooltipWindow*> windows;   // escondida até haver dica: findAll() só vê o que está visível
        for (auto* c : editor->getChildren())
            if (auto* w = dynamic_cast<juce::TooltipWindow*> (c))
                windows.push_back (w);
        check (windows.size() == 1, "o editor tem uma janela de dicas");

        // as outras dicas do editor, que antes desta tarefa nunca apareciam
        if (! windows.empty())
            for (const auto& block : { juce::String ("amp1"), dual })
            {
                editor->selectBlock (block);
                settleUi();
                bool fit = true;
                juce::StringArray seen;
                for (auto* c : findAll<juce::Component> (*editor))
                    if (auto* client = dynamic_cast<juce::TooltipClient*> (c); client != nullptr && client->getTooltip().isNotEmpty() && seen.addIfNotAlreadyThere (client->getTooltip()))
                    {
                        const auto centre = c->localPointToGlobal (c->getLocalBounds().getCentre());
                        windows[0]->displayTip (centre, client->getTooltip());
                        const auto box = windows[0]->getBounds();
                        fit = fit && editor->getLocalBounds().contains (box) && ! box.contains (editor->getLocalPoint (nullptr, centre));
                        if (client->getTooltip().startsWith ("Dual: "))
                            savePng (*editor, dir.getChildFile ("dica-longa.png"), 2.0f);
                    }
                windows[0]->hideTip();
                check (fit && seen.size() > 10, block + ": as dicas cabem na janela, sem cobrir o mouse ("_u + juce::String (seen.size()) + ")");
                std::cout << "  info  " << seen.joinIntoString (" | ").replace ("\n", " / ") << "\n";
            }

        for (const bool compact : { false, true })
        {
            const juce::String where = compact ? "compacto: " : "padrão: "_u;
            editor->setSize (compact ? 960 : 1280, compact ? 600 : 800);
            settleUi();
            bool clear = true;
            for (auto* c : findAll<ui::BlockCard> (*editor))
            {
                const auto area = c->getSignalBadge().getGlyphBounds() + c->getSignalBadge().getPosition();
                clear = clear && c->getLocalBounds().reduced (ui::BlockCard::padding).contains (area) && ! area.intersects (c->getTextBounds())
                              && ! area.intersects (c->getFootswitch().getBounds().reduced (4));
            }
            check (clear, where + "o indicador não encosta no texto nem na chave e fica dentro do cartão"_u);
            editor->selectBlock ("amp1");
            auto& target = badge ("Rotary");
            realClick (*editor, target, target.getLocalBounds().getCentre());
            settleUi();
            check (editor->getSelectedBlock() == rotary, where + "clicar no indicador seleciona o bloco"_u);
            if (! windows.empty())
            {
                windows[0]->displayTip (badge ("Dual Delay").localPointToGlobal (badge ("Dual Delay").getLocalBounds().getCentre()), tip ("Dual Delay"));
                check (windows[0]->isVisible() && editor->getLocalBounds().contains (windows[0]->getBounds()), where + "a dica cabe na janela"_u);
                savePng (*editor, dir.getChildFile (compact ? "indicador-960x600.png" : "indicador-dica-1280x800.png"), 2.0f);
                windows[0]->hideTip();
            }
        }
    }

    /** Microfone e posição do Dreamer Cab (TBX-751), pela janela real: o que aparece, clique, teclado, leitor de tela e desfazer. */
    void checkCabView (TimbrexProcessor& proc, TimbrexEditor& editor, ui::BlockPanel& panel, const juce::String& tag, const juce::File& dir, const juce::String& size)
    {
        auto* view = findAll<ui::CabView> (panel)[0];
        const auto value = [&] { return juce::roundToInt (proc.apvts.getRawParameterValue ("dreamercab1.setup")->load()); };
        const auto button = [&] (const juce::String& title) -> juce::Button*
        {
            for (auto* b : findAll<juce::Button> (*view))
                if (b->getTitle().startsWith (title)) return b;
            return nullptr;
        };
        const auto shown = [&] (const juce::String& prefix)
        {
            juce::StringArray out;
            for (auto* b : findAll<juce::Button> (*view))
                if (b->isVisible() && b->getTitle().startsWith (prefix)) out.add (b->getTitle().fromFirstOccurrenceOf (prefix, false, false));
            return out;
        };
        proc.getUndoManager().clearUndoHistory();
        check (findAll<juce::ComboBox> (panel).empty() && shown ("Microphone ").size() == 7 && value() == 1, tag + ": 7 microfones, sem lista de arquivos nem de combinações"_u);

        // só o que foi medido, em cada microfone; e tudo dentro da área, sem um rótulo cobrir outro
        const auto& all = DreamerCab::setups();
        bool only = true, inside = true, apart = true;
        for (const auto* mic : { "SM57", "i5", "MD421", "SM7B", "SM94", "C414", "R121" })
        {
            view->pickMic (mic);
            juce::StringArray want;
            for (const auto& s : all) if (juce::String (s.mic) == mic) want.add (s.position);
            auto got = shown ("Position ");
            want.sort (false); got.sort (false);
            only = only && got == want && view->getMic() == mic;
            std::vector<juce::Button*> points;
            for (auto* b : findAll<juce::Button> (*view)) if (b->isVisible() && b->getTitle().startsWith ("Position ")) points.push_back (b);
            for (auto* b : points)
            {
                inside = inside && view->getLocalBounds().contains (b->getBounds());
                for (auto* other : points)   // o meio do rótulo de um não pode cair em outro
                    if (other != b)
                        for (int x = b->getX(); x < b->getRight(); x += 3)
                            for (int y = b->getY(); y < b->getBottom(); y += 3)
                                apart = apart && ! (b->hitTest (x - b->getX(), y - b->getY()) && other->getBounds().contains (x, y)
                                                    && other->hitTest (x - other->getX(), y - other->getY()));
            }
            savePng (editor, dir.getChildFile ("dreamer-cab-" + juce::String (mic) + "-" + size + ".png"), 1.0f);
        }
        check (only, tag + ": cada microfone mostra só as posições que existem"_u);
        check (inside && apart, tag + ": pontos e rótulos dentro da área, sem um cobrir o outro"_u);

        view->pickMic ("C414");
        view->pickPosition ("Cone Edge");
        view->pickMic ("R121");
        check (view->getMic() == "R121" && view->getPosition() == "Cone Edge", tag + ": trocar de microfone mantém a posição"_u);

        // clique de verdade, no ponto e no rótulo: precisa da janela na tela
        const bool wasOnDesktop = editor.isOnDesktop();
        if (! wasOnDesktop)
        {
            editor.setAlwaysOnTop (true);
            editor.addToDesktop (0);
            editor.setVisible (true);
            juce::Process::makeForegroundProcess();
            settleUi();
        }
        view->pickMic ("SM57");
        settleUi();
        {
            auto& b = *button ("Position Cone Edge");
            realClick (editor, b, { b.getWidth() - 30, 14 });
            settleUi();
        }
        check (view->getPosition() == "Cone Edge", tag + ": clique no rótulo escolhe a posição"_u);
        realClick (editor, *button ("Microphone MD421"), { 30, 12 });
        settleUi();
        check (view->getMic() == "MD421" && view->getPosition() == "Cone Edge", tag + ": clique no microfone mantém a posição"_u);

        // teclado: setas dentro do grupo (sem trocar o preset), Espaço escolhe (sem desligar o bloco)
        const auto presetBefore = proc.getPresetName();
        const auto press = [&] (const juce::String& title, juce::KeyPress k) { static_cast<juce::Component*> (button (title))->keyPressed (k); };
        button ("Microphone MD421")->grabKeyboardFocus();
        press ("Microphone MD421", key (juce::KeyPress::downKey));
        const bool down = view->getMic() == "SM7B";
        press ("Position Cone Edge", key (juce::KeyPress::rightKey));
        const bool right = view->getPosition() == "Cone";
        press ("Position Cap", key (juce::KeyPress::spaceKey));
        settleUi();
        check (down && right && view->getPosition().startsWith ("Cap") && proc.getPresetName() == presetBefore && proc.apvts.getRawParameterValue ("dreamercab1.bypass")->load() < 0.5f,
               tag + ": setas e Espaço ficam no gabinete"_u);

        // leitor de tela
        bool read = true;
        for (auto* b : findAll<juce::Button> (*view))
            if (b->isVisible())
            {
                auto* h = b->getAccessibilityHandler();
                read = read && b->getWantsKeyboardFocus() && h != nullptr && h->getRole() == juce::AccessibilityRole::radioButton && h->getTitle().isNotEmpty()
                       && h->getCurrentState().isChecked() == b->getToggleState();
            }
        check (read, tag + ": cada opção tem foco, nome, papel e estado para o leitor de tela"_u);
        check (button ("Position Cap")->getTooltip().contains ("exact distance is not confirmed"), tag + ": a dica diz que a distância de perto não é conhecida"_u);
        view->pickMic ("SM57");
        view->pickPosition ("Cap Edge");
        settleUi();
        if (! wasOnDesktop)
            editor.removeFromDesktop();
    }

    /** Microfone, mistura e voicing do Vocare Cab (TBX-753): duas colunas, clique, teclado, leitor de tela, e nenhum texto de captura. */
    void checkVocareCabView (TimbrexProcessor& proc, TimbrexEditor& editor, ui::BlockPanel& panel, const juce::String& tag, const juce::File& dir, const juce::String& size)
    {
        auto views = findAll<ui::VocareCabView> (panel);
        check (! views.empty(), tag + ": o painel do Vocare Cab tem o seletor de microfone"_u);
        if (views.empty())
            return;
        auto* view = views[0];
        const auto setupValue = [&] { return juce::roundToInt (proc.apvts.getRawParameterValue ("vocarecab1.setup")->load()); };
        const auto voiceValue = [&] { return juce::roundToInt (proc.apvts.getRawParameterValue ("vocarecab1.voicing")->load()); };
        auto* setupChoice = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter ("vocarecab1.setup"));
        auto* voiceChoice = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter ("vocarecab1.voicing"));
        check (setupChoice != nullptr && voiceChoice != nullptr, tag + ": setup e voicing são escolhas"_u);
        if (setupChoice == nullptr || voiceChoice == nullptr)
            return;

        const auto button = [&] (const juce::String& title) -> juce::Button*
        {
            for (auto* b : findAll<juce::Button> (*view))
                if (b->getTitle() == title || b->getTitle().startsWith (title + ",")) return b;
            return nullptr;
        };
        juce::StringArray micTitles, blendTitles, voiceTitles;
        for (int i = 0; i < setupChoice->choices.size(); ++i)
            (setupChoice->choices[i].contains (" + ") ? blendTitles : micTitles).add (setupChoice->choices[i]);
        for (const auto& name : voiceChoice->choices)
            voiceTitles.add (name);

        proc.getUndoManager().clearUndoHistory();
        check (findAll<juce::ComboBox> (panel).empty() && findAll<ui::LibraryBrowser> (panel).empty()
                   && micTitles.size() == 5 && blendTitles.size() == 6 && voiceTitles == juce::StringArray { "Regular", "EQ" },
               tag + ": 5 microfones, 6 misturas e Regular/EQ, sem combo nem biblioteca"_u);

        bool inside = true, twoCols = ! micTitles.isEmpty() && ! blendTitles.isEmpty();
        juce::Rectangle<int> micCol, blendCol;
        for (const auto& name : micTitles)
            if (auto* b = button ("Microphone " + name))
            {
                inside = inside && view->getLocalBounds().contains (b->getBounds());
                micCol = micCol.isEmpty() ? b->getBounds() : micCol.getUnion (b->getBounds());
            }
            else twoCols = false;
        for (const auto& name : blendTitles)
            if (auto* b = button ("Blend " + name))
            {
                inside = inside && view->getLocalBounds().contains (b->getBounds());
                blendCol = blendCol.isEmpty() ? b->getBounds() : blendCol.getUnion (b->getBounds());
            }
            else twoCols = false;
        twoCols = twoCols && micCol.getRight() <= blendCol.getX();
        check (inside && twoCols, tag + ": microfones e misturas em duas colunas, dentro da área"_u);

        juce::Rectangle<int> voiceArea;
        bool voicesInside = ! voiceTitles.isEmpty();
        for (const auto& name : voiceTitles)
            if (auto* b = button ("Voicing " + name))
            {
                voicesInside = voicesInside && view->getLocalBounds().contains (b->getBounds());
                const auto inPanel = panel.getLocalArea (b, b->getLocalBounds());
                voiceArea = voiceArea.isEmpty() ? inPanel : voiceArea.getUnion (inPanel);
            }
            else voicesInside = false;
        check (voicesInside, tag + ": Regular e EQ inteiros dentro do painel"_u);
        if (size == "960")
        {
            juce::Rectangle<int> knobArea;
            for (auto* k : findAll<ui::Knob> (panel))
            {
                const auto inPanel = panel.getLocalArea (k, k->getLocalBounds());
                knobArea = knobArea.isEmpty() ? inPanel : knobArea.getUnion (inPanel);
            }
            check (! knobArea.isEmpty() && voiceArea.getBottom() <= knobArea.getY() && voiceArea.getHorizontalRange().getIntersectionWith (knobArea.getHorizontalRange()).getLength() > 0,
                   tag + ": Voicing fica acima dos knobs"_u);
        }

        auto* eqNote = [&] () -> juce::Label*
        {
            for (auto* l : findAll<juce::Label> (*view))
                if (l->getText().contains ("EQ is brighter")) return l;
            return nullptr;
        }();
        check (size == "960" || (eqNote != nullptr && eqNote->getText() == "EQ is brighter and more polished."),
               tag + ": no layout largo, o EQ é descrito só pelo som"_u);

        const auto forbidden = [] (juce::String s)
        {
            s = s.toLowerCase();
            return s.contains ("capture") || s.contains ("captura") || s.contains ("record") || s.contains ("grava");
        };
        bool clean = ! forbidden (panel.getTitle()) && ! forbidden (view->getTitle());
        std::function<void (juce::Component&)> scan = [&] (juce::Component& c)
        {
            clean = clean && ! forbidden (c.getTitle()) && ! forbidden (c.getDescription());
            if (auto* client = dynamic_cast<juce::TooltipClient*> (&c)) clean = clean && ! forbidden (client->getTooltip());
            if (auto* b = dynamic_cast<juce::Button*> (&c)) clean = clean && ! forbidden (b->getButtonText());
            if (auto* l = dynamic_cast<juce::Label*> (&c))  clean = clean && ! forbidden (l->getText());
            for (auto* child : c.getChildren())
                scan (*child);
        };
        scan (panel);
        check (clean, tag + ": nenhum texto do painel fala em captura ou gravação"_u);

        const juce::StringArray knobsWant { "Low Cut", "High Cut", "Volume" };
        juce::StringArray knobNames;
        for (auto* k : findAll<ui::Knob> (panel)) knobNames.add (k->getTitle());
        check (knobNames == knobsWant, tag + ": Low Cut, High Cut e Volume"_u);

        view->pickSetup (0);
        view->pickVoicing (0);
        settleUi();
        check (view->getSetup() == setupChoice->choices[0] && view->getVoicing() == "Regular" && view->getPlacement() == "Single mic", tag + ": o cabeçalho parte de um microfone em Regular"_u);

        const bool wasOnDesktop = editor.isOnDesktop();
        if (! wasOnDesktop)
        {
            editor.setAlwaysOnTop (true);
            editor.addToDesktop (0);
            editor.setVisible (true);
            juce::Process::makeForegroundProcess();
            settleUi();
        }
        if (auto* blend = button ("Blend " + blendTitles[0]))
        {
            realClick (editor, *blend, blend->getLocalBounds().getCentre());
            settleUi();
        }
        check (view->getPlacement() == "Blend" && setupValue() == setupChoice->choices.indexOf (blendTitles[0]), tag + ": clique na mistura escolhe o blend"_u);
        if (auto* eq = button ("Voicing EQ"))
        {
            eq->triggerClick();
            settleUi();
        }
        check (view->getVoicing() == "EQ" && voiceValue() == 1, tag + ": clique em EQ troca o voicing"_u);

        const auto presetBefore = proc.getPresetName();
        const auto press = [&] (const juce::String& title, juce::KeyPress k)
        {
            if (auto* b = button (title)) static_cast<juce::Component*> (b)->keyPressed (k);
            settleUi();   // Espaço e setas escolhem por triggerClick(), que o JUCE entrega pela fila de mensagens
        };
        if (auto* firstMic = button ("Microphone " + micTitles[0]))
        {
            firstMic->grabKeyboardFocus();
            press (firstMic->getTitle(), key (juce::KeyPress::downKey));
        }
        const bool down = micTitles.size() > 1 && view->getSetup() == micTitles[1];
        press ("Voicing EQ", key (juce::KeyPress::upKey));
        const bool up = view->getVoicing() == "Regular";
        press ("Voicing Regular", key (juce::KeyPress::spaceKey));
        settleUi();
        check (down && up && proc.getPresetName() == presetBefore && proc.apvts.getRawParameterValue ("vocarecab1.bypass")->load() < 0.5f,
               tag + ": setas e Espaço ficam no gabinete"_u);

        bool read = true;
        for (auto* b : findAll<juce::Button> (*view))
            if (b->isVisible())
            {
                auto* h = b->getAccessibilityHandler();
                read = read && b->getWantsKeyboardFocus() && h != nullptr && h->getRole() == juce::AccessibilityRole::radioButton && h->getTitle().isNotEmpty()
                       && h->getCurrentState().isChecked() == b->getToggleState();
            }
        check (read, tag + ": cada opção tem foco, nome, papel e estado para o leitor de tela"_u);
        check (button ("Voicing EQ") != nullptr && button ("Voicing EQ")->getTooltip() == "EQ is brighter and more polished.", tag + ": a dica do EQ descreve o som"_u);

        view->pickSetup (0);
        view->pickVoicing (0);
        settleUi();
        savePng (editor, dir.getChildFile ("vocare-cab-" + size + ".png"), 1.0f);
        if (size == "960")   // entre a mínima e a padrão: o Voicing muda de lugar no meio do caminho
        {
            for (const int width : { 980, 1024, 1100, 1159, 1160, 1200 })
            {
                editor.setSize (width, 640);
                settleUi();
                bool fits = true;
                for (const auto& name : voiceTitles)
                {
                    auto* b = button ("Voicing " + name);
                    const auto box = panel.getLocalArea (b, b->getLocalBounds());
                    fits = fits && b->getWidth() >= juce::GlyphArrangement::getStringWidthInt (font (Type::bodyStrong), name) + 20;
                    for (auto* k : findAll<ui::Knob> (panel)) fits = fits && ! box.intersects (panel.getLocalArea (k, k->getLocalBounds()));
                    for (const auto& blend : blendTitles) fits = fits && ! b->getBounds().intersects (button ("Blend " + blend)->getBounds());
                }
                check (fits, "vocarecab1 em " + juce::String (width) + " px: Regular e EQ com o texto inteiro, sem cobrir knobs nem blends"_u);
                if (width == 1024) savePng (editor, dir.getChildFile ("vocare-cab-1024.png"), 1.0f);
            }
            editor.setSize (960, 600);
            settleUi();
        }
        if (! wasOnDesktop)
            editor.removeFromDesktop();
    }

    /** O painel do Albus (TBX-713, maquete albus.html): quatro grupos, com as chaves junto dos knobs que elas mudam. */
    void checkAlbusPanel (TimbrexProcessor& proc, ui::BlockPanel& panel, const juce::String& tag, const juce::File& dir, TimbrexEditor& editor, const juce::String& size)
    {
        const auto knobs = findAll<ui::Knob> (panel);
        juce::StringArray names;
        for (auto* k : knobs) names.add (k->getTitle());
        check (names == juce::StringArray { "Volume", "Treble", "Middle", "Bass", "Overdrive", "Ratio", "Master", "Presence", "Output" } && findAll<ui::LibraryBrowser> (panel).empty()
                   && findAll<juce::ComboBox> (panel).empty(), tag + ": os oito knobs do original e o Output, sem biblioteca de arquivos"_u);
        bool oneRow = true;
        for (auto* k : knobs) oneRow = oneRow && k->getY() == knobs[0]->getY() && k->getKnobSize() == ui::Knob::Size::large;
        const auto toggles = findAll<juce::ToggleButton> (panel);
        auto options = findAll<ui::OptionButton> (panel);
        std::sort (options.begin(), options.end(), [] (auto* l, auto* r) { return l->getX() < r->getX(); });   // a escolhida é a última dos filhos, para a borda dela ficar por cima
        auto* holder = knobs[0]->getParentComponent();
        bool below = toggles.size() == 3 && options.size() == 3, apart = true;
        std::vector<juce::Rectangle<int>> boxes;
        for (auto* o : options) boxes.push_back (holder->getLocalArea (o->getParentComponent(), o->getBounds()).reduced (1, 0));   // as opções se tocam na borda
        for (auto* t : toggles) boxes.push_back (t->getBounds());
        for (size_t i = 0; i < boxes.size(); ++i)
        {
            below = below && boxes[i].getY() >= knobs[0]->getBottom() && holder->getLocalBounds().contains (boxes[i]);
            for (size_t j = i + 1; j < boxes.size(); ++j) apart = apart && ! boxes[i].intersects (boxes[j]);
        }
        const auto centre = [] (const juce::Component& c) { return c.getBounds().getCentreX(); };
        check (oneRow && below && apart && toggles[1]->getRight() <= knobs[4]->getX() && centre (*toggles[2]) > knobs[4]->getX() && centre (*toggles[2]) < knobs[5]->getRight(),
               tag + ": uma linha de knobs grandes, com as chaves embaixo do grupo delas"_u);
        const bool wasOnDesktop = editor.isOnDesktop();   // sem janela não há handler de acessibilidade
        if (! wasOnDesktop) { editor.addToDesktop (0); editor.setVisible (true); }
        juce::StringArray voices;
        bool said = true;
        for (auto* o : options)
        {
            voices.add (o->getTitle());
            auto* handler = o->getAccessibilityHandler();
            said = said && handler != nullptr && handler->getRole() == juce::AccessibilityRole::radioButton && handler->getCurrentState().isChecked() == o->getToggleState() && o->getTooltip().isNotEmpty()
                   && o->getWantsKeyboardFocus();
        }
        check (voices == juce::StringArray { "Voice Rock", "Voice Jazz", "Voice PAB" } && said && toggles[2]->getTitle() == "Overdrive channel" && toggles[2]->getButtonText() == "On",
               tag + ": Voice como botões de opção com estado, e nomes para o leitor de tela"_u);
        check (knobs[8]->getTooltip().contains ("Added by Timbrex") && knobs[8]->getDescription() == knobs[8]->getTooltip(), tag + ": a dica e o leitor de tela dizem que o Output é do Timbrex"_u);

        const auto value = [&] (const char* p) { auto* q = proc.apvts.getParameter (juce::String ("albus1.") + p); return q->convertFrom0to1 (q->getValue()); };
        const auto dim = [&] (int k) { return knobs[(size_t) k]->getAlpha() < 0.9f && knobs[(size_t) k]->isEnabled(); };
        const bool start = ! dim (3) && dim (4) && dim (5);
        options[2]->triggerClick();
        toggles[2]->triggerClick();
        settleUi();
        check (start && value ("voice") == 2.0f && value ("odon") == 1.0f && dim (3) && ! dim (4) && ! dim (5) && knobs[3]->getTooltip().contains ("PAB"),
               tag + ": PAB apaga o Bass e o canal overdrive acende os dois knobs dele; os apagados continuam girando"_u);
        savePng (editor, dir.getChildFile ("painel-albus1-overdrive-" + size + ".png"), 1.0f);
        options[2]->keyPressed (juce::KeyPress (juce::KeyPress::leftKey));
        settleUi();
        const bool arrow = value ("voice") == 1.0f && options[1]->getToggleState();
        auto* voice = proc.apvts.getParameter ("albus1.voice");   // e a troca que vem de fora (host, preset, cena) chega ao painel
        voice->setValueNotifyingHost (0.0f);
        toggles[2]->triggerClick();
        settleUi();
        check (arrow && options[0]->getToggleState() && ! options[1]->getToggleState() && ! dim (3) && dim (4), tag + ": as setas andam na Voice, e a troca vinda do host aparece"_u);
        if (! wasOnDesktop)
            editor.removeFromDesktop();
    }

    /** O painel do Albus Cab (TBX-754, maquete albus-cab.html): um cartão por falante, com os microfones dele. */
    void checkAlbusCabView (TimbrexProcessor& proc, TimbrexEditor& editor, ui::BlockPanel& panel, const juce::String& tag, const juce::File& dir, const juce::String& size)
    {
        const bool wasOnDesktop = editor.isOnDesktop();
        if (! wasOnDesktop)
        {
            editor.setAlwaysOnTop (true);
            editor.addToDesktop (0);
            editor.setVisible (true);
            juce::Process::makeForegroundProcess();
            settleUi();
        }
        const auto views = findAll<ui::AlbusCabView> (panel);
        check (views.size() == 1 && findAll<juce::ComboBox> (panel).empty(), tag + ": os cartões no lugar da lista"_u);
        if (views.empty()) return;
        auto* view = views[0];
        const auto options = findAll<ui::OptionButton> (*view);
        const auto setup = [&] { return juce::roundToInt (proc.apvts.getRawParameterValue ("albuscab1.setup")->load()); };
        juce::StringArray titles;
        bool said = true, fits = true;
        for (auto* o : options)
        {
            titles.add (o->getTitle());
            auto* h = o->getAccessibilityHandler();
            said = said && h != nullptr && h->getRole() == juce::AccessibilityRole::radioButton && h->getCurrentState().isChecked() == o->getToggleState() && o->getWantsKeyboardFocus();
            fits = fits && view->getLocalBounds().contains (o->getBounds());
            for (auto* k : findAll<ui::Knob> (panel)) fits = fits && ! panel.getLocalArea (o, o->getLocalBounds()).intersects (panel.getLocalArea (k, k->getLocalBounds()));
        }
        check (titles.joinIntoString ("|") == "G12-65, e906, Dynamic|EVM12L, SM57, Dynamic|EVM12L, N22, Ribbon|EVM12L, Both mics, SM57 + N22" && said && fits,
               tag + ": os quatro com nome, papel e estado para o leitor de tela, sem cobrir os knobs"_u);
        check (setup() == 0 && view->getSpeaker() == "G12-65" && view->getMic() == "e906" && view->getCabinet() == "4x12 closed back", tag + ": começa no G12-65"_u);

        realClick (editor, *options[3], { 12, 12 });
        settleUi();
        const bool both = setup() == 3 && view->getMic() == "Both mics";
        const int left = view->getLocalBounds().getX() + 30, right = options[1]->getX() - 40, y = view->getHeight() / 2;
        realClick (editor, *view, { left, y });   // no desenho da caixa
        settleUi();
        const bool first = setup() == 0;
        realClick (editor, *view, { right, y });
        settleUi();
        check (both && first && setup() == 3, tag + ": clicar no cartão escolhe o falante e volta ao último microfone dele"_u);
        savePng (editor, dir.getChildFile ("painel-albuscab1-evm-" + size + ".png"), 1.0f);

        const auto presetBefore = proc.getPresetName();
        static_cast<juce::Component*> (options[3])->keyPressed (key (juce::KeyPress::upKey));
        settleUi();
        const bool arrow = setup() == 2;
        static_cast<juce::Component*> (options[1])->keyPressed (key (juce::KeyPress::spaceKey));
        settleUi();
        check (arrow && setup() == 1 && proc.getPresetName() == presetBefore && proc.apvts.getRawParameterValue ("albuscab1.bypass")->load() < 0.5f, tag + ": setas e Espaço ficam no gabinete"_u);
        proc.apvts.getParameter ("albuscab1.setup")->setValueNotifyingHost (0.0f);
        settleUi();
        check (options[0]->getToggleState() && view->getSpeaker() == "G12-65", tag + ": a troca vinda do host aparece"_u);
        if (! wasOnDesktop)
            editor.removeFromDesktop();
    }

    void testDensePanels (const juce::File& dir)
    {
        std::cout << "Painéis com muitos knobs (TBX-311)\n"_u;
        const auto settle = [] { settleUi(); };
        Rig rig;
        auto& proc = rig.proc;
        const auto eq = proc.addBlock ("eq");
        const juce::StringArray added { eq, proc.addBlock ("pitch"), proc.addBlock ("octaver"), proc.addBlock ("dreamer"), proc.addBlock ("dreamercab"), proc.addBlock ("vocare"), proc.addBlock ("vocarecab"), proc.addBlock ("albus"), proc.addBlock ("albuscab") };   // TBX-409, TBX-713, TBX-753
        auto editor = makeEditor (proc);
        for (const auto& blockId : juce::StringArray { added[0], "delay1", added[1], added[2], added[3], added[4], added[5], added[6], added[7], added[8], "amp1", "cab1" })   // amp e gabinete: TBX-417
            for (const auto size : { juce::Point<int> (1280, 800), juce::Point<int> (960, 600) })
            {
                editor->setSize (size.x, size.y);
                editor->selectBlock (blockId);
                settle();
                auto* panel = findAll<ui::BlockPanel> (*editor)[0];
                const auto knobs = findAll<ui::Knob> (*panel);
                auto* view = findAll<juce::Viewport> (*panel)[0];
                const auto title = juce::Rectangle<int> (0, 0, panel->getWidth(), 16 + 20 + 52);   // cabeçalho: margem do painel, margem interna e 52
                // o que aparece é o recorte da área de rolagem: ela fica dentro do painel e abaixo do título
                bool inside = ! knobs.empty() && panel->getLocalBounds().contains (view->getBounds()) && ! view->getBounds().intersects (title);
                bool apart = true, reachable = true;
                for (size_t i = 0; i < knobs.size(); ++i)
                {
                    const auto r = knobs[i]->getBounds();   // no mesmo pai (a área rolável)
                    reachable = reachable && view->getViewedComponent()->getLocalBounds().contains (r);
                    for (size_t j = i + 1; j < knobs.size(); ++j)
                        apart = apart && ! r.intersects (knobs[j]->getBounds());
                }
                const bool scrolls = view->getViewedComponent()->getHeight() > view->getHeight();
                const auto tag = blockId + " em " + juce::String (size.x) + "x" + juce::String (size.y) + ": " + juce::String ((int) knobs.size()) + " knobs"
                               + (scrolls ? " (com rolagem)" : " (sem rolagem)");
                check (inside && apart && reachable && (! scrolls || view->isVerticalScrollBarShown()),
                       tag + " dentro do painel, abaixo do título, sem sobreposição e todos alcançáveis"_u);
                check (! view->getWantsKeyboardFocus(), tag + ": a área dos knobs não é uma parada de Tab"_u);
                checkButtonsFit (*editor, tag);
                if (scrolls)
                {
                    // Tab no último knob traz ele para a vista
                    auto* last = knobs.back();
                    last->focusGained (juce::Component::focusChangedByTabKey);
                    const auto pos = view->getViewPosition();
                    check (pos.y > 0 && last->getY() >= pos.y && last->getBottom() <= pos.y + view->getViewHeight(),
                           tag + ": foco no último knob rola até ele (posição " + juce::String (pos.y) + ")"_u);
                    // a roda sobre um knob rola o painel e não muda o valor
                    view->setViewPosition (0, 0);
                    auto* first = knobs.front();
                    const double before = first->getValue();
                    juce::MouseWheelDetails wheel { 0.0f, -0.5f, false, false, false };
                    first->mouseWheelMove (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { 40.0f, 20.0f }, {}, 1.0f, 0, 0, 0, 0,
                                                             first, first, juce::Time::getCurrentTime(), { 40.0f, 20.0f }, juce::Time::getCurrentTime(), 0, false), wheel);
                    check (first->getValue() == before && view->getViewPosition().y > 0, tag + ": roda sobre o knob rola o painel e não muda o valor"_u);
                }
                savePng (*editor, dir.getChildFile ("painel-" + blockId + "-" + juce::String (size.x) + ".png"), 1.0f);
                if (blockId == "dreamercab1")
                    checkCabView (proc, *editor, *panel, tag, dir, juce::String (size.x));
                if (blockId == "albus1")
                    checkAlbusPanel (proc, *panel, tag, dir, *editor, juce::String (size.x));
                if (blockId == "albuscab1")
                    checkAlbusCabView (proc, *editor, *panel, tag, dir, juce::String (size.x));
                if (blockId == "vocarecab1")
                    checkVocareCabView (proc, *editor, *panel, tag, dir, juce::String (size.x));
                if (blockId == "dreamer1" || blockId == "vocare1")   // TBX-713: modelado, sem biblioteca de capturas; o Output é do Timbrex, e o painel diz isso
                {
                    juce::StringArray names;
                    for (auto* k : knobs) names.add (k->getTitle());
                    auto* output = knobs.back();
                    const auto want = blockId == "dreamer1" ? juce::StringArray { "Volume", "Treble", "Bass", "Output" } : juce::StringArray { "Volume", "Treble", "Bass", "Cut", "Output" };
                    check (names == want && findAll<ui::LibraryBrowser> (*panel).empty(), tag + ": "_u + want.joinIntoString (", ") + ", sem biblioteca de arquivos"_u);
                    if (blockId == "vocare1")
                    {
                        const auto combos = findAll<juce::ComboBox> (*panel);
                        check (combos.size() == 1 && combos[0]->getTitle() == "Mode" && combos[0]->getText() == "Bright" && combos[0]->getItemText (1) == "Dark" && combos[0]->getWantsKeyboardFocus()
                                   && combos[0]->getTooltip().contains ("Added by Timbrex") && combos[0]->getDescription() == combos[0]->getTooltip(), tag + ": chave Mode com Bright e Dark, por teclado, e a dica diz que é do Timbrex"_u);
                    }
                    check (output->getTooltip().contains ("Added by Timbrex") && output->getDescription() == output->getTooltip(), tag + ": a dica e o leitor de tela dizem que o Output é do Timbrex"_u);
                }
            }

        // amp sem captura na janela mínima: o caso mais apertado (aviso em 2 linhas). Com os 6 knobs do TBX-417 vale a regra do
        // TBX-311 (S com rolagem): a barra aparece e todos os knobs ficam alcançáveis
        proc.clearBlockFile ("amp1");
        editor->setSize (960, 600);
        editor->selectBlock ("amp1");
        settle();
        {
            auto* panel = findAll<ui::BlockPanel> (*editor)[0];
            auto* view = findAll<juce::Viewport> (*panel)[0];
            const auto knobs = findAll<ui::Knob> (*panel);
            bool reachable = knobs.size() == 6;
            for (auto* k : knobs)
                reachable = reachable && view->getViewedComponent()->getLocalBounds().contains (k->getBounds());
            const bool scrolls = view->getViewedComponent()->getHeight() > view->getHeight();
            check (reachable && (! scrolls || view->isVerticalScrollBarShown()),
                   "amp sem captura em 960x600: os 6 knobs alcançáveis"_u + (scrolls ? " (com rolagem e barra visível)" : ""));
        }

        // Esc fecha a mensagem de erro do status
        auto* bar = findAll<ui::StatusBar> (*editor)[0];
        bar->showMessage ("Erro de teste", true);
        check (editor->keyPressed (key (juce::KeyPress::escapeKey)) && ! bar->hasError(), "Esc fecha o erro do status");

        // navegador de presets: os botões cabem
        editor->setSize (1280, 800);
        editor->openPresetBrowser (false);
        settle();
        checkButtonsFit (editor->getPresetBrowser(), "navegador de presets");
        editor->getPresetBrowser().close();
    }

    // DESIGN.md §4 (Toast): mensagem comum some em 4 s; erro fica até ser fechado (TBX-311)
    void testStatusMessages()
    {
        std::cout << "Mensagens do status (TBX-311)\n";
        ui::StatusBar bar;
        bar.setSize (900, 28);
        bar.showMessage ("Captura recusada: arquivo inválido"_u, true);
        juce::Image img (juce::Image::ARGB, 900, 28, true);
        { juce::Graphics g (img); bar.paintEntireComponent (g, false); }   // a pintura define a área da mensagem
        const auto at = [&] (float x)
        {
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { x, 14.0f }, {}, 1.0f, 0, 0, 0, 0, &bar, &bar,
                                     juce::Time::getCurrentTime(), { x, 14.0f }, juce::Time::getCurrentTime(), 1, false);
        };
        bar.mouseDown (at (40.0f));
        check (bar.hasError(), "clique fora da mensagem não fecha o erro");
        bar.mouseDown (at (890.0f));
        check (! bar.hasError(), "clique no erro (no ×) fecha a mensagem"_u);
    }

    void testLibrary (const juce::File& dir)
    {
        std::cout << "Biblioteca de capturas e IRs (TBX-306)\n";
        const auto settle = [] { settleUi(); };
        libraryDir.deleteRecursively();
        resetPrefs (true);
        const juce::File models (TIMBREX_EXAMPLE_MODELS);
        using Kind = ui::LibraryItem::Kind;

        // --- metadados ------------------------------------------------------------
        {
            const auto a1 = ui::readLibraryItem (models.getChildFile ("wavenet_a1_standard.nam"));
            check (a1.has_value() && a1->kind == Kind::capture && a1->badge == "A1" && a1->name == "wavenet_a1_standard",
                   "WaveNet sem metadados: selo A1 e nome do arquivo (" + (a1 ? a1->badge + ", " + a1->name : juce::String ("nada")) + ")");
            const auto a2 = ui::readLibraryItem (models.getChildFile ("A2.nam"));
            check (a2.has_value() && a2->badge == "A2" && a2->detail.contains ("48 kHz"),
                   "SlimmableContainer: selo A2 e taxa no detalhe (" + (a2 ? a2->badge + ", " + a2->detail : juce::String ("nada")) + ")");
            const auto lstm = ui::readLibraryItem (models.getChildFile ("lstm.nam"));
            check (lstm.has_value() && lstm->badge == "LSTM" && lstm->detail.isNotEmpty(),
                   "LSTM com metadados: selo LSTM e detalhe (" + (lstm ? lstm->name + " | " + lstm->detail : juce::String ("nada")) + ")");
            const auto irFile = libraryDir.getChildFile ("IRs/4x12 teste.wav");
            writeIr (irFile, 9600);
            const auto ir = ui::readLibraryItem (irFile);
            check (ir.has_value() && ir->kind == Kind::ir && ir->badge == "IR" && ir->detail == "200 ms · 48 kHz"_u,
                   "IR: duração e taxa pelo cabeçalho ("_u + (ir ? ir->detail : juce::String ("nada")) + ")");
            const auto junk = libraryDir.getChildFile ("Capturas/quebrada.nam");
            junk.getParentDirectory().createDirectory();
            junk.replaceWithText ("isto não é JSON");
            check (! ui::readLibraryItem (junk).has_value() && ! ui::readLibraryItem (libraryDir.getChildFile ("leia-me.txt")).has_value(),
                   ".nam que não é JSON e extensão estranha ficam de fora");

            if (lstm)
            {
                const auto word = lstm->detail.upToFirstOccurrenceOf (" ", false, false);
                check (ui::matchesSearch (*lstm, word.toUpperCase()) && ui::matchesSearch (*lstm, lstm->name.substring (0, 3) + " " + word)
                       && ! ui::matchesSearch (*lstm, "zzzz"), "busca por palavra do detalhe, sem caixa, várias palavras; 'zzzz' não acha");
            }
        }

        // --- índice --------------------------------------------------------------
        for (const auto* n : { "wavenet_a1_standard.nam", "A2.nam", "lstm.nam" })
            models.getChildFile (n).copyFileTo (libraryDir.getChildFile ("Capturas").getChildFile (n));
        ui::LibraryIndex index;
        index.rescan (libraryDir);
        check (waitForScan (index), "a varredura termina");
        check (index.getItems (Kind::capture).size() == 3 && index.getItems (Kind::ir).size() == 1,
               "índice: 3 capturas (a quebrada fica de fora) e 1 IR, de subpastas; achou "_u
               + juce::String ((int) index.getItems (Kind::capture).size()) + " e " + juce::String ((int) index.getItems (Kind::ir).size()));
        libraryDir.getChildFile ("novas").createDirectory();   // copyFileTo não cria a pasta
        models.getChildFile ("slimmable_wavenet.nam").copyFileTo (libraryDir.getChildFile ("novas/slim.nam"));
        index.rescan (libraryDir);
        waitForScan (index);
        check (index.getItems (Kind::capture).size() == 4, "varrer de novo acha o arquivo novo");

        const auto fav = libraryDir.getChildFile ("Capturas/A2.nam");
        index.setFavorite (fav, true);
        {
            ui::LibraryIndex other;
            check (other.isFavorite (fav) && ! other.isFavorite (libraryDir.getChildFile ("Capturas/lstm.nam")), "favorito gravado nas preferências (outro índice lê)");
        }
        index.setFavorite (fav, false);

        // --- navegador no painel do amp ---------------------------------------------
        Rig rig;
        auto& proc = rig.proc;
        auto editor = makeEditor (proc);
        editor->setSize (1280, 800);
        editor->selectBlock ("amp1");
        waitForScan (editor->getLibrary());
        settle();
        auto browsers = findAll<ui::LibraryBrowser> (*editor);
        check (browsers.size() == 1, "o painel do amp tem o navegador da biblioteca");
        if (browsers.empty())
            return;
        auto* b = browsers[0];
        check (b->getVisibleNames().size() == 4, "lista do amp: 4 capturas (" + b->getVisibleNames().joinIntoString (", ") + ")");

        b->setSearch ("A2");
        check (b->getVisibleNames() == juce::StringArray { "A2" }, "busca 'A2' deixa só a A2 ("_u + b->getVisibleNames().joinIntoString (", ") + ")");
        b->setSearch ({});

        const auto names = b->getVisibleNames();
        const int a2Row = names.indexOf ("A2");
        b->getList().selectRow (a2Row);
        juce::MouseEvent click (juce::Desktop::getInstance().getMainMouseSource(), { 120.0f, 10.0f }, {}, 1.0f, 0, 0, 0, 0, b, b,
                                juce::Time::getCurrentTime(), { 120.0f, 10.0f }, juce::Time::getCurrentTime(), 1, false);
        static_cast<juce::ListBoxModel*> (b->getList().getListBoxModel())->listBoxItemClicked (a2Row, click);
        settle();
        check (proc.getBlockFile ("amp1") == libraryDir.getChildFile ("Capturas/A2.nam"), "clique no nome carrega a captura no amp");

        b->step (+1);
        settle();
        const auto loaded = ui::readLibraryItem (proc.getBlockFile ("amp1"));
        const auto afterDown = loaded ? loaded->name : juce::String();   // a lista mostra o nome dos metadados
        check (names.indexOf (afterDown) == a2Row + 1 || (a2Row + 1 >= names.size() && afterDown == "A2"),
               "↓ carrega a próxima da lista ("_u + afterDown + ")");
        b->step (-1);
        settle();
        check (proc.getBlockFile ("amp1") == libraryDir.getChildFile ("Capturas/A2.nam"), "↑ volta para a anterior"_u);
        check (b->keyPressed (key (juce::KeyPress::downKey), &b->getList()), "↓ na lista é tratada pelo navegador"_u);
        settle();
        b->step (-1);
        settle();

        // várias setas seguidas: a seleção anda, mas só a última carrega (120 ms depois)
        const auto a2File = libraryDir.getChildFile ("Capturas/A2.nam");
        b->step (+1);
        b->step (+1);
        check (proc.getBlockFile ("amp1") == a2File, "duas setas seguidas: nada carrega antes da tecla parar");
        settle();
        const auto two = ui::readLibraryItem (proc.getBlockFile ("amp1"));
        check (two && names.indexOf (two->name) == juce::jmin (a2Row + 2, names.size() - 1), "depois da pausa carrega a de 2 linhas abaixo ("_u + (two ? two->name : juce::String()) + ")");
        b->step (-2);
        settle();

        // clique direito e clique no que já está carregado não carregam
        juce::MouseEvent rightClick (juce::Desktop::getInstance().getMainMouseSource(), { 120.0f, 10.0f }, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier),
                                     1.0f, 0, 0, 0, 0, b, b, juce::Time::getCurrentTime(), { 120.0f, 10.0f }, juce::Time::getCurrentTime(), 1, false);
        const int other = a2Row == 0 ? 1 : 0;
        static_cast<juce::ListBoxModel*> (b->getList().getListBoxModel())->listBoxItemClicked (other, rightClick);
        settle();
        check (proc.getBlockFile ("amp1") == a2File, "clique direito não carrega");

        // leitor de tela e F para favoritar pelo teclado
        const auto spoken = b->getList().getListBoxModel()->getNameForRow (a2Row);
        check (spoken.contains ("A2") && spoken.contains ("loaded"), "leitor de tela lê nome, selo e estado da linha (\""_u + spoken + "\")");
        b->getList().selectRow (other);
        const auto otherFile = editor->getLibrary().getItems (Kind::capture)[(size_t) other].file;
        check (b->keyPressed (juce::KeyPress ('f', {}, 'f'), &b->getList()) && editor->getLibrary().isFavorite (otherFile), "F na lista marca a selecionada como favorita");
        b->keyPressed (juce::KeyPress ('f', {}, 'f'), &b->getList());
        check (! editor->getLibrary().isFavorite (otherFile), "F de novo desmarca");

        // captura que o NAM recusa: o destaque volta para a que ficou carregada
        const auto bad = libraryDir.getChildFile ("Capturas/ruim.nam");
        bad.replaceWithText ("{\"architecture\":\"WaveNet\",\"config\":{},\"weights\":[]}");
        editor->getLibrary().rescan (libraryDir);
        waitForScan (editor->getLibrary());
        settle();
        const int badRow = b->getVisibleNames().indexOf ("ruim");
        static_cast<juce::ListBoxModel*> (b->getList().getListBoxModel())->listBoxItemClicked (badRow, click);
        settle();
        check (badRow >= 0 && proc.getBlockFile ("amp1") == a2File && b->getList().getSelectedRow() == b->getVisibleNames().indexOf ("A2"),
               "carga recusada: o amp fica com a A2 e o destaque volta para ela");
        bad.deleteFile();
        editor->getLibrary().rescan (libraryDir);
        waitForScan (editor->getLibrary());
        settle();

        // arquivo solto sobre o painel do amp
        auto* ampPanel = findAll<ui::BlockPanel> (*editor)[0];
        const auto lstmFile = libraryDir.getChildFile ("Capturas/lstm.nam");
        check (ampPanel->isInterestedInFileDrag ({ lstmFile.getFullPathName() })
               && ! ampPanel->isInterestedInFileDrag ({ libraryDir.getChildFile ("IRs/4x12 teste.wav").getFullPathName() }),
               "o painel do amp aceita .nam e recusa IR");
        ampPanel->filesDropped ({ lstmFile.getFullPathName() }, 10, 10);
        settle();
        check (proc.getBlockFile ("amp1") == lstmFile, ".nam solto sobre o painel carrega");
        ampPanel->filesDropped ({ a2File.getFullPathName() }, 10, 10);
        settle();

        b->toggleFavorite (a2Row);
        check (editor->getLibrary().isFavorite (libraryDir.getChildFile ("Capturas/A2.nam")), "estrela marca a favorita");
        b->setFavoritesOnly (true);
        check (b->getVisibleNames() == juce::StringArray { "A2" }, "aba Favoritas mostra só as favoritas");
        b->setFavoritesOnly (false);
        savePng (*editor, dir.getChildFile ("biblioteca-amp.png"), 1.0f);

        // --- gabinete: IRs --------------------------------------------------------------
        editor->selectBlock ("cab1");
        settle();
        browsers = findAll<ui::LibraryBrowser> (*editor);
        check (browsers.size() == 1 && browsers[0]->getVisibleNames() == juce::StringArray { "4x12 teste" }, "lista do gabinete: só as IRs");
        savePng (*editor, dir.getChildFile ("biblioteca-cab.png"), 1.0f);

        // --- amp sem captura, na janela mínima: link do TONE3000 e lista ainda utilizável ---
        proc.clearBlockFile ("amp1");
        editor->setSize (960, 600);
        editor->selectBlock ("amp1");
        settle();
        browsers = findAll<ui::LibraryBrowser> (*editor);
        check (browsers.size() == 1 && browsers[0]->getList().getHeight() >= 2 * ui::LibraryBrowser::rowHeight,
               "janela mínima (960x600): a lista mostra pelo menos 2 itens (" + juce::String (browsers.empty() ? 0 : browsers[0]->getList().getHeight()) + " px)");
        savePng (*editor, dir.getChildFile ("biblioteca-amp-vazio-960x600.png"), 1.0f);
        editor->setSize (1280, 800);
        settle();
        auto* link = findAll<juce::HyperlinkButton> (*editor).empty() ? nullptr : findAll<juce::HyperlinkButton> (*editor)[0];
        check (link != nullptr && link->isVisible() && ! link->getBounds().isEmpty(), "amp sem captura: link do TONE3000 visível (1280x800)");
        savePng (*editor, dir.getChildFile ("biblioteca-amp-vazio.png"), 1.0f);
        editor->setSize (960, 600);
        settle();
        {   // com a cadeia compacta (TBX-724) a 960x600 o link cabe; o que importa é ele não ficar no lugar do layout antigo
            const auto after = link->getBounds();
            auto* parent = link->getParentComponent();
            parent->resized();
            check (link->getBounds() == after && (after.isEmpty() || parent->getLocalBounds().contains (after)),
                   "reduzir a janela: o link fica onde o layout novo o põe (dentro do painel) ou some"_u);
        }
        editor->setSize (1280, 800);

        // --- outra pasta (vazia) ---------------------------------------------------------
        const auto empty = libraryDir.getSiblingFile ("timbrex-ui-gallery-vazia");
        empty.createDirectory();
        editor->setLibraryFolder (empty);
        waitForScan (editor->getLibrary());
        settle();
        editor->selectBlock ("amp1");
        settle();
        browsers = findAll<ui::LibraryBrowser> (*editor);
        check (proc.getLibraryFolder() == empty && browsers.size() == 1 && browsers[0]->getVisibleNames().isEmpty(),
               "trocar a pasta reindexa: pasta vazia, lista vazia");
        savePng (*editor, dir.getChildFile ("biblioteca-vazia.png"), 1.0f);
        empty.deleteRecursively();
        editor.reset();
        resetPrefs (true);
    }
}

int main (int argc, char** argv)
{
    std::cout << std::unitbuf;
    juce::ScopedJuceInitialiser_GUI gui;
    Theme::reducedMotion() = true;   // sem animacao: estados finais, deterministico

    TimbrexLookAndFeel lnf;
    juce::LookAndFeel::setDefaultLookAndFeel (&lnf);

    // TimbrexUiGallery --readme <pasta>: imagens do README (faixa com a logo e print do editor com um preset de fábrica).
    if (argc > 2 && juce::String (argv[1]) == "--readme")
    {
        const juce::File out (argv[2]);
        out.createDirectory();
        const auto write = [] (const juce::Image& image, const juce::File& file)
        {
            file.deleteFile();
            juce::FileOutputStream stream (file);
            juce::PNGImageFormat().writeImageToStream (image, stream);
            std::cout << "  png   " << file.getFullPathName() << " (" << image.getWidth() << "x" << image.getHeight() << ")" << std::endl;
        };

        // Faixa: ícone + wordmark "timbrex" (o "x" em accent e 1,5x maior, como na barra superior) + frase.
        {
            constexpr int w = 1280, h = 320;
            juce::Image banner (juce::Image::ARGB, w, h, true);
            juce::Graphics g (banner);
            g.setColour (Theme::Colours::bgBase);
            g.fillRoundedRectangle (banner.getBounds().toFloat(), 28.0f);
            const auto f = Theme::font (Theme::Type::title).withHeight (128.0f);
            const auto fx = f.withHeight (f.getHeight() * 1.5f);
            const float textW = juce::GlyphArrangement::getStringWidth (f, "timbre") + juce::GlyphArrangement::getStringWidth (fx, "x");
            const float iconSize = 220.0f, gap = 36.0f, x0 = ((float) w - iconSize - gap - textW) * 0.5f;
            ui::drawAppIcon (g, { x0, ((float) h - iconSize) * 0.5f, iconSize, iconSize });
            const float tx = x0 + iconSize + gap, baseline = (float) h * 0.5f + 30.0f;
            g.setFont (f);
            g.setColour (Theme::Colours::textPrimary);
            g.drawSingleLineText ("timbre", juce::roundToInt (tx), juce::roundToInt (baseline));
            g.setFont (fx);
            g.setColour (Theme::Colours::accent);
            g.drawSingleLineText ("x", juce::roundToInt (tx + juce::GlyphArrangement::getStringWidth (f, "timbre")), juce::roundToInt (baseline));
            g.setFont (Theme::font (Theme::Type::body).withHeight (30.0f));
            g.setColour (Theme::Colours::textSecondary);
            g.drawSingleLineText ("Pedaleira virtual open source para guitarra"_u, juce::roundToInt (tx + 6.0f), juce::roundToInt (baseline + 62.0f));
            write (banner, out.getChildFile ("logo.png"));
        }

        // Print: preset de fábrica "British Crunch" com uma captura de exemplo no amp e o Green Drive selecionado.
        {
            TimbrexProcessor proc;
            proc.prepareToPlay (48000.0, 128);
            const auto result = proc.loadPresetJson (juce::String::fromUTF8 (BinaryData::crunch_timbrex, BinaryData::crunch_timbrexSize));
            proc.loadBlockFile ("amp1", juce::File (TIMBREX_EXAMPLE_MODELS).getChildFile ("wavenet_a1_standard.nam"));
            juce::AudioBuffer<float> buffer (2, 128);
            juce::MidiBuffer midi;
            for (int b = 0; b < 60; ++b)   // sinal para os medidores e a CPU
            {
                for (int i = 0; i < 128; ++i)
                    buffer.setSample (0, i, 0.25f * std::sin ((float) (b * 128 + i) * 0.06f)), buffer.setSample (1, i, buffer.getSample (0, i));
                proc.processBlock (buffer, midi);
            }
            std::unique_ptr<juce::AudioProcessorEditor> base (proc.createEditor());
            auto& editor = *dynamic_cast<TimbrexEditor*> (base.get());
            editor.setSize (1280, 800);
            editor.selectBlock ("greendrive1");
            juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
            std::cout << "  preset: " << (result.ok ? "ok" : result.error) << ", cadeia " << proc.getChain().joinIntoString (",") << std::endl;
            write (editor.createComponentSnapshot (editor.getLocalBounds(), true, 1.0f), out.getChildFile ("screenshot.png"));
        }
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        return 0;
    }

    // TimbrexUiGallery --icon <pasta>: só gera o ícone do app (1024 px, usado no ICON_BIG) e prévias pequenas.
    if (argc > 2 && juce::String (argv[1]) == "--icon")
    {
        const juce::File out (argv[2]);
        out.createDirectory();
        for (const int size : { 1024, 128, 32, 16 })
        {
            juce::Image image (juce::Image::ARGB, size, size, true);
            {
                juce::Graphics g (image);
                ui::drawAppIcon (g, image.getBounds().toFloat());
            }
            const auto file = out.getChildFile (size == 1024 ? "icon.png" : "icon-" + juce::String (size) + ".png");
            file.deleteFile();
            juce::FileOutputStream stream (file);
            juce::PNGImageFormat().writeImageToStream (image, stream);
            std::cout << "  png   " << file.getFullPathName() << std::endl;
        }
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        return 0;
    }

    const juce::File dir (argc > 1 ? juce::String (argv[1]) : juce::String ("/tmp/timbrex-ui"));
    dir.createDirectory();

    // Preferências de teste: nunca o arquivo do usuário. Editor sem a primeira abertura, salvo nos testes dela.
    // Pasta própria de cada execução: com nomes fixos, outra galeria rodando junto apaga as preferências e a biblioteca vira a do usuário.
    const auto runDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("run-" + juce::Uuid().toString());
    runDir.createDirectory();
    prefsFile = runDir.getChildFile ("timbrex-ui-gallery-prefs.settings");
    ui::Preferences::useFile (prefsFile);
    libraryDir = runDir.getChildFile ("timbrex-ui-gallery-library");
    resetPrefs (true);

    testBehaviour();
    std::cout << "Imagens\n";
    buildComponentsBoard (dir);
    buildLookAndFeelBoard (dir, lnf);
    buildTokensBoard (dir);
    buildEditorShots (dir);
    testInteractions (dir);
    testCalibration();
    testPreferences();
    testScale (dir);
    testShortcuts();
    testFocusAndAccessibility (dir);
    testOnboarding (dir);
    testPresets (dir);
    testNewPreset (dir);
    testDeletePresets (dir);
    testLibrary (dir);
    testStatusMessages();
    testCompactChain (dir);
    testToggleOnly();
    testStereoIndicator (dir);
    testBlockSelector (dir);
    testCpuMeter (dir);
    testPathsUi (dir);
    testTempoUi (dir);
    testUpdatesUi (dir);
    testScenesUi (dir);
    testBudgetUi (dir);
    testDensePanels (dir);
    runDir.deleteRecursively();

    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    std::cout << (failures == 0 ? "Galeria: tudo certo\n" : "Galeria: " + juce::String (failures) + " falha(s)\n");
    return failures == 0 ? 0 : 1;
}
