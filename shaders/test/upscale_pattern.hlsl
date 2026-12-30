// The test pattern of the upscalers (plan F9 Task 3, tests/unit/upscale/UpscaleHarness.cpp has the same function in C++: change
// both together; a test compares them).
//   VSPattern / PSPattern  the inputs of a frame: colour, motion, reactive mask, and depth by the height of the triangle;
//   VSFull / PSSolid       a quad in one colour, drawn after the upscaler;
//   VSFull / PSAverage, PSResolve, PSInputs  the exact upscaler of test_harness.cpp.
cbuffer PatternParams : register(b0, space3)
{
    float4 sizeShift;  // xy output size, zw movement of the pattern in output pixels
    float4 offsetDepth; // xy jitter in clip space, z depth, w pattern: 0 constant, 1 A, 2 B, 3 box
    float4 motionFlags; // xy uv(current) - uv(previous), z 1: the flickering patch is lit, w unused
    float4 solidColor;
};
cbuffer AverageParams : register(b1, space3)
{
    float4 sizes;        // xy render size, zw output size
    float4 jitterFrames; // xy jitter in render pixels, z frames until the last one
};
Texture2D<float4> colorTexture : register(t2, space3);
Texture2D<float> depthTexture : register(t3, space3);
Texture2D<float4> motionTexture : register(t4, space3);
Texture2D<float4> reactiveTexture : register(t5, space3);
Texture2D<float4> sumTexture : register(t6, space3);
Texture2D<float4> countTexture : register(t7, space3);

struct VSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0; // of the output, without the jitter
};

// Covers more than the screen, so that the jitter uncovers no edge.
VSOutput VSPattern(uint id : SV_VertexID)
{
    const float2 ndc = float2(float((id << 1) & 2u), float(id & 2u)) * 4.0 - 2.0;
    VSOutput o;
    o.uv = ndc * float2(0.5, -0.5) + 0.5;
    o.position = float4(ndc + offsetDepth.xy, offsetDepth.z, 1.0);
    return o;
}

VSOutput VSFull(uint id : SV_VertexID)
{
    VSOutput o;
    o.uv = float2(float((id << 1) & 2u), float(id & 2u));
    o.position = float4(o.uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return o;
}

// rgb = linear colour, a = the mask: 0.9 on the flickering patch, the most that Upscaler.h allows. p: output pixels, moving with the pattern.
float4 patternAt(float2 p, float pattern, float lit)
{
    if (pattern < 0.5)
    {
        return float4(0.18, 0.18, 0.18, 0.0);
    }
    if (pattern > 2.5)
    {
        const bool inBox = p.x > 70.3 && p.y > 90.6 && p.x < 151.8 && p.y < 140.2;
        return float4(inBox ? float3(0.8, 0.5, 0.1) : float3(0.05, 0.1, 0.3), 0.0);
    }
    if (pattern > 1.5)
    {
        p = p.yx + float2(31.3, 17.7);
    }
    const float2 t = p - floor(p / 96.0) * 96.0;
    float3 c;
    float mask = 0.0;
    if (t.x < 48.0 && t.y < 48.0) // checker
    {
        const float cell = floor(t.x / 5.37) + floor(t.y / 5.37);
        c = cell - 2.0 * floor(cell / 2.0) > 0.5 ? float3(0.9, 0.7, 0.4) : float3(0.05, 0.05, 0.1);
    }
    else if (t.y < 48.0) // thin lines
    {
        const float s = (t.x + 0.37 * t.y) / 6.1;
        c = s - floor(s) < 0.2 ? float3(0.8, 0.9, 1.0) : float3(0.1, 0.1, 0.1);
    }
    else if (t.x < 48.0) // gradient
    {
        const float g = t.x / 48.0;
        c = float3(g, 1.0 - g, 0.3);
    }
    else // a bright spot, and the patch
    {
        const float2 d = t - float2(72.3, 71.7);
        c = dot(d, d) < 16.8 ? float3(40.0, 36.0, 30.0) : float3(0.2, 0.25, 0.2);
        const float2 e = abs(t - float2(56.2, 87.8));
        if (e.x < 5.1 && e.y < 5.1)
        {
            mask = 0.9;
            c = lit > 0.5 ? float3(2.0, 1.5, 0.5) : c;
        }
    }
    return float4(pattern > 1.5 ? c.zxy : c, mask);
}

struct PatternOutput
{
    float4 color : SV_Target0;
    float4 motion : SV_Target1;
    float4 reactive : SV_Target2;
};

PatternOutput PSPattern(VSOutput input)
{
    const float4 c = patternAt(input.uv * sizeShift.xy - sizeShift.zw, offsetDepth.w, motionFlags.z);
    PatternOutput o;
    o.color = float4(c.rgb, 1.0);
    o.motion = float4(motionFlags.xy, 0.0, 0.0);
    o.reactive = c.aaaa;
    return o;
}

float4 PSSolid(VSOutput input) : SV_Target0
{
    return solidColor;
}

struct AverageOutput
{
    float4 sum : SV_Target0;   // alpha 0: added to what is there (premultiplied blending)
    float4 count : SV_Target1;
};

AverageOutput PSAverage(VSOutput input)
{
    // Where the point of this output pixel (of the last frame) is in this input.
    const float2 uv = input.position.xy / sizes.zw - motionTexture.Load(int3(0, 0, 0)).xy * jitterFrames.z;
    const float2 q = uv * sizes.xy + jitterFrames.xy;
    const float2 texel = floor(q);
    const float2 away = abs(texel + 0.5 - q) / sizes.xy * sizes.zw; // of the sample, in output pixels
    if (any(texel < 0.0) || any(texel >= sizes.xy) || any(away > 0.5))
    {
        discard;
    }
    AverageOutput o;
    o.sum = float4(colorTexture.Load(int3(int2(texel), 0)).rgb, 0.0);
    o.count = float4(1.0, 0.0, 0.0, 0.0);
    return o;
}

float4 PSResolve(VSOutput input) : SV_Target0
{
    const int3 pixel = int3(int2(input.position.xy), 0);
    const float n = countTexture.Load(pixel).x;
    const float3 nearest = colorTexture.Load(int3(int2(input.position.xy / sizes.zw * sizes.xy), 0)).rgb;
    return float4(n > 0.5 ? sumTexture.Load(pixel).rgb / max(n, 1.0) : nearest, 1.0);
}

float4 PSInputs(VSOutput input) : SV_Target0
{
    const int3 texel = int3(int2(input.position.xy / sizes.zw * sizes.xy), 0);
    return float4(depthTexture.Load(texel), motionTexture.Load(texel).xy, reactiveTexture.Load(texel).x);
}
