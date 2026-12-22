#pragma once
#include "Core/VDP/VideoRaster.h"
#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_render.h>
#include <functional>

namespace R2MEGA::Systems
{
    struct GPUDisplay
    {
        unsigned width = 320;
        unsigned scanlineLevel = 0;
        bool smooth = false;
    };

    class VDPGPU final
    {
    public:
        VDPGPU() = default;
        VDPGPU(const VDPGPU &) = delete;
        VDPGPU &operator=(const VDPGPU &) = delete;
        ~VDPGPU();
        bool initialize(SDL_Renderer *renderer = nullptr);
        // releaseRaster may start the next emulation job as soon as the last
        // read of raster is complete, before submission and post-processing.
        SDL_Texture *present(const Core::VideoRaster &raster, GPUDisplay display,
                             const std::function<void()> &releaseRaster);
        bool submit(const Core::VideoRaster &raster, GPUDisplay display)
        {
            return ready_ && dispatch(raster, nullptr, display);
        }
        bool waitIdle() const { return ready_ && SDL_WaitForGPUIdle(device_); }
        bool verify(const Core::VideoRaster &raster, const std::uint32_t *reference, GPUDisplay display = {})
        {
            return ready_ && download_ && reference && dispatch(raster, reference, display);
        }
        bool ready() const { return ready_; }
        std::uint64_t uploadedBytes() const { return uploadedBytes_; }
        std::uint64_t frames() const { return frames_; }
        std::uint64_t mismatches() const { return mismatches_; }

    private:
        bool dispatch(const Core::VideoRaster &raster, const std::uint32_t *rgba, GPUDisplay display,
                      const std::function<void()> &releaseRaster = {});
        SDL_GPUDevice *device_ = nullptr;
        SDL_GPUComputePipeline *pipeline_ = nullptr;
        enum Stage
        {
            Decode,
            Smooth,
            Detect,
            Edges,
            Gradient,
            Resolve,
            StageCount,
            Main = StageCount
        };
        SDL_GPUComputePipeline *filters_[StageCount]{};
        SDL_GPUBuffer *work_ = nullptr;
        bool prepareFilters(unsigned effects);
        static constexpr unsigned groupSize(Stage stage) { return stage == Gradient ? 8 : 16; }
        static constexpr bool rowPass(Stage stage) { return stage == Smooth || stage == Edges; }
        SDL_GPUComputePipeline *createPipeline(Stage stage = Main);
        SDL_GPUBuffer *input_ = nullptr;
        struct Target
        {
            unsigned width, height;
            SDL_GPUTexture *output = nullptr;
            SDL_Texture *view = nullptr;
        };
        bool createTarget(Target &target);
        Target full_{Core::VideoRaster::Width, Core::VideoRaster::Height};
        Target narrow_{256, Core::VideoRaster::Height};
        Target &targetFor(GPUDisplay display) { return display.width == 256 ? narrow_ : full_; }
        SDL_Renderer *renderer_ = nullptr;
        bool ownsDevice_ = false;
        SDL_GPUTransferBuffer *upload_ = nullptr, *download_ = nullptr;
        bool attempted_ = false, ready_ = false;
        std::uint64_t frames_ = 0, mismatches_ = 0, uploadedBytes_ = 0;
    };
}