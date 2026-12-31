cbuffer LineConstants
{
    float4x4 viewProj;
    float4x4 model;
    float4   color;
};

struct VSInput
{
    float3 Pos : ATTRIB0;
};

struct PSInput
{
    float4 Pos : SV_POSITION;
};

PSInput VSMain(VSInput VSIn)
{
    PSInput PSIn;
    PSIn.Pos = mul(viewProj, mul(model, float4(VSIn.Pos, 1.0)));
    return PSIn;
}

float4 PSMain(PSInput PSIn) : SV_TARGET
{
    return color;
}