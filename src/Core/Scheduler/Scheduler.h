#pragma once

#include <array>
#include <cstdint>
#include <numeric>

namespace R2MEGA::Core
{
    class StateArchive;

    // Receptor dos ciclos derivados. Cada chamada representa um ciclo, não uma instrução.
    class SchedulerTarget
    {
    public:
        virtual ~SchedulerTarget() = default;
        virtual void clockVDP() = 0;
        virtual void clockYM2612() = 0;
        virtual void clockM68K() = 0;
        virtual void clockZ80() = 0;
    };

    // Distribui ciclos inteiros a partir do clock mestre, sem usar tempo de parede.
    class Scheduler
    {
    public:
        static constexpr unsigned MasterClock = 53693175;
        static constexpr unsigned M68KDivider = 7;
        static constexpr unsigned Z80Divider = 15;

        // O receptor deve permanecer válido durante toda a vida do scheduler.
        explicit Scheduler(SchedulerTarget &target) : target_(target) {}
        Scheduler(const Scheduler &) = delete;
        Scheduler &operator=(const Scheduler &) = delete;

        // Reinicia apenas a fase e a contagem do scheduler, sem reiniciar os componentes.
        void reset();
        void setM68KClockPercent(unsigned percent);
        // Avança um ciclo mestre e indica a borda do 68000. A ordem é VDP, YM2612, 68000 e Z80.
        bool clock();
        void advance(std::uint64_t masterCycles);
        std::uint64_t masterCycles() const { return masterCycles_; }

    private:
        friend class Board;
        void archiveState(StateArchive &ar);

        static constexpr unsigned normalClockPercent = 100;
        static constexpr unsigned m68kPhasePeriod = M68KDivider * normalClockPercent;
        static constexpr unsigned fixedClockPeriod = M68KDivider * Z80Divider;
        static_assert(std::gcd(M68KDivider, Z80Divider) == 1 && fixedClockPeriod <= 256);

        struct FixedTick
        {
            std::uint8_t nextPhase;
            bool ym2612, z80;
        };
        // Os divisores 7 e 15 coincidem a cada 105 ciclos mestres.
        inline static constexpr auto fixedTicks = []
        {
            std::array<FixedTick, fixedClockPeriod> ticks{};
            for (unsigned phase = 0; phase < fixedClockPeriod; ++phase)
            {
                const auto cycle = phase + 1;
                ticks[phase] = {static_cast<std::uint8_t>(cycle % fixedClockPeriod),
                                cycle % M68KDivider == 0, cycle % Z80Divider == 0};
            }
            return ticks;
        }();

        struct FixedEdge
        {
            std::uint8_t cycles;
            FixedTick tick;
        };
        inline static constexpr auto fixedEdges = []
        {
            std::array<FixedEdge, fixedClockPeriod> edges{};
            for (unsigned phase = 0; phase < fixedClockPeriod; ++phase)
            {
                unsigned cycles = 1;
                auto tick = fixedTicks[phase];
                while (!tick.ym2612 && !tick.z80)
                {
                    ++cycles;
                    tick = fixedTicks[tick.nextPhase];
                }
                edges[phase] = {static_cast<std::uint8_t>(cycles), tick};
            }
            return edges;
        }();

        // Limita o lote à primeira borda fracionária do 68000. Se ela ocorrer
        // antes da próxima borda fixa, nem o YM2612 nem a Z80 recebem clock.
        FixedEdge overclockedEdge() const
        {
            const auto edge = fixedEdges[fixedPhase_];
            const unsigned cycles = 1 + (m68kPhasePeriod - 1 - m68kPhase_) / m68kClockPercent_;
            if (cycles >= edge.cycles)
                return edge;
            // A fase só volta a zero numa borda fixa.
            return {static_cast<std::uint8_t>(cycles), fixedTicks[fixedPhase_ + cycles - 1]};
        }

        // O intervalo termina no máximo na primeira borda do 68000.
        bool advanceM68KPhase(unsigned cycles)
        {
            m68kPhase_ += cycles * m68kClockPercent_;
            if (m68kPhase_ < m68kPhasePeriod)
                return false;
            m68kPhase_ -= m68kPhasePeriod;
            return true;
        }

        // A placa usa seu tipo concreto para despachar os ciclos sem chamadas virtuais.
        template <typename Target>
        bool clockTarget(Target &target)
        {
            ++masterCycles_;
            const auto tick = fixedTicks[fixedPhase_];
            fixedPhase_ = tick.nextPhase;

            // No clock padrão, o 68000 e o YM2612 usam a mesma borda.
            bool m68k = tick.ym2612;
            if (m68kClockPercent_ != normalClockPercent)
                m68k = advanceM68KPhase(1);

            target.clockVDP();
            clockChips(target, tick, m68k);
            return m68k;
        }

        template <typename Target>
        static void clockChips(Target &target, FixedTick tick, bool m68k)
        {
            if (tick.ym2612)
                target.clockYM2612();
            if (m68k)
                target.clockM68K();
            if (tick.z80)
                target.clockZ80();
        }

        SchedulerTarget &target_;
        std::uint64_t masterCycles_ = 0;
        unsigned m68kPhase_ = 0; // Fase fracionária usada com overclock.
        unsigned m68kClockPercent_ = normalClockPercent;
        unsigned fixedPhase_ = 0;
    };
}