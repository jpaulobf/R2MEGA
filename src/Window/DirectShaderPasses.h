// Private SDL GPU backend for the Windows preset compiler.
#pragma once
#include "ShaderPreset.h"
#include <SDL3/SDL.h>
#include <stdexcept>

namespace R2MEGA::Window
{
    class DirectShaderPasses
    {
        SDL_Renderer *renderer;
        SDL_GPUDevice *device;
        SDL_GPUSampler *nearest = nullptr, *linear = nullptr;
        SDL_GPUTexture *lookup = nullptr, *encoded = nullptr;
        SDL_Texture *view = nullptr;
        struct Stage
        {
            SDL_GPUGraphicsPipeline *pipeline = nullptr;
            SDL_GPUTexture *target = nullptr;
            SDL_GPUTextureFormat format;
            unsigned distance;
            bool linear;
        };
        std::vector<Stage> stages;
        std::vector<ShaderPassSize> sizes;
        ShaderPassSize cached{};

        template <class T>
        static T checked(T value)
        {
            if (!value)
                throw std::runtime_error(SDL_GetError());
            return value;
        }

        SDL_GPUTexture *texture(ShaderPassSize size, SDL_GPUTextureFormat format)
        {
            SDL_GPUTextureCreateInfo info{};
            info.type = SDL_GPU_TEXTURETYPE_2D;
            info.format = format;
            info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
            info.width = size.width;
            info.height = size.height;
            info.layer_count_or_depth = info.num_levels = 1;
            return checked(SDL_CreateGPUTexture(device, &info));
        }

        void releaseTargets()
        {
            if (view)
                SDL_DestroyTexture(view);
            view = nullptr;
            if (encoded)
                SDL_ReleaseGPUTexture(device, encoded);
            encoded = nullptr;
            for (auto &stage : stages)
            {
                if (stage.target)
                    SDL_ReleaseGPUTexture(device, stage.target);
                stage.target = nullptr;
            }
        }

