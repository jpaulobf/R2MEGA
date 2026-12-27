#include "VDPGPU.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#include <d3dcompiler.h>
#endif

namespace R2MEGA::Systems
{
    using VDP = Core::VideoRaster;
    namespace
    {
        // All offsets are in 32-bit words. Keep the table in regular memory:
        // the mapped transfer buffer is write-only and may be write-combined.
        struct Row
        {
            Uint32 palette, planeA, planeB, dots;
            Uint32 flagsAndCount, scroll;
        };
        static_assert(sizeof(Row) == 24);
        constexpr Uint32 maxUpload = VDP::Height * (sizeof(Row) + sizeof(Uint32) + sizeof(VDP::Palette) +
                                                    sizeof(VDP::Pairs) + VDP::Width * (sizeof(Uint32) + sizeof(VDP::FilterSample) + sizeof(VDP::SpriteOverlap)));

        Uint32 packFrame(void *mapped, const VDP &raster, unsigned width, bool filtered)
        {
            Row table[VDP::Height]{};
            Uint32 bytes = sizeof(table);
            const auto append = [&](const void *data, Uint32 size)
            {
                const Uint32 offset = bytes / 4;
                std::memcpy(static_cast<Uint8 *>(mapped) + bytes, data, size);
                bytes += size;
                return offset;
            };

            // The resolve shader reads the optional overlap buffer after the row table.
            if (raster.spriteTransparencyReady)
            {
                append(raster.overlapRows.data(), sizeof(raster.overlapRows));
                if (!raster.overlaps.empty())
                    append(raster.overlaps.data(), Uint32(raster.overlaps.size() * sizeof(VDP::SpriteOverlap)));
            }

            // Reuse only data already written for this dispatch, never a previous
            // frame: SDL may cycle both the staging and the storage buffer.
            const VDP::Line *previous = nullptr;
            const Uint32 planeBytes = (width / 16 + 1) * sizeof(VDP::Pair);
            for (unsigned y = 0; y < VDP::Height; ++y)
            {
                const auto &line = raster.lines[y];
                auto &row = table[y];
                const unsigned count = std::min(width, line.count);
                if (count)
                {
                    const auto store = [&](const void *data, const void *prior, Uint32 offset, Uint32 size)
                    {
                        return prior && !std::memcmp(data, prior, size) ? offset : append(data, size);
                    };
                    const auto &prev = table[y ? y - 1 : 0];
                    row.palette = store(line.palette.data(), previous ? previous->palette.data() : nullptr,
                                        prev.palette, sizeof(line.palette));
                    row.planeA = store(line.pairs[0].data(), previous ? previous->pairs[0].data() : nullptr,
                                       prev.planeA, planeBytes);
                    row.planeB = store(line.pairs[1].data(), previous ? previous->pairs[1].data() : nullptr,
                                       prev.planeB, planeBytes);
                    row.flagsAndCount = line.flags | (count << 19);
                }
                row.scroll = line.scroll[0] | (Uint32(line.scroll[1]) << 16);
                // A partial line has a word-aligned prefix of packed dots followed
                // immediately by the remaining CPU pixels. Never share that suffix.
                const bool share = count == width && previous && previous->count >= width &&
                                   !std::memcmp(line.dots.data(), previous->dots.data(), width);
                row.dots = share ? table[y - 1].dots : append(line.dots.data(), (count + 3u) & ~3u);
                if (count < width)
                {
                    append(raster.fallback[y].data() + count, (width - count) * sizeof(Uint32));
                    if (filtered && !raster.suffix.empty())
                    {
                        row.flagsAndCount |= 1u << 31;
                        append(raster.suffix.data() + y * VDP::Width + count, (width - count) * sizeof(VDP::FilterSample));
                    }
                }
                previous = count ? &line : nullptr;
            }
            std::memcpy(mapped, table, sizeof(table));
            return bytes;
        }
    }

