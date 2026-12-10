#include "Core/Scheduler/Scheduler.h"
#include <algorithm>

namespace R2MEGA::Core
{
    void Scheduler::reset()
    {
        masterCycles_ = 0;
        m68kPhase_ = 0;
        ym2612Phase_ = 0;
        z80Phase_ = 0;
    }

    void Scheduler::setM68KClockPercent(unsigned percent)
    {
        m68kClockPercent_ = std::clamp(percent, normalClockPercent, 200u);
        if (m68kClockPercent_ == normalClockPercent)
            m68kPhase_ = ym2612Phase_ * normalClockPercent;
    }

    bool Scheduler::clock()
    {
        ++masterCycles_;
        // Soma centésimos de um ciclo mestre para manter o multiplicador fracionário.
        m68kPhase_ += m68kClockPercent_;
        const bool m68k = m68kPhase_ >= m68kPhasePeriod;
        const bool ym2612 = ++ym2612Phase_ == M68KDivider;
        const bool z80 = ++z80Phase_ == Z80Divider;
        if (m68k)
            m68kPhase_ -= m68kPhasePeriod;
        if (ym2612)
            ym2612Phase_ = 0;
        if (z80)
            z80Phase_ = 0;

        target_.clockVDP();
        if (ym2612)
            target_.clockYM2612();
        if (m68k)
            target_.clockM68K();
        if (z80)
            target_.clockZ80();
        return m68k;
    }

    void Scheduler::advance(std::uint64_t masterCycles)
    {
        while (masterCycles-- != 0)
            clock();
    }
}