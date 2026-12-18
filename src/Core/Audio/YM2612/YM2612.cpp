#include "Core/Audio/YM2612/YM2612.h"
#include "Core/State/StateArchive.h"
#include <ymfm_opn.h>
#include <algorithm>
#include <limits>

namespace R2MEGA::Core
{
    struct YM2612::Chip : ymfm::ymfm_interface
    {
        static constexpr unsigned clocksPerSample = ymfm::ym2612::fm_engine::OPERATORS *
                                                    ymfm::opna_registers::DEFAULT_PRESCALE;
        static constexpr auto inactive = std::numeric_limits<std::uint64_t>::max();

        explicit Chip(YM2612 &owner) : owner(owner) { synth.reset(); }

        void ymfm_set_timer(std::uint32_t timer, std::int32_t duration) override
        {
            timerClocks[timer] = duration < 0 ? inactive : owner.now_ + static_cast<std::uint32_t>(duration);
            updateNextEvent();
        }

        void ymfm_set_busy_end(std::uint32_t clocks) override { busyEnd = owner.now_ + clocks; }
        bool ymfm_is_busy() override { return owner.now_ < busyEnd; }

        void updateNextEvent()
        {
            owner.nextEvent_ = std::min({nextSample, timerClocks[0], timerClocks[1]});
        }

        void processEvents()
        {
            for (unsigned timer = 0; timer < timerClocks.size(); ++timer)
            {
                if (timerClocks[timer] <= owner.now_)
                {
                    timerClocks[timer] = inactive;
                    m_engine->engine_timer_expired(timer);
                }
            }
            if (nextSample == owner.now_)
            {
                ymfm::ym2612::output_data sample;
                synth.generate(&sample, 1, owner.fmVolumes_.data(), owner.dacVolume_);
                // Nível de repouso introduzido pela descontinuidade do DAC do YM2612.
                constexpr int silence = 4 * 128 * 64 / 65;
                owner.output_ = {sample.data[0] - silence, sample.data[1] - silence};
                nextSample += clocksPerSample;
            }
            updateNextEvent();
        }

        YM2612 &owner;
        std::uint64_t busyEnd = 0, nextSample = clocksPerSample;
        std::array<std::uint64_t, 2> timerClocks{inactive, inactive};
        ymfm::ym2612 synth{*this};
    };

    YM2612::YM2612() { reset(); }
    YM2612::~YM2612() = default;

    void YM2612::archiveState(StateArchive &ar)
    {
        ar(address_, registers_, now_, chip_->busyEnd, chip_->nextSample, chip_->timerClocks, output_);
        std::vector<std::uint8_t> data;
        ymfm::ymfm_saved_state writer(data, true);
        chip_->synth.save_restore(writer);
        ar(data);
        if (ar.reading())
        {
            if (address_ >= registers_.size() || chip_->nextSample <= now_)
                throw std::runtime_error("Invalid YM2612 save state.");
            ymfm::ymfm_saved_state reader(data, false);
            chip_->synth.save_restore(reader);
            chip_->updateNextEvent();
        }
    }

    void YM2612::reset()
    {
        // Reinicia também o latch e o DAC, externos ao motor FM.
        now_ = 0;
        output_ = {};
        chip_ = std::make_unique<Chip>(*this);
        chip_->updateNextEvent();
        address_ = 0;
        registers_.fill(0);
    }

    void YM2612::processEvents() { chip_->processEvents(); }
    std::uint8_t YM2612::readPort(unsigned port) const { return chip_->synth.read(port); }

    void YM2612::setAudioControls(const std::array<Common::AudioControl, 6> &fm, const Common::AudioControl &dac)
    {
        for (unsigned channel = 0; channel < fm.size(); ++channel)
            fmVolumes_[channel] = fm[channel].effectiveVolume();
        dacVolume_ = dac.effectiveVolume();
    }

    void YM2612::writePort(unsigned port, std::uint8_t value)
    {
        const unsigned bank = (port >> 1) & 1;
        if (!(port & 1))
            address_ = bank * 256 + value;
        else if (address_ / 256 == bank)
            registers_[address_] = value;
        chip_->synth.write(port, value);
    }
}