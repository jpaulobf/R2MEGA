#pragma once

#include <cstdint>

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
        void archiveState(StateArchive &ar, unsigned version);

        static constexpr unsigned normalClockPercent = 100;
        static constexpr unsigned m68kPhasePeriod = M68KDivider * normalClockPercent;

        SchedulerTarget &target_;
        std::uint64_t masterCycles_ = 0;
        unsigned m68kPhase_ = 0;
        unsigned m68kClockPercent_ = normalClockPercent;
        unsigned ym2612Phase_ = 0;
        unsigned z80Phase_ = 0;
    };
}