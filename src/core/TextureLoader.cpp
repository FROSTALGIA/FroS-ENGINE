#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#include <cstring>

#include "core/TextureLoader.h"
#include "core/Logger.h"
#include "core/Config.h"
#include "core/VFS.h"

using namespace Diligent;

RefCntAutoPtr<ITexture> LoadTextureFromFile(IRenderDevice* device, const std::string& path) {
    std::vector<uint8_t> bytes;
    if (!VFS::Get().ReadBytes(path, bytes)) {
        FROS_LOG_WARN("TextureLoader: '%s' not found in VFS", path.c_str());
        return {};
    }

    int w = 0, h = 0, comp = 0;
    unsigned char* data = stbi_load_from_memory(
        bytes.data(), (int)bytes.size(), &w, &h, &comp, 4);
    if (!data) {
        FROS_LOG_WARN("TextureLoader: decode failed '%s': %s", path.c_str(), stbi_failure_reason());
        return {};
    }

    TextureDesc desc;
    desc.Name = path.c_str();
    desc.Type = RESOURCE_DIM_TEX_2D;
    desc.Width = (Uint32)w;
    desc.Height = (Uint32)h;
    desc.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
    desc.BindFlags = BIND_SHADER_RESOURCE;
    desc.Usage = USAGE_IMMUTABLE;
    desc.MipLevels = 1;

    TextureSubResData subData;
    subData.pData = data;
    subData.Stride = w * 4;
    TextureData texData;
    texData.pSubResources = &subData;
    texData.NumSubresources = 1;

    RefCntAutoPtr<ITexture> tex;
    device->CreateTexture(desc, &texData, &tex);
    stbi_image_free(data);

    if (!tex) {
        FROS_LOG_WARN("TextureLoader: CreateTexture failed for '%s'", path.c_str());
        return {};
    }
    FROS_LOG_INFO("Texture loaded: %s (%dx%d)", path.c_str(), w, h);
    return tex;
}

RefCntAutoPtr<ITexture> CreateDefaultWhiteTexture(IRenderDevice* device) {
    unsigned char pixel[4] = { 255, 255, 255, 255 };
    TextureDesc desc;
    desc.Name = "DefaultWhite";
    desc.Type = RESOURCE_DIM_TEX_2D;
    desc.Width = 1;
    desc.Height = 1;
    desc.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
    desc.BindFlags = BIND_SHADER_RESOURCE;
    desc.Usage = USAGE_IMMUTABLE;

    TextureSubResData subData;
    subData.pData = pixel;
    subData.Stride = 4;
    TextureData texData;
    texData.pSubResources = &subData;
    texData.NumSubresources = 1;

    RefCntAutoPtr<ITexture> tex;
    device->CreateTexture(desc, &texData, &tex);
    return tex;
}

RefCntAutoPtr<ITexture> LoadTextureThumbnailFromFile(IRenderDevice* device, const std::string& path, int maxSize) {
    std::vector<uint8_t> bytes;
    if (!VFS::Get().ReadBytes(path, bytes)) return {};

    int w = 0, h = 0, comp = 0;
    unsigned char* data = stbi_load_from_memory(bytes.data(), (int)bytes.size(), &w, &h, &comp, 4);
    if (!data) return {};

    int tw = maxSize, th = maxSize;
    if (w >= h) { tw = maxSize; th = std::max(1, h * maxSize / w); }
    else { th = maxSize; tw = std::max(1, w * maxSize / h); }

    std::vector<unsigned char> thumb((size_t)tw * th * 4);
    for (int y = 0; y < th; ++y) {
        int sy = y * h / th;
        for (int x = 0; x < tw; ++x) {
            int sx = x * w / tw;
            std::memcpy(thumb.data() + ((size_t)y * tw + x) * 4,
                data + ((size_t)sy * w + sx) * 4, 4);
        }
    }
    stbi_image_free(data);

    TextureDesc desc;
    desc.Name = path.c_str();
    desc.Type = RESOURCE_DIM_TEX_2D;
    desc.Width = (Uint32)tw;
    desc.Height = (Uint32)th;
    desc.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
    desc.BindFlags = BIND_SHADER_RESOURCE;
    desc.Usage = USAGE_IMMUTABLE;
    desc.MipLevels = 1;

    TextureSubResData subData;
    subData.pData = thumb.data();
    subData.Stride = tw * 4;
    TextureData texData;
    texData.pSubResources = &subData;
    texData.NumSubresources = 1;

    RefCntAutoPtr<ITexture> tex;
    device->CreateTexture(desc, &texData, &tex);
    return tex;
}