#include "Core/Scheduler/Scheduler.h"
#include <algorithm>

namespace R2MEGA::Core
{
    void Scheduler::reset()
    {
        masterCycles_ = 0;
        m68kPhase_ = 0;
        fixedPhase_ = 0;
    }

    void Scheduler::setM68KClockPercent(unsigned percent)
    {
        if (m68kClockPercent_ == normalClockPercent)
            m68kPhase_ = (fixedPhase_ % M68KDivider) * normalClockPercent;
        m68kClockPercent_ = std::clamp(percent, normalClockPercent, 200u);
    }

    bool Scheduler::clock()
    {
        return clockTarget(target_);
    }

    void Scheduler::advance(std::uint64_t masterCycles)
    {
        while (masterCycles-- != 0)
            clock();
    }
}