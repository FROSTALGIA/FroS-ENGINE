#pragma once
#include <Graphics/GraphicsEngine/interface/RenderDevice.h>
#include <Graphics/GraphicsEngine/interface/Texture.h>
#include <Common/interface/RefCntAutoPtr.hpp>
#include <string>

Diligent::RefCntAutoPtr<Diligent::ITexture> LoadTextureFromFile(
    Diligent::IRenderDevice* device, const std::string& path);

Diligent::RefCntAutoPtr<Diligent::ITexture> LoadTextureThumbnailFromFile(
    Diligent::IRenderDevice* device, const std::string& path, int maxSize);

Diligent::RefCntAutoPtr<Diligent::ITexture> CreateDefaultWhiteTexture(
    Diligent::IRenderDevice* device);