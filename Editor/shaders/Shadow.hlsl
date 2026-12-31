cbuffer Constants
{
    float4x4 viewProj;
    float4x4 lightViewProj;
    float4 lightDir;
    float4 lightColor;
    float4 cameraPos;
    float4 materialParams;

    float4 pointPos[4];
    float4 pointColor[4];
    float4 pointCount;

    float4 spotPos[2];
    float4 spotDir[2];
    float4 spotColor[2];
    float4 spotParams[2];
    float4 spotCount;

    float4 areaPos[2];
    float4 areaDir[2];
    float4 areaColor[2];
    float4 areaParams[2];
    float4 areaCount;
};

struct InstanceData
{
    float4x4 model;
    float4 tint;
    float4x4 normalMatrix; // не используется в shadow, но должен совпадать по layout
    float4 material; // не используется в shadow, но должен совпадать по layout
};

StructuredBuffer<InstanceData> g_Instances;

struct VSInput
{
    float3 Pos : ATTRIB0;
    uint InstanceID : SV_InstanceID;
};

float4 main(in VSInput VSIn) : SV_POSITION
{
    InstanceData inst = g_Instances[VSIn.InstanceID];
    return mul(lightViewProj, mul(inst.model, float4(VSIn.Pos, 1.0)));
}