cbuffer Constants
{
    float4x4 viewProj;
    float4x4 lightViewProj;
    float4 lightDir;
    float4 lightColor;
    float4 cameraPos;
    float4 materialParams; // x = unlit flag (>0.5 → unlit)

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

Texture2D ShadowMap;
SamplerComparisonState ShadowSampler;
Texture2D albedoTex;
SamplerState albedoSampler;

struct InstanceData
{
    float4x4 model;
    float4 tint;
    float4x4 normalMatrix;
    float4 material; // x=roughness, y=metallic
};

StructuredBuffer<InstanceData> g_Instances;

struct VSInput
{
    float3 Pos : ATTRIB0;
    float3 Normal : ATTRIB1;
    float3 Color : ATTRIB2;
    float2 UV : ATTRIB3;
    uint InstanceID : SV_InstanceID;
};

struct PSInput
{
    float4 Pos : SV_POSITION;
    float3 Normal : NORMAL;
    float3 Color : COLOR;
    float4 ShadowPos : TEXCOORD0;
    float3 WorldPos : TEXCOORD1;
    float4 Tint : TEXCOORD2;
    float2 UV : TEXCOORD3;
    float2 RoughMetal : TEXCOORD4;
};

PSInput VSMain(in VSInput VSIn)
{
    InstanceData inst = g_Instances[VSIn.InstanceID];
    PSInput PSIn;
    float4 worldPos = mul(inst.model, float4(VSIn.Pos, 1.0));
    PSIn.Pos = mul(viewProj, worldPos);
    float4 nrm4 = mul(inst.normalMatrix, float4(VSIn.Normal, 0.0));
    PSIn.Normal = nrm4.xyz;
    PSIn.Color = VSIn.Color;
    PSIn.ShadowPos = mul(lightViewProj, worldPos);
    PSIn.WorldPos = worldPos.xyz;
    PSIn.Tint = inst.tint;
    PSIn.UV = VSIn.UV;
    PSIn.RoughMetal = inst.material.xy;
    return PSIn;
}

float3 ACESFilm(float3 x)
{
    return saturate((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14));
}

float4 PSMain(in PSInput PSIn) : SV_Target
{
    float4 texCol = albedoTex.Sample(albedoSampler, PSIn.UV);
    float3 baseColor = PSIn.Color * PSIn.Tint.rgb * texCol.rgb;

    if (materialParams.x > 0.5)
    {
        return float4(baseColor, 1.0);
    }

    float3 N = normalize(PSIn.Normal);
    float3 L = normalize(-lightDir.xyz);
    float3 V = normalize(cameraPos.xyz - PSIn.WorldPos);

    float roughness = saturate(PSIn.RoughMetal.x);
    float metallic = saturate(PSIn.RoughMetal.y);

    float specPower = lerp(512.0, 4.0, roughness);
    float3 F0 = lerp(float3(0.04, 0.04, 0.04), baseColor, metallic);
    float3 diffuseColor = baseColor * (1.0 - metallic);

    float3 skyColor = float3(0.20, 0.24, 0.32);
    float3 groundColor = float3(0.10, 0.11, 0.13);
    float hemi = N.y * 0.5 + 0.5;
    float3 ambient = lerp(groundColor, skyColor, hemi) * baseColor * (1.0 - metallic * 0.7) * 1.6
                   + baseColor * 0.06 * (1.0 - metallic * 0.5);

    float NdotL = max(dot(N, L), 0.0);
    float3 diffuse = NdotL * lightColor.rgb * diffuseColor;
    float3 H = normalize(L + V);
    float spec = pow(max(dot(N, H), 0.0), specPower);
    float3 specular = spec * lightColor.rgb * F0;

    float shadow = 1.0;
    float3 projCoords = PSIn.ShadowPos.xyz / PSIn.ShadowPos.w;
    projCoords.xy = projCoords.xy * 0.5 + 0.5;
    projCoords.y = 1.0 - projCoords.y;
    if (projCoords.z < 1.0 && projCoords.x > 0.0 && projCoords.x < 1.0 && projCoords.y > 0.0 && projCoords.y < 1.0)
    {
        float bias = max(0.005 * (1.0 - NdotL), 0.0005);
        float shadowSum = 0.0;
        float2 texelSize = 1.0 / float2(2048, 2048);
        for (int x = -1; x <= 1; ++x)
            for (int y = -1; y <= 1; ++y)
                shadowSum += ShadowMap.SampleCmpLevelZero(ShadowSampler, projCoords.xy + float2(x, y) * texelSize, projCoords.z - bias);
        shadow = shadowSum / 9.0;
    }

    float3 finalColor = ambient + (diffuse + specular) * shadow;

    int pCount = (int) pointCount.x;
    for (int pointIndex = 0; pointIndex < pCount && pointIndex < 4; ++pointIndex)
    {
        float3 plPos = pointPos[pointIndex].xyz;
        float radius = pointPos[pointIndex].w;
        float3 plCol = pointColor[pointIndex].rgb;
        float intensity = pointColor[pointIndex].a;
        float3 toL = plPos - PSIn.WorldPos;
        float dist = length(toL);
        float att = saturate(1.0 - dist / max(radius, 0.001));
        att = att * att;
        if (att <= 0.0)
            continue;
        float3 Lp = toL / max(dist, 0.0001);
        float NdotLp = max(dot(N, Lp), 0.0);
        float3 pdiff = NdotLp * plCol * diffuseColor * intensity * att;
        float3 Hp = normalize(Lp + V);
        float pspec = pow(max(dot(N, Hp), 0.0), specPower) * intensity * att;
        finalColor += pdiff + pspec * plCol * F0;
    }

    int sCount = (int) spotCount.x;
    for (int spotIndex = 0; spotIndex < sCount && spotIndex < 2; ++spotIndex)
    {
        float3 slPos = spotPos[spotIndex].xyz;
        float radius = spotPos[spotIndex].w;
        float3 sdir = normalize(spotDir[spotIndex].xyz);
        float3 slCol = spotColor[spotIndex].rgb;
        float intensity = spotColor[spotIndex].a;
        float innerCos = spotParams[spotIndex].x;
        float outerCos = spotParams[spotIndex].y;
        float3 toFrag = PSIn.WorldPos - slPos;
        float dist = length(toFrag);
        float att = saturate(1.0 - dist / max(radius, 0.001));
        att = att * att;
        if (att <= 0.0)
            continue;
        float3 toFragDir = toFrag / max(dist, 0.0001);
        float cosA = dot(toFragDir, sdir);
        float spotFactor = saturate((cosA - outerCos) / max(innerCos - outerCos, 0.0001));
        if (spotFactor <= 0.0)
            continue;
        float3 Lp = -toFragDir;
        float NdotLp = max(dot(N, Lp), 0.0);
        float3 pdiff = NdotLp * slCol * diffuseColor * intensity * att * spotFactor;
        float3 Hp = normalize(Lp + V);
        float pspec = pow(max(dot(N, Hp), 0.0), specPower) * intensity * att * spotFactor;
        finalColor += pdiff + pspec * slCol * F0;
    }

    int aCount = (int) areaCount.x;
    for (int areaIndex = 0; areaIndex < aCount && areaIndex < 2; ++areaIndex)
    {
        float3 alPos = areaPos[areaIndex].xyz;
        float radius = areaPos[areaIndex].w;
        float3 adir = normalize(areaDir[areaIndex].xyz);
        float3 alCol = areaColor[areaIndex].rgb;
        float intensity = areaColor[areaIndex].a;
        float3 toFrag = PSIn.WorldPos - alPos;
        float dist = length(toFrag);
        float att = saturate(1.0 - dist / max(radius, 0.001));
        att = att * att;
        if (att <= 0.0)
            continue;
        float3 toFragDir = toFrag / max(dist, 0.0001);
        float side = saturate(dot(toFragDir, adir));
        if (side <= 0.0)
            continue;
        float3 Lp = -toFragDir;
        float NdotLp = max(dot(N, Lp), 0.0);
        float3 pdiff = NdotLp * alCol * diffuseColor * intensity * att * side;
        float3 Hp = normalize(Lp + V);
        float pspec = pow(max(dot(N, Hp), 0.0), specPower) * intensity * att * side;
        finalColor += pdiff + pspec * alCol * F0;
    }

    float rim = pow(1.0 - saturate(dot(N, V)), 3.0);
    finalColor += rim * float3(0.25, 0.45, 0.55) * 0.12;

    finalColor = ACESFilm(finalColor);
    return float4(finalColor, 1.0);
}