    VDPGPU::~VDPGPU()
    {
        if (!device_)
            return;
        for (auto *target : {&full_, &narrow_})
        {
            if (target->view)
                SDL_DestroyTexture(target->view);
            if (target->output)
                SDL_ReleaseGPUTexture(device_, target->output);
        }
        if (upload_)
            SDL_ReleaseGPUTransferBuffer(device_, upload_);
        if (download_)
            SDL_ReleaseGPUTransferBuffer(device_, download_);
        if (input_)
            SDL_ReleaseGPUBuffer(device_, input_);
        if (work_)
            SDL_ReleaseGPUBuffer(device_, work_);
        for (auto *filter : filters_)
            if (filter)
                SDL_ReleaseGPUComputePipeline(device_, filter);
        if (pipeline_)
            SDL_ReleaseGPUComputePipeline(device_, pipeline_);
        if (ownsDevice_)
            SDL_DestroyGPUDevice(device_);
    }

    bool VDPGPU::prepareFilters(unsigned effects)
    {
        if (!work_)
        {
            // 20 word planes, indexed by slot in filters.hlsl.
            SDL_GPUBufferCreateInfo info{SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ | SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_WRITE,
                                         20 * VDP::Width * VDP::Height * 4, 0};
            work_ = SDL_CreateGPUBuffer(device_, &info);
            if (!work_)
                return false;
        }
        for (unsigned i = 0; i < StageCount; ++i)
        {
            if ((i == Smooth && !(effects & 1)) || (i >= Detect && i <= Gradient && !(effects & 2)))
                continue;
            if (!filters_[i])
                filters_[i] = createPipeline(static_cast<Stage>(i));
            if (!filters_[i])
                return false;
        }
        return true;
    }

    SDL_GPUComputePipeline *VDPGPU::createPipeline(Stage stage)
    {
#ifdef _WIN32
        constexpr const char *names[] = {"decode", "smoothRows", "detect", "edges", "gradient", "resolve", "main"};
        const auto *entrypoint = names[stage];
        const bool storage = stage < Resolve;
        const bool rows = rowPass(stage);
        const auto group = groupSize(stage);
        static constexpr char shader[] =
#include "MegaDriveShader.inc"
            ;
        ID3DBlob *code = nullptr, *errors = nullptr;
        const D3D_SHADER_MACRO macros[] = {{"WORK_PASS", "1"}, {nullptr, nullptr}};
        const auto hr = D3DCompile(shader, sizeof(shader) - 1, "megadrive.hlsl", storage ? macros : nullptr, nullptr,
                                   entrypoint, "cs_5_1", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
        if (errors)
        {
            std::fprintf(stderr, "VDPGPU: %s\n", static_cast<char *>(errors->GetBufferPointer()));
            errors->Release();
        }
        if (FAILED(hr))
        {
            SDL_SetError("Unable to compile VDP compute shader");
            return nullptr;
        }
        SDL_GPUComputePipelineCreateInfo info{};
        info.code = static_cast<const Uint8 *>(code->GetBufferPointer());
        info.code_size = code->GetBufferSize();
        info.entrypoint = entrypoint;
        info.format = SDL_GPU_SHADERFORMAT_DXBC;
        info.num_readonly_storage_buffers = stage == Resolve ? 2 : 1;
        info.num_readwrite_storage_textures = !storage;
        info.num_readwrite_storage_buffers = storage;
        info.num_uniform_buffers = 1;
        info.threadcount_x = rows ? 32 : group;
        info.threadcount_y = rows ? 1 : group;
        info.threadcount_z = 1;
        auto *pipeline = SDL_CreateGPUComputePipeline(device_, &info);
        code->Release();
        return pipeline;
#else
        return nullptr;
#endif
    }

    bool VDPGPU::initialize(SDL_Renderer *renderer)
    {
        if (attempted_)
            return ready_;
        attempted_ = true;
#ifdef _WIN32
        ownsDevice_ = !renderer;
        device_ = renderer ? SDL_GetGPURendererDevice(renderer)
                           : SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_DXBC, false, "direct3d12");
        if (!device_)
            return false;
        pipeline_ = createPipeline();
        if (!pipeline_)
            return false;
        const SDL_GPUBufferCreateInfo in{SDL_GPU_BUFFERUSAGE_COMPUTE_STORAGE_READ, maxUpload, 0};
        const SDL_GPUTransferBufferCreateInfo up{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, in.size, 0};
        const SDL_GPUTransferBufferCreateInfo down{SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, VDP::Width * VDP::Height * 4, 0};
        input_ = SDL_CreateGPUBuffer(device_, &in);
        upload_ = SDL_CreateGPUTransferBuffer(device_, &up);
        renderer_ = renderer;
        if (!renderer)
            download_ = SDL_CreateGPUTransferBuffer(device_, &down);
        ready_ = input_ && upload_ && (renderer || download_);
        return ready_;
#else
        return SDL_SetError("VDPGPU prototype requires DXBC and D3D12");
#endif
    }

