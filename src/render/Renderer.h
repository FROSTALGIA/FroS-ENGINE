#pragma once
#include <Graphics/GraphicsEngine/interface/RenderDevice.h>
#include <Graphics/GraphicsEngine/interface/DeviceContext.h>
#include <Graphics/GraphicsEngine/interface/SwapChain.h>
#include <Graphics/GraphicsEngine/interface/PipelineState.h>
#include <Graphics/GraphicsEngine/interface/Buffer.h>
#include <Graphics/GraphicsEngine/interface/Shader.h>
#include <Graphics/GraphicsEngine/interface/Texture.h>
#include <Graphics/GraphicsEngine/interface/ShaderResourceVariable.h>
#include <Common/interface/RefCntAutoPtr.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <vector>
#include <string>
#include <unordered_map>
#include <fstream>
#include <sstream>
#include <cstring>
#include <algorithm>
#include "core/Logger.h"
#include "core/Config.h"
#include "core/Mesh.h"
#include "core/Scene.h"
#include "core/PrimitiveMeshes.h"
#include "core/TextureLoader.h"

using namespace Diligent;

class Renderer {
public:
    RefCntAutoPtr<IPipelineState>        m_pPSO;
    RefCntAutoPtr<IShaderResourceBinding> m_pSRB;
    RefCntAutoPtr<IPipelineState>        m_pPSOWireframe;
    RefCntAutoPtr<IShaderResourceBinding> m_pWireframeSRB;
    RefCntAutoPtr<IPipelineState>        m_pLinePSO;
    RefCntAutoPtr<IShaderResourceBinding> m_pLineSRB;
    RefCntAutoPtr<IBuffer>               m_pLineCB;
    RefCntAutoPtr<IBuffer>               m_pGridVB;
    Uint32                               m_GridVertexCount = 0;

    RefCntAutoPtr<IBuffer>               m_pVertexBuffer;
    RefCntAutoPtr<IBuffer>               m_pIndexBuffer;
    RefCntAutoPtr<IBuffer>               m_pConstantBuffer;

    RefCntAutoPtr<IBuffer>               m_pInstanceBuffer;
    RefCntAutoPtr<IBufferView>           m_pInstanceSRV;

    RefCntAutoPtr<ITexture>              m_pShadowMap;
    RefCntAutoPtr<ITextureView>          m_pShadowMapDSV;
    RefCntAutoPtr<ITextureView>          m_pShadowMapSRV;
    RefCntAutoPtr<IPipelineState>        m_pShadowPSO;
    RefCntAutoPtr<IShaderResourceBinding> m_pShadowSRB;

    RefCntAutoPtr<ITexture>              m_pViewportColor;
    RefCntAutoPtr<ITextureView>          m_pViewportRTV;
    RefCntAutoPtr<ITextureView>          m_pViewportSRV;
    RefCntAutoPtr<ITexture>              m_pViewportDepth;
    RefCntAutoPtr<ITextureView>          m_pViewportDSV;
    int m_ViewportWidth = 0;
    int m_ViewportHeight = 0;

    RefCntAutoPtr<ITexture>              m_pGameColor;
    RefCntAutoPtr<ITextureView>          m_pGameRTV;
    RefCntAutoPtr<ITextureView>          m_pGameSRV;
    RefCntAutoPtr<ITexture>              m_pGameDepth;
    RefCntAutoPtr<ITextureView>          m_pGameDSV;
    int m_GameWidth = 0;
    int m_GameHeight = 0;

    RefCntAutoPtr<ITextureView>          m_pDefaultWhiteSRV;
    IRenderDevice* m_pDevice = nullptr;
    std::unordered_map<std::string, RefCntAutoPtr<ITexture>> m_TextureCache;

    struct MeshRange { uint32_t FirstIndex = 0; uint32_t IndexCount = 0; };
    MeshRange m_MeshRanges[(int)PrimitiveType::Count];
    bool m_HasMesh[(int)PrimitiveType::Count] = {};

    struct InstanceData {
        glm::mat4 model;
        glm::vec4 tint;
        glm::mat4 normalMatrix;
        glm::vec4 material;
    };
    static constexpr uint32_t MAX_INSTANCES = 8192;

    struct Constants {
        glm::mat4 viewProj;
        glm::mat4 lightViewProj;
        glm::vec4 lightDir;
        glm::vec4 lightColor;
        glm::vec4 cameraPos;
        glm::vec4 materialParams;

        glm::vec4 pointPos[4];
        glm::vec4 pointColor[4];
        glm::vec4 pointCount;

        glm::vec4 spotPos[2];
        glm::vec4 spotDir[2];
        glm::vec4 spotColor[2];
        glm::vec4 spotParams[2];
        glm::vec4 spotCount;

        glm::vec4 areaPos[2];
        glm::vec4 areaDir[2];
        glm::vec4 areaColor[2];
        glm::vec4 areaParams[2];
        glm::vec4 areaCount;
    };

    struct LineConstants {
        glm::mat4 viewProj;
        glm::mat4 model;
        glm::vec4 color;
    };