        void resize(ShaderPassSize viewport)
        {
            releaseTargets();
            for (size_t i = 0; i < stages.size(); ++i)
                stages[i].target = texture(sizes[i], stages[i].format);
            // Preserve Hyllian's encoded sRGB bytes when SDL samples the final image.
            if (stages.back().format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB)
                encoded = texture(viewport, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            auto props = checked(SDL_CreateProperties());
            if (SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_RGBA32) &&
                SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, viewport.width) &&
                SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, viewport.height) &&
                SDL_SetPointerProperty(props, SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER, encoded ? encoded : stages.back().target))
                view = SDL_CreateTextureWithProperties(renderer, props);
            SDL_DestroyProperties(props);
            checked(view);
            checked(SDL_SetTextureBlendMode(view, SDL_BLENDMODE_NONE));
        }

    public:
        explicit DirectShaderPasses(SDL_Renderer *r) : renderer(r), device(checked(SDL_GetGPURendererDevice(r))) {}
        DirectShaderPasses(const DirectShaderPasses &) = delete;
        DirectShaderPasses &operator=(const DirectShaderPasses &) = delete;
        ~DirectShaderPasses()
        {
            releaseTargets();
            for (auto &stage : stages)
                if (stage.pipeline)
                    SDL_ReleaseGPUGraphicsPipeline(device, stage.pipeline);
            if (nearest)
                SDL_ReleaseGPUSampler(device, nearest);
            if (linear)
                SDL_ReleaseGPUSampler(device, linear);
            if (lookup)
                SDL_ReleaseGPUTexture(device, lookup);
        }

        void prepare(size_t count)
        {
            stages.reserve(count);
            SDL_GPUSamplerCreateInfo info{};
            info.address_mode_u = info.address_mode_v = info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
            nearest = checked(SDL_CreateGPUSampler(device, &info));
            info.min_filter = info.mag_filter = SDL_GPU_FILTER_LINEAR;
            linear = checked(SDL_CreateGPUSampler(device, &info));
        }

        void uploadLookup(int width, int height, const std::vector<uint8_t> &rgba)
        {
            lookup = texture({width, height}, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
            SDL_GPUTransferBufferCreateInfo info{SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, Uint32(rgba.size()), 0};
            auto *buffer = checked(SDL_CreateGPUTransferBuffer(device, &info));
            auto *data = SDL_MapGPUTransferBuffer(device, buffer, false);
            if (data)
            {
                SDL_memcpy(data, rgba.data(), rgba.size());
                SDL_UnmapGPUTransferBuffer(device, buffer);
            }
            auto *cmd = data ? SDL_AcquireGPUCommandBuffer(device) : nullptr;
            if (cmd)
            {
                auto *pass = SDL_BeginGPUCopyPass(cmd);
                SDL_GPUTextureTransferInfo src{buffer, 0, Uint32(width), Uint32(height)};
                SDL_GPUTextureRegion dst{lookup, 0, 0, 0, 0, 0, Uint32(width), Uint32(height), 1};
                SDL_UploadToGPUTexture(pass, &src, &dst, false);
                SDL_EndGPUCopyPass(pass);
            }
            SDL_ReleaseGPUTransferBuffer(device, buffer);
            checked(cmd && SDL_SubmitGPUCommandBuffer(cmd));
        }

        void add(const ShaderPass &pass, bool final, unsigned distance, bool point,
                 const void *vs, size_t vsSize, const void *ps, size_t psSize)
        {
            if (distance > stages.size() + 1)
                throw std::runtime_error("Previous shader pass unavailable");
            SDL_GPUShaderCreateInfo shader{};
            shader.format = SDL_GPU_SHADERFORMAT_DXBC;
            shader.num_uniform_buffers = 2;
            shader.stage = SDL_GPU_SHADERSTAGE_VERTEX;
            shader.entrypoint = "quad";
            shader.code = static_cast<const Uint8 *>(vs);
            shader.code_size = vsSize;
            SDL_GPUGraphicsPipelineCreateInfo info{};
            info.vertex_shader = checked(SDL_CreateGPUShader(device, &shader));
            shader.stage = SDL_GPU_SHADERSTAGE_FRAGMENT;
            shader.entrypoint = "main_fragment";
            shader.code = static_cast<const Uint8 *>(ps);
            shader.code_size = psSize;
            shader.num_samplers = 2;
            info.fragment_shader = SDL_CreateGPUShader(device, &shader);
            info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP;
            SDL_GPUColorTargetDescription color{};
            color.format = pass.floatingPoint ? SDL_GPU_TEXTUREFORMAT_R32G32B32A32_FLOAT
                           : pass.srgb        ? SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM_SRGB
                                              : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
            // Keep intermediate alpha for ScaleFX. The final image is opaque.
            color.blend_state.enable_color_write_mask = final;
            color.blend_state.color_write_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
            info.target_info.num_color_targets = 1;
            info.target_info.color_target_descriptions = &color;
            auto *pipeline = info.fragment_shader ? SDL_CreateGPUGraphicsPipeline(device, &info) : nullptr;
            SDL_ReleaseGPUShader(device, info.vertex_shader);
            if (info.fragment_shader)
                SDL_ReleaseGPUShader(device, info.fragment_shader);
            stages.push_back({checked(pipeline), nullptr, color.format, distance, pass.linear && !point});
        }

        SDL_Texture *render(SDL_Texture *input, ShaderPassSize viewport, const std::vector<ShaderPass> &passes, uint64_t frame)
        {
            auto *original = checked(static_cast<SDL_GPUTexture *>(SDL_GetPointerProperty(
                SDL_GetTextureProperties(input), SDL_PROP_TEXTURE_GPU_TEXTURE_POINTER, nullptr)));
            const ShaderPassSize source{input->w, input->h};
            if (!view || view->w != viewport.width || view->h != viewport.height ||
                source.width != cached.width || source.height != cached.height)
            {
                std::string error;
                if (!planShaderPasses(passes, source, viewport, sizes, error))
                    throw std::runtime_error(error);
                if (sizes.back().width != viewport.width || sizes.back().height != viewport.height || passes.back().floatingPoint)
                    throw std::runtime_error("Invalid final shader target");
                resize(viewport);
                cached = source;
            }
            auto *cmd = checked(SDL_AcquireGPUCommandBuffer(device));
            for (size_t i = 0; i < stages.size(); ++i)
            {
                const auto &stage = stages[i];
                auto prev = i ? sizes[i - 1] : source;
                const bool orig = !stage.distance || stage.distance == i + 1;
                auto other = orig ? source : sizes[i - stage.distance];
                const auto mod = passes[i].frameCountMod;
                const float uniforms[] = {float(prev.width), float(prev.height), float(prev.width), float(prev.height),
                                          float(sizes[i].width), float(sizes[i].height), float(mod ? frame % mod : frame), 1, 0, 0, 0, 0};
                const float previous[] = {float(other.width), float(other.height), 0, 0};
                SDL_PushGPUVertexUniformData(cmd, 0, uniforms, sizeof uniforms);
                SDL_PushGPUFragmentUniformData(cmd, 0, uniforms, sizeof uniforms);
                SDL_PushGPUVertexUniformData(cmd, 1, previous, sizeof previous);
                SDL_PushGPUFragmentUniformData(cmd, 1, previous, sizeof previous);
                SDL_GPUColorTargetInfo target{};
                target.texture = stage.target;
                target.clear_color.a = 1;
                target.load_op = i + 1 == stages.size() ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_DONT_CARE;
                target.store_op = SDL_GPU_STOREOP_STORE;
                auto *pass = SDL_BeginGPURenderPass(cmd, &target, 1, nullptr);
                SDL_BindGPUGraphicsPipeline(pass, stage.pipeline);
                auto *sampler = stage.linear ? linear : nearest;
                SDL_GPUTextureSamplerBinding bindings[] = {
                    {i ? stages[i - 1].target : original, sampler},
                    {lookup ? lookup : orig ? original
                                            : stages[i - stage.distance].target,
                     lookup ? nearest : sampler}};
                SDL_BindGPUFragmentSamplers(pass, 0, bindings, 2);
                SDL_DrawGPUPrimitives(pass, 4, 1, 0, 0);
                SDL_EndGPURenderPass(pass);
            }
            if (encoded)
            {
                auto *copy = SDL_BeginGPUCopyPass(cmd);
                SDL_GPUTextureLocation from{stages.back().target, 0, 0, 0, 0, 0}, to{encoded, 0, 0, 0, 0, 0};
                SDL_CopyGPUTextureToTexture(copy, &from, &to, viewport.width, viewport.height, 1, false);
                SDL_EndGPUCopyPass(copy);
            }
            checked(SDL_SubmitGPUCommandBuffer(cmd));
            return view;
        }
    };
}