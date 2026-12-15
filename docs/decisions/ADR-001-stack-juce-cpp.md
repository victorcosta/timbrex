# ADR-001: C++20 + JUCE 8 + NeuralAmpModelerCore

- Status: accepted
- Data: 2026-12-15
- Aprovação: usuário (conversa de criação do projeto)

## Contexto
O Timbrex precisa rodar capturas NAM em tempo real, sair como app standalone e plugin (VST3/AU) em macOS, Windows e Linux, e ter uma interface bem cuidada.

## Opções consideradas
1. **C++ + JUCE + NeuralAmpModelerCore**: biblioteca NAM oficial, formatos de plugin e standalone prontos, UI completa, ecossistema grande.
2. **Rust + nih-plug + port do NAM**: segurança de memória; sem AU, standalone mais limitado, UI mais crua, port do NAM chega depois do oficial.
3. **Web/Electron com áudio nativo**: UI fácil, mas latência e integração com hosts ruins.

## Decisão
Opção 1. O desempenho de C++ e Rust é equivalente para DSP; o que decide é a maturidade do JUCE e o NAM oficial em C++.

## Consequências
- O licenciamento segue o JUCE (ver ADR-003).
- A segurança em tempo real depende de regras e revisão (`docs/ARCHITECTURE.md` §3).

## Plano de reversão
Os blocos de DSP ficam isolados em `Source/dsp/` sem dependência de UI, o que facilita portar se um dia fizer sentido.