    bool VDPGPU::createTarget(Target &target)
    {
        SDL_GPUTextureCreateInfo out{};
        out.type = SDL_GPU_TEXTURETYPE_2D;
        out.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        out.usage = SDL_GPU_TEXTUREUSAGE_COMPUTE_STORAGE_WRITE | SDL_GPU_TEXTUREUSAGE_SAMPLER;
        out.width = target.width;
        out.height = target.height;
        out.layer_count_or_depth = out.num_levels = 1;
        target.output = SDL_CreateGPUTexture(device_, &out);
        if (!target.output)
            return false;
        std::printf("VDPGPU: %s, %ux%u, %s\n", SDL_GetGPUDeviceDriver(device_), target.width, target.height,
                    renderer_ ? "direct texture" : "CPU comparison enabled");
        if (renderer_)
        {
            const auto props = SDL_CreateProperties();
            if (!props)
                return false;
            if (SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_RGBA32) &&
                SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, target.width) &&
                SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, target.height) &&
                SDL_SetPointerProperty(props, SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, target.output))
                target.view = SDL_CreateTextureWithProperties(renderer_, props);
            SDL_DestroyProperties(props);
            return target.view != nullptr;
        }
        return true;
    }

    bool VDPGPU::dispatch(const Core::VideoRaster &raster, const std::uint32_t *rgba, GPUDisplay display,
                          const std::function<void()> &releaseRaster)
    {
        if (display.width != 320 && display.width != 256)
            return SDL_SetError("Invalid Mega Drive width");
        auto &target = targetFor(display);
        if (!target.output && !createTarget(target))
            return false;
        const Uint32 effects = unsigned(display.smooth) | (unsigned(raster.transparencyReady) << 1) |
                               (unsigned(raster.spriteTransparencyReady) << 2);
        if (effects && !prepareFilters(effects))
            return false;
        auto *mapped = SDL_MapGPUTransferBuffer(device_, upload_, true);
        if (!mapped)
            return false;
        const Uint32 bytes = packFrame(mapped, raster, display.width, effects != 0);
        SDL_UnmapGPUTransferBuffer(device_, upload_);
        if (releaseRaster)
            releaseRaster(); // From here on, only the SDL-owned copy is safe to use.
        auto *cmd = SDL_AcquireGPUCommandBuffer(device_);
        if (!cmd)
            return false;
        const SDL_GPUTransferBufferLocation src{upload_, 0};
        const SDL_GPUBufferRegion in{input_, 0, bytes};
        auto *copy = SDL_BeginGPUCopyPass(cmd);
        SDL_UploadToGPUBuffer(copy, &src, &in, true);
        uploadedBytes_ += bytes;
        SDL_EndGPUCopyPass(copy);

        const Uint32 level = display.scanlineLevel ? std::clamp(display.scanlineLevel, 5u, 25u) : 0;
        Uint32 params[] = {100u - level, display.width, effects, 0};
        const auto compute = [&](Stage stage, unsigned planes)
        {
            const bool rows = rowPass(stage);
            SDL_GPUStorageBufferReadWriteBinding scratch{};
            scratch.buffer = work_;
            auto *pass = SDL_BeginGPUComputePass(cmd, nullptr, 0, &scratch, 1);
            SDL_BindGPUComputePipeline(pass, filters_[stage]);
            SDL_BindGPUComputeStorageBuffers(pass, 0, &input_, 1);
            SDL_PushGPUComputeUniformData(cmd, 0, params, sizeof(params));
            const unsigned group = groupSize(stage);
            SDL_DispatchGPUCompute(pass, rows ? target.height / 32 : target.width / group,
                                   rows ? 1 : target.height / group, planes);
            SDL_EndGPUComputePass(pass);
        };
        if (effects)
            compute(Decode, 1);
        if (effects & 1)
            compute(Smooth, 1);
        if (effects & 2)
        {
            compute(Detect, 2);
            compute(Edges, 2);
            // Resolve overlapping gradients by seed order before writing their colors.
            compute(Gradient, 2);
            params[3] = 1;
            compute(Gradient, 2);
        }
        SDL_GPUStorageTextureReadWriteBinding binding{};
        binding.texture = target.output;
        auto *pass = SDL_BeginGPUComputePass(cmd, &binding, 1, nullptr, 0);
        SDL_BindGPUComputePipeline(pass, effects ? filters_[Resolve] : pipeline_);
        SDL_GPUBuffer *buffers[] = {input_, work_};
        SDL_BindGPUComputeStorageBuffers(pass, 0, buffers, effects ? 2 : 1);
        SDL_PushGPUComputeUniformData(cmd, 0, params, sizeof(params));
        SDL_DispatchGPUCompute(pass, target.width / 16, target.height / 16, 1);
        SDL_EndGPUComputePass(pass);
        // A janela amostra a própria textura na fila do mesmo dispositivo SDL.
        if (!rgba)
        {
            if (!SDL_SubmitGPUCommandBuffer(cmd))
                return false;
            ++frames_;
            return true;
        }
        // Somente o verificador precisa ler os pixels de volta.
        const SDL_GPUTextureRegion out{target.output, 0, 0, 0, 0, 0, target.width, target.height, 1};
        const SDL_GPUTextureTransferInfo dst{download_, 0, VDP::Width, target.height};
        copy = SDL_BeginGPUCopyPass(cmd);
        SDL_DownloadFromGPUTexture(copy, &out, &dst);
        SDL_EndGPUCopyPass(copy);
        auto *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
        if (!fence)
            return false;
        const bool ok = SDL_WaitForGPUFences(device_, true, &fence, 1);
        SDL_ReleaseGPUFence(device_, fence);
        if (!ok)
            return false;
        auto *result = static_cast<Uint8 *>(SDL_MapGPUTransferBuffer(device_, download_, false));
        if (!result)
            return false;
        ++frames_;
        for (unsigned y = 0; y < target.height; ++y)
            for (unsigned x = 0; x < target.width; ++x)
            {
                const auto i = y * VDP::Width + x;
                const auto *c = result + i * 4;
                const Uint32 actual = (Uint32(c[3]) << 24) | (c[0] << 16) | (c[1] << 8) | c[2];
                if (actual != rgba[i] && !mismatches_++)
                    std::fprintf(stderr, "Frame %llu x=%u y=%u GPU=%08x CPU=%08x\n",
                                 static_cast<unsigned long long>(frames_), x, y, actual, rgba[i]);
            }
        SDL_UnmapGPUTransferBuffer(device_, download_);
        return true;
    }

    SDL_Texture *VDPGPU::present(const Core::VideoRaster &raster, GPUDisplay display,
                                 const std::function<void()> &releaseRaster)
    {
        if (!ready_ || !renderer_)
            return nullptr;
        if (dispatch(raster, nullptr, display, releaseRaster))
            return targetFor(display).view;
        ready_ = false;
        std::fprintf(stderr, "VDPGPU: %s. Using CPU.\n", SDL_GetError());
        return nullptr;
    }
}