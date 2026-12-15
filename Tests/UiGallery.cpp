// Galeria da UI: monta os componentes em vários estados, confere nome/valor acessíveis e comportamento,
// e grava PNGs (renderização offscreen por software, sem abrir janela).
//   uso: TimbrexUiGallery [pasta-de-saída]     (padrão /tmp/timbrex-ui)

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Text.h"
#include "ui/AppIcon.h"
#include "ui/Icons.h"
#include "ui/LookAndFeel.h"
#include "ui/components/BlockCard.h"
#include "ui/components/Footswitch.h"
#include "ui/components/IconButton.h"
#include "ui/components/Knob.h"
#include "ui/components/Meter.h"
#include "ui/panels/ChainView.h"

using namespace Theme;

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
            auto k = makeKnob ("Ganho", 3.5, 0.0, Category::drive);
            k->setTitle ("Ganho de entrada");
            auto* h = handlerOf (*k);
            acc (h != nullptr, "knob tem handler de acessibilidade");
            if (h != nullptr)
            {
                check (h->getTitle() == "Ganho de entrada", "knob: nome acessivel = " + h->getTitle());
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
            acc (h != nullptr && h->getTitle() == "Ligar/desligar Drive", "footswitch: nome acessivel = " + (h ? h->getTitle() : juce::String()));
            check (fs.getWantsKeyboardFocus(), "footswitch aceita foco de teclado");
            acc (h != nullptr && h->getActions().invoke (juce::AccessibilityActionType::toggle) && fs.getToggleState(), "footswitch: acao 'toggle' do leitor de tela liga o bloco");
            fs.setToggleState (false, juce::dontSendNotification);
            fs.triggerClick();
            pump();
            check (fs.getToggleState(), "footswitch: clique alterna o estado");
        }

        // IconButton
        {
            ui::IconButton b (Icons::Id::undo, "Desfazer");
            auto* h = handlerOf (b);
            acc (h != nullptr && h->getTitle() == "Desfazer", "icon button: nome acessivel = Desfazer");
            check (b.getWantsKeyboardFocus(), "icon button aceita foco de teclado");
            check (b.getWidth() == 32 && b.getHeight() == 32, "icon button: 32x32");
        }

        // Meter
        {
            ui::Meter m ("Entrada");
            auto* h = handlerOf (m);
            acc (h != nullptr && h->getTitle() == "Entrada", "medidor: nome acessivel = Entrada");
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
            check (card.getDescription().contains ("JCM800 Crunch") && card.getDescription().contains ("ligado"), "cartao: descricao = '" + card.getDescription() + "'");

            int selected = 0;
            card.onSelect = [&] { ++selected; };
            acc (h != nullptr && h->getActions().invoke (juce::AccessibilityActionType::press) && selected == 1, "cartao: acao 'press' seleciona");
            card.keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
            check (selected >= 1, "cartao: Enter seleciona");
            card.setSelected (true);
            acc (card.getAccessibilityHandler() != nullptr && card.getAccessibilityHandler()->getCurrentState().isSelected(), "cartao: estado 'selecionado' exposto ao leitor de tela");

            card.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey));
            pump();
            check (! card.isBlockOn() && std::abs (card.getAlpha() - 0.5f) < 0.01f && card.getDescription().contains ("desligado"),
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

        auto& k1 = b.add (makeKnob ("Ganho", 3.5, 0.0, Category::amp), x, y, "normal"); step (k1);
        auto& k2 = b.add (makeKnob ("Drive", 8.0, 0.0, Category::drive), x, y, "foco de teclado (rotulo vira valor)"); k2.focusGained (juce::Component::focusChangedByTabKey); step (k2);
        auto& k3 = b.add (makeKnob ("Tempo", -24.0, 0.0, Category::delay), x, y, "no minimo"); step (k3);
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
            for (auto id : { Icons::Id::chevronLeft, Icons::Id::chevronRight, Icons::Id::plus, Icons::Id::chevronDown, Icons::Id::search })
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
        auto& c4 = card ("desligado (50%)", "Reverb", Category::reverb, "Hall \u00b7 18%"_u, 480, cy);
        c4.getFootswitch().setToggleState (false, juce::sendNotification);
        auto& c5 = card ("arrastando", "Gabinete", Category::cabinet, "4x12 V30 \u00b7 SM57"_u, 636, cy);
        c5.setDragging (true);
        auto& c6 = card ("foco de teclado", "Gate", Category::dynamics, "-62,0 dB", 792, cy);
        c6.focusGained (juce::Component::focusChangedByTabKey);
        auto& c7 = card ("destino + arquivo por cima", "Gabinete", Category::cabinet, "Arraste um .wav", 948, cy);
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
                auto btn = std::make_shared<juce::TextButton> (primary ? juce::String::fromUTF8 ("Salvar") : juce::String::fromUTF8 ("Afinador"));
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
                auto t = std::make_unique<juce::ToggleButton> (juce::String::fromUTF8 ("Ativar bloco"));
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
        te2.setTextToShowWhenEmpty (juce::String::fromUTF8 ("Buscar capturas\xe2\x80\xa6"), Colours::textSecondary);
        te2.setFont (font (Type::body));
        b.add (std::make_unique<Cell> (16, 16, [] (juce::Graphics& g)
        {
            Icons::Cached c;
            c.draw (g, Icons::Id::search, Colours::textMuted, { 0, 0, 16, 16 });
        }), 36, 249);
        auto& combo = b.add (std::make_unique<juce::ComboBox>(), 504, 240);
        combo.setLookAndFeel (&lnf);
        combo.setSize (200, 34);
        combo.addItem ("Todas", 1);
        combo.addItem ("Favoritas", 2);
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
            const Item items[] = { { "Desfazer", "\xe2\x8c\x98Z", false, true, false, false, false },
                                   { "Refazer", "\xe2\x87\xa7\xe2\x8c\x98Z", false, true, true, false, false },
                                   { "", "", true, true, false, false, false },
                                   { "Salvar preset", "\xe2\x8c\x98S", false, true, false, false, false },
                                   { "Favorito", "", false, true, false, true, false },
                                   { "Adicionar bloco", "", false, true, false, false, true },
                                   { "Remover bloco", "", false, false, false, false, false } };
            int y = lnf.getPopupMenuBorderSize();
            for (const auto& it : items)
            {
                int w = 0, h = 0;
                lnf.getIdealPopupMenuItemSize (juce::String::fromUTF8 (it.text), it.sep, -1, w, h);
                lnf.drawPopupMenuItem (g, { 4, y, 222, h }, it.sep, it.active, it.hl, it.ticked, it.sub,
                                       juce::String::fromUTF8 (it.text), juce::String::fromUTF8 (it.shortcut), nullptr, nullptr);
                y += h;
            }
            lnf.drawPopupMenuSectionHeader (g, { 4, y + 4, 222, 24 }, "Dinamica");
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

    void buildEditorShots (const juce::File& dir)
    {
        std::cout << "Editor\n";
        const auto settle = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (250); };   // timer do editor: 10 Hz
        TimbrexProcessor proc;
        proc.prepareToPlay (48000.0, 128);
        const auto model = juce::File (TIMBREX_EXAMPLE_MODELS).getChildFile ("wavenet_a1_standard.nam");
        check (proc.loadBlockFile ("amp1", model).isEmpty(), "captura de exemplo carregada no amp1");
        proc.setBlockEnabled ("reverb1", false);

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
        check (findAll<juce::ToggleButton> (editor).size() == 1, "amp: 1 interruptor (Normalizar volume)");
        const auto reverbOff = [&]
        {
            for (auto* c : findAll<ui::BlockCard> (editor))
                if (c->getName() == "Reverb")
                    return ! c->isBlockOn();
            return false;
        };
        check (reverbOff(), "reverb desligado no parâmetro aparece desligado no cartão");
        savePng (editor, dir.getChildFile ("editor.png"), 1.0f);

        editor.selectBlock ("delay1");
        settle();
        const auto knobs = findAll<ui::Knob> (editor);
        check (knobs.size() == 3, "delay: 3 knobs (" + juce::String ((int) knobs.size()) + ")");
        check (! knobs.empty() && knobs[0]->getName() == "Tempo", "delay: primeiro knob 'Tempo'");
        check (ui::decimalComma ("-80.0 dB") == "-80,0 dB" && ui::decimalComma ("v1.2.x") == "v1,2.x", "decimalComma troca só o ponto entre algarismos");
        if (! knobs.empty())
        {
            knobs[0]->setValue (knobs[0]->valueFromTextFunction ("300,5 ms"), juce::sendNotificationSync);
            check (std::abs (knobs[0]->getValue() - 300.0) < 1.5, "knob: '300,5 ms' digitado vira ~300 ms (" + juce::String (knobs[0]->getValue()) + ")");
            knobs[0]->setValue (380.0, juce::sendNotificationSync);
        }
        savePng (editor, dir.getChildFile ("editor-delay.png"), 1.0f);

        proc.setBlockEnabled ("reverb1", true);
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
        const auto settle = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (250); };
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
        check (idsOf() == "gate1,amp1,cab1,delay1,reverb1", "cadeia padrão: " + idsOf());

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
            check (idsOf() == "gate1,amp1,cab1,delay1,reverb1" && cardOrderOk(), "movimento de 3 px é clique: a cadeia não muda");
        }
        // arrastar a partir do footswitch só liga/desliga, não arrasta
        drag ("Gate", 3, true, &cardNamed (editor, "Gate")->getFootswitch());
        check (idsOf() == "gate1,amp1,cab1,delay1,reverb1" && cardOrderOk(), "arrastar pelo footswitch não reordena");

        // arraste no meio do caminho: Gate indo para o 4º lugar (foto com a linha de destino)
        {
            auto& card = *cardNamed (editor, "Gate");
            const auto from = centreOf (card);
            const auto to = juce::Point<int> (24 + 3 * (132 + 28) + 66 + 40, from.y);   // um pouco além do centro do 4º lugar
            view->mouseDown (event (card, from, from, false));
            for (int i = 1; i <= 4; ++i)
                view->mouseDrag (event (card, from + (to - from) * i / 4, from, true));
            check (idsOf() == "gate1,amp1,cab1,delay1,reverb1", "durante o arraste a cadeia ainda não mudou");
            check (card.getAlpha() < 0.9f && ! card.getTransform().isIdentity(), "cartão arrastado: 85% e girado");
            settle();
            savePng (editor, dir.getChildFile ("arrastar-meio.png"), 1.0f);
            view->mouseUp (event (card, to, from, true));
        }
        check (idsOf() == "amp1,cab1,delay1,gate1,reverb1", "arrastar o Gate para o 4º lugar chama moveBlock: " + idsOf());
        check (cardOrderOk(), "cartões nas posições novas");
        check (lastMessage.contains ("movido para a posição 4"_u) && ! lastIsError, "status: '" + lastMessage + "'");
        check (cardNamed (editor, "Gate")->getTransform().isIdentity(), "cartão solto volta reto");
        settle();
        check (idsOf() == "amp1,cab1,delay1,gate1,reverb1" && cardOrderOk(), "o refresh do editor mantém a nova ordem");

        drag ("Reverb", 0, true);   // para o começo
        check (idsOf() == "reverb1,amp1,cab1,delay1,gate1" && cardOrderOk(), "arrastar para o 1º lugar: " + idsOf());
        drag ("Reverb", 4, true);   // para o fim (além do último vão)
        check (idsOf() == "amp1,cab1,delay1,gate1,reverb1" && cardOrderOk(), "arrastar para o último lugar: " + idsOf());
        drag ("Delay", 2, true);    // mesmo lugar: nada
        check (idsOf() == "amp1,cab1,delay1,gate1,reverb1", "soltar no mesmo lugar não muda nada");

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

        const auto amp = stripPoint ("Amp"), cab = stripPoint ("Gabinete"), delay = stripPoint ("Delay");
        const juce::StringArray namFiles { nam.getFullPathName() }, irFiles { ir.getFullPathName() };

        view->fileDragEnter (namFiles, amp.x, amp.y);
        check (cardNamed (editor, "Amp")->isFileDropHint(), ".nam por cima do Amp: borda tracejada");
        settle();
        savePng (editor, dir.getChildFile ("soltar-nam-por-cima.png"), 1.0f);
        view->fileDragMove (namFiles, cab.x, cab.y);
        check (! cardNamed (editor, "Amp")->isFileDropHint() && ! cardNamed (editor, "Gabinete")->isFileDropHint(), ".nam por cima do Gabinete: sem borda (não serve)");
        view->fileDragMove (irFiles, cab.x, cab.y);
        check (cardNamed (editor, "Gabinete")->isFileDropHint(), "IR .wav por cima do Gabinete: borda tracejada");
        view->fileDragExit (irFiles);
        check (! cardNamed (editor, "Gabinete")->isFileDropHint(), "arquivo saiu: borda some");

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
        refuse (irFiles, amp, "soltar .wav no Amp é recusado", "não aceita"_u);
        check (proc.getBlockFile ("amp1") == nam, "  e a captura anterior continua");
        refuse (namFiles, cab, "soltar .nam no Gabinete é recusado", "não aceita"_u);
        check (proc.getBlockFile ("cab1") == ir, "  e a IR anterior continua");
        refuse ({ txt.getFullPathName() }, amp, "soltar .txt no Amp é recusado", ".nam");
        refuse (namFiles, delay, "soltar arquivo no Delay é recusado", "não recebe arquivos"_u);
        refuse (namFiles, { amp.x, 4 }, "soltar fora dos cartões é recusado", "Solte o arquivo");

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
        check (id == "chorus1" && knobNamed (editor, "Atraso") != nullptr && knobNamed (editor, "Realimentação"_u) != nullptr, "chorus1 com os knobs Atraso e Realimentação");
        auto* feedback = knobNamed (editor, "Realimentação"_u);
        auto* delayKnob = knobNamed (editor, "Atraso");
        check (feedback != nullptr && ! feedback->isEnabled(), "modo Chorus: Realimentação desabilitada");
        savePng (editor, dir.getChildFile ("chorus.png"), 1.0f);

        auto* mode = proc.apvts.getParameter ("chorus1.mode");
        mode->setValueNotifyingHost (1.0f);
        settle();
        check (feedback->isEnabled(), "modo Flanger: Realimentação habilitada");
        delayKnob->setValue (20.0, juce::sendNotificationSync);
        check (delayKnob->getValueText() == "10 ms (limite)", "flanger, atraso 20 ms: texto avisa o corte: '" + delayKnob->getValueText() + "'");
        delayKnob->setValue (6.0, juce::sendNotificationSync);
        check (delayKnob->getValueText() == "6,0 ms", "flanger, atraso 6 ms: sem aviso: '" + delayKnob->getValueText() + "'");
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
        check (delayKnob->getValueText() == "5,0 ms (limite)", "chorus, atraso 2 ms: o DSP usa 5 ms: '" + delayKnob->getValueText() + "'");

        // --- estilos por tipo (wah, chorus) ------------------------------
        check (ui::blockStyle ("wah1").category == Category::eq && ui::categoryName (ui::blockStyle ("wah1").category) == "EQ e filtros", "wah: categoria EQ e filtros (DESIGN.md §3)");
        check (ui::blockStyle ("wah1").subtitle == "Filtro wah" && ui::blockStyle ("chorus2").subtitle == "Chorus e flanger", "subtítulos: wah e chorus");

        // --- menu do + ----------------------------------------------------
        const auto menuItems = [&]
        {
            std::vector<std::pair<juce::String, bool>> items;
            auto menu = view->buildAddMenu();
            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                if (! it.getItem().isSectionHeader && ! it.getItem().isSeparator)
                    items.emplace_back (it.getItem().text, it.getItem().isEnabled);
            return items;
        };
        const auto find = [&] (const juce::String& text) -> const std::pair<juce::String, bool>*
        {
            static std::vector<std::pair<juce::String, bool>> items;
            items = menuItems();
            for (const auto& i : items)
                if (i.first == text)
                    return &i;
            return nullptr;
        };
        const auto items = menuItems();
        check (items.size() == blockTypes().size() && items.size() == 12, "menu do +: 12 tipos (" + juce::String ((int) items.size()) + ")");
        juce::StringArray names;
        for (const auto& i : items)
            names.add (i.first);
        std::cout << "  info  tipos no menu: " << names.joinIntoString (", ").toStdString() << "\n";
        check (names.contains ("Gabinete") && names.contains ("Compressor") && names.contains ("Tremolo"), "nomes vêm do processor (Gabinete, Compressor, ...)");
        check (std::all_of (items.begin(), items.end(), [] (const auto& i) { return i.second || i.first.contains ("máximo"_u); }), "com 1 instância de cada, nenhum tipo desabilitado exceto os esgotados");
        proc.addBlock ("delay");
        proc.addBlock ("delay");   // 2 delays na cadeia (já havia delay1): o 2º addBlock falha
        const auto* exhausted = find ("Delay (máximo de 2)"_u);
        check (exhausted != nullptr && ! exhausted->second, "2 delays: 'Delay (máximo de 2)' desabilitado");
        check (find ("Reverb") != nullptr && find ("Reverb")->second, "outros tipos continuam habilitados");
        proc.removeBlock ("delay2");
        check (find ("Delay") != nullptr && find ("Delay")->second, "removeu um delay: o tipo volta a ficar habilitado");
    }
}

int main (int argc, char** argv)
{
    std::cout << std::unitbuf;
    juce::ScopedJuceInitialiser_GUI gui;
    Theme::reducedMotion() = true;   // sem animacao: estados finais, deterministico

    TimbrexLookAndFeel lnf;
    juce::LookAndFeel::setDefaultLookAndFeel (&lnf);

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

    testBehaviour();
    std::cout << "Imagens\n";
    buildComponentsBoard (dir);
    buildLookAndFeelBoard (dir, lnf);
    buildTokensBoard (dir);
    buildEditorShots (dir);
    testInteractions (dir);

    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    std::cout << (failures == 0 ? "Galeria: tudo certo\n" : "Galeria: " + juce::String (failures) + " falha(s)\n");
    return failures == 0 ? 0 : 1;
}
