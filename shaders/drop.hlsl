// Data in 800-unit drawing coordinates; color in the LUT uses 8-bit RGB units.
struct Pigment { float4 rect; float4 shade; float4 rotation; };
cbuffer Params : register(b0) {
    float4 state; // spread, elapsed fraction, transparency adjustment, optical blur
    float4 pointer; // xy, wave time, units per pixel
    float4 accent;
    float4 wallpaper; // UV origin, extent
    float4 geometry; // optical scale, custom shape flag, maximum radius
    Pigment lights[9];
    float4 contour[32];
};
Texture2D<float4> optics : register(t0);
Texture2D<float4> scene : register(t1);
SamplerState linearClamp : register(s0);

struct Vertex { float2 uv : TEXCOORD0; float4 position : SV_Position; };
Vertex vsMain(uint id : SV_VertexID) {
    Vertex v;
    v.uv = float2((id << 1) & 2, id & 2);
    v.position = float4(v.uv * float2(2,-2) + float2(-1,1),0,1);
    return v;
}

float4 lookup(float x, float y) {
    return optics.SampleLevel(linearClamp,(float2(x,y)+.5)/float2(128,96),0);
}
float3 material(float2 uv, float angle, float depth, float offset) {
    float2 g = clamp(uv/2.08+.5,0,1)*23;
    float3 base = lookup(g.x,offset+g.y).rgb;
    float band = pow(saturate(depth/.128),1./1.68)*23;
    float3 rim = lookup(angle,offset+24+band).rgb;
    return lerp(rim,base,smoothstep(.087,.128,depth));
}
float contourRadius(float angle) {
    float radius = lerp(lookup(angle,0).w,lookup(angle,48).w,state.x);
    [branch] if (geometry.y > 0) {
        float a = angle + 128;
        uint lo = (uint)floor(a) & 127, hi = (lo + 1) & 127;
        radius = lerp(contour[lo >> 2][lo & 3], contour[hi >> 2][hi & 3], frac(a));
    }
    return radius;
}
#include "nebula.hlsli"
#include "solar.hlsli"

float4 psMain(Vertex v) : SV_Target {
    float2 p = (v.uv-.5)*800/geometry.x;
    float r = length(p);
    // Outside the outermost possible sample, skip the angle and texture lookups.
    [branch] if (r > geometry.z + pointer.w + .1) return 0;
    float t = state.x;
    float angle = atan2(p.y,p.x+.00001)*20.37183272;
    float radius = contourRadius(angle);
    float dist = radius-r;
    if (dist < -pointer.w) return 0;
    float depth = max(0,dist/radius);
    float2 uv = p/lerp(143,365,t);
    float ripple = 0;
    if (pointer.z < 1) {
        float a = length(p-pointer.xy) - pointer.z*370;
        ripple = sin(a*.24)*exp(-a*a*.00055)*sin(pointer.z*3.14159);
    }
    float3 color = lerp(material(uv,angle,depth,0),material(uv,angle,depth,48),t);
    // Diffuse submerged colors break up and converge on the final icons.
    [branch] if(state.y<.85) {
        [unroll] for (int i=0;i<9;++i) {
            Pigment l = lights[i];
            float2 q = p-l.rect.xy;
            float s = l.rotation.x, c = l.rotation.y;
            float2 axes = float2(q.x*c+q.y*s,-q.x*s+q.y*c)/l.rect.zw;
            color += l.shade.rgb*exp(-.5*dot(axes,axes));
        }
    }
    color = color/255.0 + accent.rgb * smoothstep(0,.15,depth) + .052*ripple;
    float2 normal = p/max(r,1);
    float2 tex = wallpaper.xy + wallpaper.zw*(v.uv - normal*(.032+exp(-depth*30)*.060+.012*ripple));
    float blur = state.w * smoothstep(0,.19,depth)*.036;
    float2 off = blur * wallpaper.zw;
    float3 bg = scene.SampleLevel(linearClamp,tex,0).rgb*.4;
    bg+=.15*(scene.SampleLevel(linearClamp,tex+off,0).rgb+scene.SampleLevel(linearClamp,tex-off,0).rgb);
    off.y = -off.y;
    bg+=.15*(scene.SampleLevel(linearClamp,tex+off,0).rgb+scene.SampleLevel(linearClamp,tex-off,0).rgb);
    float reflection = smoothstep(.001,.036,depth)*(1-smoothstep(.036,.16,depth));
    color=lerp(color,bg,(.015+.05*reflection+.16*max(0,state.z))*accent.w);
    color+=min(0,state.z)*.11;
    float opacity=1-(.021+.56*max(0,state.z))*smoothstep(.0,.08,depth);
    opacity*=saturate(dist/pointer.w+.53);
    return float4(saturate(color)*opacity,opacity);
}