    static glm::mat4 ComputeNormalMatrix(const glm::mat4& model) {
        glm::mat3 upper(model);
        float det = glm::determinant(upper);
        if (glm::abs(det) < 1e-6f) return glm::mat4(1.0f);
        glm::mat3 nm = glm::transpose(glm::inverse(upper));
        return glm::mat4(
            glm::vec4(nm[0], 0.0f),
            glm::vec4(nm[1], 0.0f),
            glm::vec4(nm[2], 0.0f),
            glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)
        );
    }

    std::string ReadFile(const std::string& name) {
        auto path = EngineConfig::ResolveResourcePath(name);
        if (path.empty()) { FROS_LOG_ERR("Shader not found: %s", name.c_str()); return ""; }
        std::ifstream file(path);
        if (!file.is_open()) { FROS_LOG_ERR("Cannot open shader: %s", EngineConfig::PathToUtf8(path).c_str()); return ""; }
        std::stringstream ss; ss << file.rdbuf(); return ss.str();
    }

    ITextureView* GetOrLoadTexture(const std::string& path) {
        if (path.empty()) return m_pDefaultWhiteSRV;
        auto it = m_TextureCache.find(path);
        if (it != m_TextureCache.end())
            return it->second->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
        auto tex = LoadTextureFromFile(m_pDevice, path);
        if (!tex) return m_pDefaultWhiteSRV;
        m_TextureCache[path] = tex;
        return tex->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
    }

    void Init(IRenderDevice* pDevice, IDeviceContext*) {
        m_pDevice = pDevice;

        std::string shadowVSSource = ReadFile("shaders/Shadow.hlsl");
        std::string mainSource = ReadFile("shaders/Main.hlsl");
        std::string lineSource = ReadFile("shaders/Line.hlsl");
        if (shadowVSSource.empty() || mainSource.empty() || lineSource.empty()) {
            FROS_LOG_ERR("Renderer::Init: shader sources are empty");
            return;
        }

        auto defTex = CreateDefaultWhiteTexture(pDevice);
        m_pDefaultWhiteSRV = defTex->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);

        TextureDesc SMDesc; SMDesc.Name = "Shadow map"; SMDesc.Type = RESOURCE_DIM_TEX_2D;
        SMDesc.Width = 2048; SMDesc.Height = 2048; SMDesc.Format = TEX_FORMAT_D32_FLOAT;
        SMDesc.BindFlags = BIND_SHADER_RESOURCE | BIND_DEPTH_STENCIL;
        pDevice->CreateTexture(SMDesc, nullptr, &m_pShadowMap);
        m_pShadowMapSRV = m_pShadowMap->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);
        m_pShadowMapDSV = m_pShadowMap->GetDefaultView(TEXTURE_VIEW_DEPTH_STENCIL);

        // Shadow PSO
        ShaderCreateInfo ShadowVSCI;
        ShadowVSCI.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
        ShadowVSCI.Desc.ShaderType = SHADER_TYPE_VERTEX;
        ShadowVSCI.EntryPoint = "main";
        ShadowVSCI.Desc.Name = "Shadow VS";
        ShadowVSCI.Source = shadowVSSource.c_str();
        RefCntAutoPtr<IShader> pShadowVS;
        pDevice->CreateShader(ShadowVSCI, &pShadowVS);

        GraphicsPipelineStateCreateInfo ShadowPSOCI;
        ShadowPSOCI.PSODesc.Name = "Shadow PSO";
        ShadowPSOCI.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
        ShadowPSOCI.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
        ShadowPSOCI.pVS = pShadowVS;
        ShadowPSOCI.pPS = nullptr;
        ShadowPSOCI.GraphicsPipeline.NumRenderTargets = 0;
        ShadowPSOCI.GraphicsPipeline.DSVFormat = TEX_FORMAT_D32_FLOAT;
        ShadowPSOCI.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        ShadowPSOCI.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
        ShadowPSOCI.GraphicsPipeline.RasterizerDesc.DepthClipEnable = True;
        LayoutElement ShadowLayout[] = { LayoutElement{ 0, 0, 3, VT_FLOAT32, False, 0, sizeof(Vertex) } };
        ShadowPSOCI.GraphicsPipeline.InputLayout.LayoutElements = ShadowLayout;
        ShadowPSOCI.GraphicsPipeline.InputLayout.NumElements = 1;
        pDevice->CreateGraphicsPipelineState(ShadowPSOCI, &m_pShadowPSO);

        // Main shaders
        ShaderCreateInfo ShaderCI;
        ShaderCI.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
        ShaderCI.Desc.UseCombinedTextureSamplers = false;
        RefCntAutoPtr<IShader> pVS;
        ShaderCI.Desc.ShaderType = SHADER_TYPE_VERTEX;
        ShaderCI.EntryPoint = "VSMain";
        ShaderCI.Desc.Name = "Main VS";
        ShaderCI.Source = mainSource.c_str();
        pDevice->CreateShader(ShaderCI, &pVS);
        RefCntAutoPtr<IShader> pPS;
        ShaderCI.Desc.ShaderType = SHADER_TYPE_PIXEL;
        ShaderCI.EntryPoint = "PSMain";
        ShaderCI.Desc.Name = "Main PS";
        ShaderCI.Source = mainSource.c_str();
        pDevice->CreateShader(ShaderCI, &pPS);

        LayoutElement LayoutElems[] = {
            LayoutElement{ 0, 0, 3, VT_FLOAT32, False,  0, sizeof(Vertex) },
            LayoutElement{ 1, 0, 3, VT_FLOAT32, False, 12, sizeof(Vertex) },
            LayoutElement{ 2, 0, 3, VT_FLOAT32, False, 24, sizeof(Vertex) },
            LayoutElement{ 3, 0, 2, VT_FLOAT32, False, 36, sizeof(Vertex) }
        };

        // Main PSO
        {
            GraphicsPipelineStateCreateInfo PSOCI;
            PSOCI.PSODesc.Name = "Main PSO";
            PSOCI.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
            PSOCI.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
            PSOCI.pVS = pVS;
            PSOCI.pPS = pPS;
            PSOCI.GraphicsPipeline.NumRenderTargets = 1;
            PSOCI.GraphicsPipeline.RTVFormats[0] = TEX_FORMAT_RGBA8_UNORM_SRGB;
            PSOCI.GraphicsPipeline.DSVFormat = TEX_FORMAT_D32_FLOAT;
            PSOCI.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
            PSOCI.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_BACK;
            PSOCI.GraphicsPipeline.InputLayout.LayoutElements = LayoutElems;
            PSOCI.GraphicsPipeline.InputLayout.NumElements = _countof(LayoutElems);
            pDevice->CreateGraphicsPipelineState(PSOCI, &m_pPSO);
        }

        // Wireframe PSO
        {
            GraphicsPipelineStateCreateInfo WirePSOCI;
            WirePSOCI.PSODesc.Name = "Wireframe PSO";
            WirePSOCI.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
            WirePSOCI.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
            WirePSOCI.pVS = pVS;
            WirePSOCI.pPS = pPS;
            WirePSOCI.GraphicsPipeline.NumRenderTargets = 1;
            WirePSOCI.GraphicsPipeline.RTVFormats[0] = TEX_FORMAT_RGBA8_UNORM_SRGB;
            WirePSOCI.GraphicsPipeline.DSVFormat = TEX_FORMAT_D32_FLOAT;
            WirePSOCI.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
            WirePSOCI.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
            WirePSOCI.GraphicsPipeline.RasterizerDesc.FillMode = FILL_MODE_WIREFRAME;
            WirePSOCI.GraphicsPipeline.InputLayout.LayoutElements = LayoutElems;
            WirePSOCI.GraphicsPipeline.InputLayout.NumElements = _countof(LayoutElems);
            pDevice->CreateGraphicsPipelineState(WirePSOCI, &m_pPSOWireframe);
        }

        // Line shaders
        RefCntAutoPtr<IShader> pLineVS;
        {
            ShaderCreateInfo CI;
            CI.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
            CI.Desc.ShaderType = SHADER_TYPE_VERTEX;
            CI.EntryPoint = "VSMain";
            CI.Desc.Name = "Line VS";
            CI.Source = lineSource.c_str();
            pDevice->CreateShader(CI, &pLineVS);
        }
        RefCntAutoPtr<IShader> pLinePS;
        {
            ShaderCreateInfo CI;
            CI.SourceLanguage = SHADER_SOURCE_LANGUAGE_HLSL;
            CI.Desc.ShaderType = SHADER_TYPE_PIXEL;
            CI.EntryPoint = "PSMain";
            CI.Desc.Name = "Line PS";
            CI.Source = lineSource.c_str();
            pDevice->CreateShader(CI, &pLinePS);
        }

        // Line PSO
        {
            GraphicsPipelineStateCreateInfo LinePSOCI;
            LinePSOCI.PSODesc.Name = "Line PSO";
            LinePSOCI.PSODesc.PipelineType = PIPELINE_TYPE_GRAPHICS;
            LinePSOCI.PSODesc.ResourceLayout.DefaultVariableType = SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
            LinePSOCI.pVS = pLineVS;
            LinePSOCI.pPS = pLinePS;
            LinePSOCI.GraphicsPipeline.NumRenderTargets = 1;
            LinePSOCI.GraphicsPipeline.RTVFormats[0] = TEX_FORMAT_RGBA8_UNORM_SRGB;
            LinePSOCI.GraphicsPipeline.DSVFormat = TEX_FORMAT_D32_FLOAT;
            LinePSOCI.GraphicsPipeline.PrimitiveTopology = PRIMITIVE_TOPOLOGY_LINE_LIST;
            LinePSOCI.GraphicsPipeline.RasterizerDesc.CullMode = CULL_MODE_NONE;
            LayoutElement LineLayout[] = { LayoutElement{ 0, 0, 3, VT_FLOAT32, False, 0, sizeof(glm::vec3) } };
            LinePSOCI.GraphicsPipeline.InputLayout.LayoutElements = LineLayout;
            LinePSOCI.GraphicsPipeline.InputLayout.NumElements = 1;
            pDevice->CreateGraphicsPipelineState(LinePSOCI, &m_pLinePSO);
        }

        // Geometry
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
        auto addMesh = [&](PrimitiveType type, MeshData&& data) {
            uint32_t baseV = (uint32_t)vertices.size();
            uint32_t baseI = (uint32_t)indices.size();
            vertices.insert(vertices.end(), data.vertices.begin(), data.vertices.end());
            for (uint32_t i : data.indices) indices.push_back(baseV + i);
            m_MeshRanges[(int)type] = { baseI, (uint32_t)data.indices.size() };
            m_HasMesh[(int)type] = true;
            };
        addMesh(PrimitiveType::Cube, GenerateCube());
        addMesh(PrimitiveType::Sphere, GenerateSphere());
        addMesh(PrimitiveType::Cylinder, GenerateCylinder());
        addMesh(PrimitiveType::Capsule, GenerateCapsule());
        addMesh(PrimitiveType::Cone, GenerateCone());
        addMesh(PrimitiveType::Plane, GeneratePlane(2.0f));
        addMesh(PrimitiveType::Floor, GenerateFloor(20.0f));

        BufferDesc VBDesc; VBDesc.Name = "VB"; VBDesc.BindFlags = BIND_VERTEX_BUFFER;
        VBDesc.Usage = USAGE_IMMUTABLE; VBDesc.Size = sizeof(Vertex) * vertices.size();
        BufferData VBData{ vertices.data(), VBDesc.Size };
        pDevice->CreateBuffer(VBDesc, &VBData, &m_pVertexBuffer);

        BufferDesc IBDesc; IBDesc.Name = "IB"; IBDesc.BindFlags = BIND_INDEX_BUFFER;
        IBDesc.Usage = USAGE_IMMUTABLE; IBDesc.Size = sizeof(uint32_t) * indices.size();
        BufferData IBData{ indices.data(), IBDesc.Size };
        pDevice->CreateBuffer(IBDesc, &IBData, &m_pIndexBuffer);

        BufferDesc CBDesc; CBDesc.Name = "CB"; CBDesc.BindFlags = BIND_UNIFORM_BUFFER;
        CBDesc.Usage = USAGE_DYNAMIC; CBDesc.Size = sizeof(Constants); CBDesc.CPUAccessFlags = CPU_ACCESS_WRITE;
        pDevice->CreateBuffer(CBDesc, nullptr, &m_pConstantBuffer);

        BufferDesc lineCBDesc; lineCBDesc.Name = "LineCB"; lineCBDesc.BindFlags = BIND_UNIFORM_BUFFER;
        lineCBDesc.Usage = USAGE_DYNAMIC; lineCBDesc.Size = sizeof(LineConstants); lineCBDesc.CPUAccessFlags = CPU_ACCESS_WRITE;
        pDevice->CreateBuffer(lineCBDesc, nullptr, &m_pLineCB);

        // Grid VB
        {
            std::vector<glm::vec3> grid;
            const int half = 20;
            for (int i = -half; i <= half; ++i) {
                grid.push_back(glm::vec3((float)i, 0.0f, -(float)half));
                grid.push_back(glm::vec3((float)i, 0.0f, (float)half));
                grid.push_back(glm::vec3(-(float)half, 0.0f, (float)i));
                grid.push_back(glm::vec3((float)half, 0.0f, (float)i));
            }
            m_GridVertexCount = (Uint32)grid.size();
            BufferDesc gvbDesc; gvbDesc.Name = "GridVB"; gvbDesc.BindFlags = BIND_VERTEX_BUFFER;
            gvbDesc.Usage = USAGE_IMMUTABLE; gvbDesc.Size = sizeof(glm::vec3) * grid.size();
            BufferData gvbData{ grid.data(), gvbDesc.Size };
            pDevice->CreateBuffer(gvbDesc, &gvbData, &m_pGridVB);
        }

        // Instance buffer
        BufferDesc instDesc;
        instDesc.Name = "InstanceBuffer";
        instDesc.BindFlags = BIND_SHADER_RESOURCE;
        instDesc.Usage = USAGE_DEFAULT;
        instDesc.Mode = BUFFER_MODE_STRUCTURED;
        instDesc.ElementByteStride = sizeof(InstanceData);
        instDesc.Size = MAX_INSTANCES * sizeof(InstanceData);
        pDevice->CreateBuffer(instDesc, nullptr, &m_pInstanceBuffer);
        m_pInstanceSRV = m_pInstanceBuffer->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE);

        // Samplers
        SamplerDesc SamDesc;
        SamDesc.ComparisonFunc = COMPARISON_FUNC_LESS_EQUAL;
        SamDesc.MinFilter = FILTER_TYPE_COMPARISON_LINEAR;
        SamDesc.MagFilter = FILTER_TYPE_COMPARISON_LINEAR;
        SamDesc.MipFilter = FILTER_TYPE_COMPARISON_POINT;
        SamDesc.AddressU = TEXTURE_ADDRESS_CLAMP;
        SamDesc.AddressV = TEXTURE_ADDRESS_CLAMP;
        SamDesc.AddressW = TEXTURE_ADDRESS_CLAMP;
        RefCntAutoPtr<ISampler> pShadowSampler;
        pDevice->CreateSampler(SamDesc, &pShadowSampler);

        SamplerDesc albedoSamplerDesc;
        albedoSamplerDesc.MinFilter = FILTER_TYPE_LINEAR;
        albedoSamplerDesc.MagFilter = FILTER_TYPE_LINEAR;
        albedoSamplerDesc.MipFilter = FILTER_TYPE_LINEAR;
        albedoSamplerDesc.AddressU = TEXTURE_ADDRESS_WRAP;
        albedoSamplerDesc.AddressV = TEXTURE_ADDRESS_WRAP;
        albedoSamplerDesc.AddressW = TEXTURE_ADDRESS_WRAP;
        RefCntAutoPtr<ISampler> pAlbedoSampler;
        pDevice->CreateSampler(albedoSamplerDesc, &pAlbedoSampler);

        // SRB main
        m_pPSO->CreateShaderResourceBinding(&m_pSRB, true);
        m_pSRB->GetVariableByName(SHADER_TYPE_VERTEX, "Constants")->Set(m_pConstantBuffer);
        m_pSRB->GetVariableByName(SHADER_TYPE_PIXEL, "Constants")->Set(m_pConstantBuffer);
        m_pSRB->GetVariableByName(SHADER_TYPE_PIXEL, "ShadowMap")->Set(m_pShadowMapSRV);
        m_pSRB->GetVariableByName(SHADER_TYPE_VERTEX, "g_Instances")->Set(m_pInstanceSRV);
        m_pSRB->GetVariableByName(SHADER_TYPE_PIXEL, "albedoTex")->Set(m_pDefaultWhiteSRV);
        m_pSRB->GetVariableByName(SHADER_TYPE_PIXEL, "ShadowSampler")->Set(pShadowSampler);
        m_pSRB->GetVariableByName(SHADER_TYPE_PIXEL, "albedoSampler")->Set(pAlbedoSampler);

        // SRB wireframe
        m_pPSOWireframe->CreateShaderResourceBinding(&m_pWireframeSRB, true);
        m_pWireframeSRB->GetVariableByName(SHADER_TYPE_VERTEX, "Constants")->Set(m_pConstantBuffer);
        m_pWireframeSRB->GetVariableByName(SHADER_TYPE_PIXEL, "Constants")->Set(m_pConstantBuffer);
        m_pWireframeSRB->GetVariableByName(SHADER_TYPE_PIXEL, "ShadowMap")->Set(m_pShadowMapSRV);
        m_pWireframeSRB->GetVariableByName(SHADER_TYPE_VERTEX, "g_Instances")->Set(m_pInstanceSRV);
        m_pWireframeSRB->GetVariableByName(SHADER_TYPE_PIXEL, "albedoTex")->Set(m_pDefaultWhiteSRV);
        m_pWireframeSRB->GetVariableByName(SHADER_TYPE_PIXEL, "ShadowSampler")->Set(pShadowSampler);
        m_pWireframeSRB->GetVariableByName(SHADER_TYPE_PIXEL, "albedoSampler")->Set(pAlbedoSampler);

        // SRB line
        m_pLinePSO->CreateShaderResourceBinding(&m_pLineSRB, true);
        m_pLineSRB->GetVariableByName(SHADER_TYPE_VERTEX, "LineConstants")->Set(m_pLineCB);
        m_pLineSRB->GetVariableByName(SHADER_TYPE_PIXEL, "LineConstants")->Set(m_pLineCB);

        // SRB shadow
        m_pShadowPSO->CreateShaderResourceBinding(&m_pShadowSRB, true);
        m_pShadowSRB->GetVariableByName(SHADER_TYPE_VERTEX, "Constants")->Set(m_pConstantBuffer);
        m_pShadowSRB->GetVariableByName(SHADER_TYPE_VERTEX, "g_Instances")->Set(m_pInstanceSRV);

        FROS_LOG_INFO("Renderer::Init completed (wireframe + grid + colliders enabled).");
    }

    void EnsureViewportSize(IRenderDevice* pDevice, int w, int h) {
        if (w <= 0 || h <= 0) return;
        if (w == m_ViewportWidth && h == m_ViewportHeight) return;
        m_ViewportWidth = w; m_ViewportHeight = h;
        TextureDesc cd; cd.Name = "Viewport Color"; cd.Type = RESOURCE_DIM_TEX_2D;
        cd.Width = (Uint32)w; cd.Height = (Uint32)h;
        cd.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
        cd.BindFlags = BIND_RENDER_TARGET | BIND_SHADER_RESOURCE;
        m_pViewportColor.Release();
        pDevice->CreateTexture(cd, nullptr, &m_pViewportColor);
        m_pViewportRTV = m_pViewportColor->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
        m_pViewportSRV = m_pViewportColor->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);

        TextureDesc dd; dd.Name = "Viewport Depth"; dd.Type = RESOURCE_DIM_TEX_2D;
        dd.Width = (Uint32)w; dd.Height = (Uint32)h;
        dd.Format = TEX_FORMAT_D32_FLOAT;
        dd.BindFlags = BIND_DEPTH_STENCIL;
        m_pViewportDepth.Release();
        pDevice->CreateTexture(dd, nullptr, &m_pViewportDepth);
        m_pViewportDSV = m_pViewportDepth->GetDefaultView(TEXTURE_VIEW_DEPTH_STENCIL);
        FROS_LOG_VERBOSE("Offscreen Viewport RT recreated: %dx%d.", w, h);
    }

    void EnsureGameSize(IRenderDevice* pDevice, int w, int h) {
        if (w <= 0 || h <= 0) return;
        if (w == m_GameWidth && h == m_GameHeight) return;
        m_GameWidth = w; m_GameHeight = h;
        TextureDesc cd; cd.Name = "Game Color"; cd.Type = RESOURCE_DIM_TEX_2D;
        cd.Width = (Uint32)w; cd.Height = (Uint32)h;
        cd.Format = TEX_FORMAT_RGBA8_UNORM_SRGB;
        cd.BindFlags = BIND_RENDER_TARGET | BIND_SHADER_RESOURCE;
        m_pGameColor.Release();
        pDevice->CreateTexture(cd, nullptr, &m_pGameColor);
        m_pGameRTV = m_pGameColor->GetDefaultView(TEXTURE_VIEW_RENDER_TARGET);
        m_pGameSRV = m_pGameColor->GetDefaultView(TEXTURE_VIEW_SHADER_RESOURCE);

        TextureDesc dd; dd.Name = "Game Depth"; dd.Type = RESOURCE_DIM_TEX_2D;
        dd.Width = (Uint32)w; dd.Height = (Uint32)h;
        dd.Format = TEX_FORMAT_D32_FLOAT;
        dd.BindFlags = BIND_DEPTH_STENCIL;
        m_pGameDepth.Release();
        pDevice->CreateTexture(dd, nullptr, &m_pGameDepth);
        m_pGameDSV = m_pGameDepth->GetDefaultView(TEXTURE_VIEW_DEPTH_STENCIL);
    }

    ITextureView* GetViewportSRV() const { return m_pViewportSRV; }
    ITextureView* GetGameSRV() const { return m_pGameSRV; }
    ITextureView* GetGameRTV() const { return m_pGameRTV; }
    ITextureView* GetGameDSV() const { return m_pGameDSV; }
    ITextureView* GetViewportRTV() const { return m_pViewportRTV; }
    ITextureView* GetViewportDSV() const { return m_pViewportDSV; }

    void Render(IDeviceContext* pContext, const Scene& scene, const glm::mat4& view, const glm::mat4& proj,
        const DirectionalLight& light, const glm::vec3& camPos,
        ITextureView* targetRTV, ITextureView* targetDSV, int targetW, int targetH,
        int renderMode, bool showGrid, bool showColliders)
    {
        if (!m_pPSO || !targetRTV || !targetDSV) return;

        glm::vec3 lightDir = glm::normalize(light.direction);
        glm::vec3 lightUp = glm::vec3(0.0f, 1.0f, 0.0f);
        if (glm::abs(glm::dot(lightDir, lightUp)) > 0.99f) lightUp = glm::vec3(0.0f, 0.0f, 1.0f);
        glm::mat4 lightView = glm::lookAt(-lightDir * 20.0f, glm::vec3(0.0f), lightUp);
        glm::mat4 lightProj = glm::orthoRH_ZO(-25.0f, 25.0f, -25.0f, 25.0f, 0.1f, 100.0f);
        glm::mat4 lightViewProj = lightProj * lightView;

        Constants cb{};
        cb.viewProj = proj * view;
        cb.lightViewProj = lightViewProj;
        cb.lightDir = glm::vec4(lightDir, 0.0f);
        cb.lightColor = glm::vec4(light.color, 1.0f);
        cb.cameraPos = glm::vec4(camPos, 1.0f);
        cb.materialParams = glm::vec4(renderMode == 1 ? 1.0f : 0.0f, 0.5f, 0.0f, 0.0f);

        int plCount = 0;
        for (const auto& pl : scene.pointLights) {
            if (!pl.enabled || plCount >= 4) continue;
            cb.pointPos[plCount] = glm::vec4(pl.position, pl.radius);
            cb.pointColor[plCount] = glm::vec4(pl.color, pl.intensity);
            ++plCount;
        }
        cb.pointCount = glm::vec4((float)plCount, 0, 0, 0);

        int slCount = 0;
        for (const auto& sl : scene.spotLights) {
            if (!sl.enabled || slCount >= 2) continue;
            glm::vec3 dir = sl.direction;
            if (glm::length(dir) < 1e-5f) dir = glm::vec3(0, -1, 0);
            dir = glm::normalize(dir);
            float inner = std::clamp(sl.innerAngle, 0.0f, 89.0f);
            float outer = std::clamp(sl.outerAngle, 1.0f, 89.0f);
            if (inner > outer) inner = outer;
            cb.spotPos[slCount] = glm::vec4(sl.position, sl.radius);
            cb.spotDir[slCount] = glm::vec4(dir, 0.0f);
            cb.spotColor[slCount] = glm::vec4(sl.color, sl.intensity);
            cb.spotParams[slCount] = glm::vec4(std::cos(glm::radians(inner)),
                std::cos(glm::radians(outer)), 0.0f, 0.0f);
            ++slCount;
        }
        cb.spotCount = glm::vec4((float)slCount, 0, 0, 0);

        int alCount = 0;
        for (const auto& al : scene.areaLights) {
            if (!al.enabled || alCount >= 2) continue;
            glm::vec3 dir = al.direction;
            if (glm::length(dir) < 1e-5f) dir = glm::vec3(0, -1, 0);
            dir = glm::normalize(dir);
            cb.areaPos[alCount] = glm::vec4(al.position, al.radius);
            cb.areaDir[alCount] = glm::vec4(dir, 0.0f);
            cb.areaColor[alCount] = glm::vec4(al.color, al.intensity);
            cb.areaParams[alCount] = glm::vec4(al.size, 0, 0, 0);
            ++alCount;
        }
        cb.areaCount = glm::vec4((float)alCount, 0, 0, 0);

        UploadCB(pContext, cb);

        IBuffer* pVBs[] = { m_pVertexBuffer };
        Uint64 offsets[] = { 0 };

        // ---- SHADOW PASS ----
        {
            pContext->SetRenderTargets(0, nullptr, m_pShadowMapDSV, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            pContext->ClearDepthStencil(m_pShadowMapDSV, CLEAR_DEPTH_FLAG, 1.0f, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            Viewport shadowVP{ 0, 0, 2048, 2048, 0, 1 };
            pContext->SetViewports(1, &shadowVP, 0, 0);
            Rect shadowRect{ 0, 0, 2048, 2048 };
            pContext->SetScissorRects(1, &shadowRect, 0, 0);

            pContext->SetPipelineState(m_pShadowPSO);
            pContext->SetVertexBuffers(0, 1, pVBs, offsets, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, SET_VERTEX_BUFFERS_FLAG_RESET);
            pContext->SetIndexBuffer(m_pIndexBuffer, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

            for (int t = 0; t < (int)PrimitiveType::Count; ++t) {
                if (!m_HasMesh[t]) continue;
                if (t == (int)PrimitiveType::Floor) continue;

                std::vector<InstanceData> typeInstances;
                for (const auto& obj : scene.objects) {
                    if ((int)obj.type != t) continue;
                    InstanceData d{};
                    d.model = obj.model;
                    d.tint = glm::vec4(obj.color, 1.0f);
                    d.normalMatrix = glm::mat4(1.0f);
                    d.material = glm::vec4(0.5f, 0.0f, 0.0f, 0.0f);
                    typeInstances.push_back(d);
                }
                if (typeInstances.empty()) continue;

                size_t total = typeInstances.size();
                size_t processed = 0;
                while (processed < total) {
                    size_t batch = std::min(total - processed, (size_t)MAX_INSTANCES);
                    pContext->UpdateBuffer(m_pInstanceBuffer, 0,
                        batch * sizeof(InstanceData), typeInstances.data() + processed,
                        RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                    pContext->CommitShaderResources(m_pShadowSRB, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

                    DrawIndexedAttribs d;
                    d.NumIndices = m_MeshRanges[t].IndexCount;
                    d.NumInstances = (Uint32)batch;
                    d.FirstIndexLocation = m_MeshRanges[t].FirstIndex;
                    d.IndexType = VT_UINT32;
                    pContext->DrawIndexed(d);
                    processed += batch;
                }
            }
        }

        // ---- MAIN PASS ----
        {
            IPipelineState* pMainPSO = (renderMode == 2) ? m_pPSOWireframe.RawPtr() : m_pPSO.RawPtr();
            IShaderResourceBinding* pMainSRB = (renderMode == 2) ? m_pWireframeSRB.RawPtr() : m_pSRB.RawPtr();

            pContext->SetRenderTargets(1, &targetRTV, targetDSV, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            float clearColor[] = { 0.098f, 0.118f, 0.129f, 1.0f };
            pContext->ClearRenderTarget(targetRTV, clearColor, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            pContext->ClearDepthStencil(targetDSV, CLEAR_DEPTH_FLAG, 1.0f, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            Viewport vp{ 0, 0, (float)targetW, (float)targetH, 0, 1 };
            pContext->SetViewports(1, &vp, 0, 0);
            Rect scissor{ 0, 0, (long)targetW, (long)targetH };
            pContext->SetScissorRects(1, &scissor, 0, 0);

            pContext->SetPipelineState(pMainPSO);
            pContext->SetVertexBuffers(0, 1, pVBs, offsets, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, SET_VERTEX_BUFFERS_FLAG_RESET);
            pContext->SetIndexBuffer(m_pIndexBuffer, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

            std::vector<const SceneObject*> sorted;
            sorted.reserve(scene.objects.size());
            for (const auto& obj : scene.objects) sorted.push_back(&obj);
            std::sort(sorted.begin(), sorted.end(), [](const SceneObject* a, const SceneObject* b) {
                if (a->albedoPath != b->albedoPath) return a->albedoPath < b->albedoPath;
                return (int)a->type < (int)b->type;
                });

            size_t i = 0;
            while (i < sorted.size()) {
                size_t j = i;
                const std::string& path = sorted[i]->albedoPath;
                PrimitiveType type = sorted[i]->type;
                while (j < sorted.size() && sorted[j]->albedoPath == path && sorted[j]->type == type) ++j;

                size_t total = j - i;
                size_t processed = 0;
                while (processed < total) {
                    size_t batch = std::min(total - processed, (size_t)MAX_INSTANCES);
                    std::vector<InstanceData> runInstances(batch);
                    for (size_t k = 0; k < batch; ++k) {
                        const SceneObject* obj = sorted[i + processed + k];
                        runInstances[k].model = obj->model;
                        runInstances[k].tint = glm::vec4(obj->color, 1.0f);
                        runInstances[k].normalMatrix = ComputeNormalMatrix(obj->model);
                        runInstances[k].material = glm::vec4(obj->roughness, obj->metallic, 0.0f, 0.0f);
                    }

                    ITextureView* tex = GetOrLoadTexture(path);
                    pMainSRB->GetVariableByName(SHADER_TYPE_PIXEL, "albedoTex")->Set(tex, SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);

                    pContext->UpdateBuffer(m_pInstanceBuffer, 0,
                        batch * sizeof(InstanceData), runInstances.data(),
                        RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                    pContext->CommitShaderResources(pMainSRB, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

                    DrawIndexedAttribs d;
                    d.NumIndices = m_MeshRanges[(int)type].IndexCount;
                    d.NumInstances = (Uint32)batch;
                    d.FirstIndexLocation = m_MeshRanges[(int)type].FirstIndex;
                    d.IndexType = VT_UINT32;
                    pContext->DrawIndexed(d);
                    processed += batch;
                }
                i = j;
            }
        }

        // ---- GRID PASS ----
        if (showGrid && m_pLinePSO && m_pGridVB) {
            pContext->SetPipelineState(m_pLinePSO);
            IBuffer* gridVBs[] = { m_pGridVB };
            Uint64 gridOffsets[] = { 0 };
            pContext->SetVertexBuffers(0, 1, gridVBs, gridOffsets, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, SET_VERTEX_BUFFERS_FLAG_RESET);
            LineConstants lc{};
            lc.viewProj = cb.viewProj;
            lc.model = glm::mat4(1.0f);
            lc.color = glm::vec4(0.25f, 0.27f, 0.30f, 0.6f);
            UploadLineCB(pContext, lc);
            pContext->CommitShaderResources(m_pLineSRB, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
            DrawAttribs draw;
            draw.NumVertices = m_GridVertexCount;
            draw.NumInstances = 1;
            draw.Flags = DRAW_FLAG_NONE;
            pContext->Draw(draw);
        }

        // ---- COLLIDERS PASS ----
        if (showColliders && m_pPSOWireframe) {
            Constants cbCollider = cb;
            cbCollider.materialParams.x = 1.0f; // unlit
            UploadCB(pContext, cbCollider);

            pContext->SetPipelineState(m_pPSOWireframe);
            IBuffer* meshVBs[] = { m_pVertexBuffer };
            Uint64 meshOffsets[] = { 0 };
            pContext->SetVertexBuffers(0, 1, meshVBs, meshOffsets, RESOURCE_STATE_TRANSITION_MODE_TRANSITION, SET_VERTEX_BUFFERS_FLAG_RESET);
            pContext->SetIndexBuffer(m_pIndexBuffer, 0, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

            m_pWireframeSRB->GetVariableByName(SHADER_TYPE_PIXEL, "albedoTex")->Set(m_pDefaultWhiteSRV, SET_SHADER_RESOURCE_FLAG_ALLOW_OVERWRITE);

            for (const auto& obj : scene.objects) {
                bool hasPhysics = obj.physics.bodyId != UINT32_MAX || obj.physics.useGravity || obj.physics.isKinematic
                    || obj.type == PrimitiveType::Floor || obj.type == PrimitiveType::Plane;
                if (!hasPhysics) continue;
                if (!m_HasMesh[(int)obj.type]) continue;

                InstanceData d{};
                d.model = obj.model;
                d.tint = glm::vec4(0.2f, 1.0f, 0.4f, 1.0f);
                d.normalMatrix = ComputeNormalMatrix(obj.model);
                d.material = glm::vec4(0.5f, 0.0f, 0.0f, 0.0f);
                pContext->UpdateBuffer(m_pInstanceBuffer, 0, sizeof(InstanceData), &d, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
                pContext->CommitShaderResources(m_pWireframeSRB, RESOURCE_STATE_TRANSITION_MODE_TRANSITION);

                DrawIndexedAttribs dd;
                dd.NumIndices = m_MeshRanges[(int)obj.type].IndexCount;
                dd.NumInstances = 1;
                dd.FirstIndexLocation = m_MeshRanges[(int)obj.type].FirstIndex;
                dd.IndexType = VT_UINT32;
                pContext->DrawIndexed(dd);
            }
        }
    }

private:
    void UploadCB(IDeviceContext* pContext, const Constants& cb) {
        void* pData = nullptr;
        pContext->MapBuffer(m_pConstantBuffer, MAP_WRITE, MAP_FLAG_DISCARD, pData);
        if (pData) { std::memcpy(pData, &cb, sizeof(cb)); pContext->UnmapBuffer(m_pConstantBuffer, MAP_WRITE); }
    }

    void UploadLineCB(IDeviceContext* pContext, const LineConstants& lc) {
        void* pData = nullptr;
        pContext->MapBuffer(m_pLineCB, MAP_WRITE, MAP_FLAG_DISCARD, pData);
        if (pData) { std::memcpy(pData, &lc, sizeof(lc)); pContext->UnmapBuffer(m_pLineCB, MAP_WRITE); }
    }
};