// The two plates have different centers, aspect ratios and radial bounds.
// wallpaper.xy selects each state: 0 classic, 1 path, negative gallery ID.
Texture2D<float4> core : register(t2);
Texture2D<float4> closedStroke : register(t3);
Texture2D<float4> openStroke : register(t4);
Texture2D<float4> emission : register(t5);

float3 cloud(float2 texels) {
    float2 uv = (float2(955, 500) + texels) / float2(1536, 1024);
    float edge = min(min(uv.x, uv.y), min(1 - uv.x, 1 - uv.y));
    float3 cleared = scene.SampleLevel(linearClamp, uv, 0).rgb;
    // Sample the original fine filaments only outside the two UI rectangles.
    // The clean plate supplies the interior and isolates the cloud from the terrain.
    float2 body = abs(texels - float2(10, 44)) - float2(336, 230);
    float2 title = abs(texels - float2(4, -286)) - float2(142, 49);
    float mask = smoothstep(0, 20, min(max(body.x, body.y), max(title.x, title.y)));
    float energy = max(cleared.r, cleared.b);
    mask *= smoothstep(.055, .23, energy) * smoothstep(-620, -590, texels.x);
    float3 detail = emission.SampleLevel(linearClamp, uv, 0).rgb;
    return lerp(cleared, detail, mask) * smoothstep(0, .019, edge);
}

float3 restingCloud(float2 texels) {
    float2 uv = (float2(168, 120) + texels) / float2(312, 228);
    float3 src = core.SampleLevel(linearClamp, uv, 0).rgb;
    // Estimate the sky behind the small source so real wallpaper shows
    // through the translucent wisps without a visible rectangular border.
    float3 sky = lerp(float3(23, 18, 38), float3(61, 40, 77), pow(saturate(uv.y), 2.2)) / 255;
    float edge = min(min(uv.x, uv.y), min(1 - uv.x, 1 - uv.y));
    float3 glow = max(0, src - sky);
    float alpha = saturate(.10 + max(glow.r, glow.b) * 1.65);
    return (glow + sky * alpha) * smoothstep(0, .055, edge);
}

static const float flowSpan = .16;

// Sample progressively farther out so the original filaments travel inward.
// The two layers hand off at zero weight, including at the 60 s clock wrap.
float3 inflow(float2 ray, float rho, float angle, float t, float3 base) {
    float phase = frac(geometry.w * .5 + .19 * sin(angle * .3436117) + .08 * sin(angle * .9326603));
    float3 a = cloud(ray * (rho + flowSpan * (phase - .39)));
    float3 b = cloud(ray * (rho + flowSpan * (frac(phase + .5) - .39)));
    // Keep a single filament in focus for more of its path.
    float3 flow = lerp(a, b, smoothstep(.06, .44, abs(phase - .5)));
    float fade = smoothstep(0, .17, t) * (1 - smoothstep(.74, 1, t));
    return lerp(base, flow, fade * .33 * state.w);
}

// Named shapes use the same ray bounds as the file grid and hit test.
// Sample emission on black. Outside the source square there is no gas.
float3 plate(Texture2D<float4> image, float2 p) {
    float2 uv = .5 + p * .5;
    float border = 1 - max(abs(p.x),abs(p.y));
    return image.SampleLevel(linearClamp, saturate(uv), 0).rgb * smoothstep(0,.012,border);
}

float3 galleryFlow(float2 dir, float angle, float rho, float index) {
    float2 ray = dir * lookup(angle, 1 + index).w;
    float3 gas = plate(openStroke, ray * rho);
    float outer = min(.995, lookup(angle, 6 + index).w + .07);
    float depth = (outer - rho) / flowSpan;
    [branch] if (state.w > 0 && depth > 0 && depth < 1) {
        float phase = frac(geometry.w * .5 + .18 * sin(angle * .3436117) + .09 * sin(angle * .9326603));
        float3 a = plate(openStroke, ray * (rho + flowSpan * (phase - .39)));
        float3 b = plate(openStroke, ray * (rho + flowSpan * (frac(phase + .5) - .39)));
        float3 moving = lerp(a,b,smoothstep(.06,.44,abs(phase - .5)));
        float fade = smoothstep(0,.19,depth) * (1 - smoothstep(.72,1,depth));
        gas = lerp(gas, moving, .34 * state.w * fade);
    }
    return gas;
}

float3 ribbons(float2 field, float2 pos, float3 mist) {
    float d = field.x;
    float star = field.y;
    float3 blue = float3(.16, .64, 1);
    float3 rose = float3(1, .24, .52);
    float3 tint = lerp(rose, blue, smoothstep(.42, .91, length(pos)));
    float3 wisps = cloud(float2(380, -254) + 243 * pos);
    float strands = .5 + .5 * sin(27 * d + 11 * wisps.b + 12 * mist.b);
    float glow = exp(-d * d * 6) * (.17 + strands * .18 + .46 * mist.r + .44 * wisps.b);
    float3 light = tint * glow + (mist * .61 + wisps * .35) * exp(-d * d * 2.8);
    return light + float3(1, .46, .38) * exp(-star * star * 6) +
           float3(1, .91, .78) * exp(-star * star * 112);
}

float4 gripStar(float2 delta) {
    float2 q = abs(delta);
    float r2 = dot(q, q);
    float rays = exp(-min(q.x, q.y) * 17 - r2 * 1.6);
    float glow = exp(-r2 * 1.65);
    float hot = exp(-r2 * 14) + rays * 1.23;
    return saturate(float4(float3(.71, .35, .9) * glow + hot, glow + hot));
}

float4 nebulaMain(Vertex v) : SV_Target {
    float2 p = (v.uv - .5) * 800 / geometry.x;
    float r = length(p);
    [branch] if (r > geometry.z) return 0;
    float angle = atan2(p.y, p.x + .00001) * 20.37183272;
    float radius = contourRadius(angle);
    float rho = r / radius;
    [branch] if (rho >= 1) return 0;
    float depth = 1 - rho;
    float2 dir = p / max(r, .001);
    float2 pos = p / lerp(145.17, 384, state.x);
    float2 uv = .5 + pos * .5;
    float open = smoothstep(.10, .95, state.y);
    float2 ray = dir * lookup(angle, 49).w;
    float3 gas = 0;
    [branch] if (open < 1) {
        float3 idle;
        [branch] if (wallpaper.x < 0)
            idle = plate(closedStroke, dir * rho * lookup(angle, 1 - wallpaper.x).w);
        else if (wallpaper.x > 0) {
            float2 field = closedStroke.SampleLevel(linearClamp, uv, 0).rg;
            idle = ribbons(field, pos, cloud(ray * (.78 + .09 * sin(8 * rho))));
        } else {
            idle = restingCloud(dir * rho * lookup(angle, 1).w);
            if (wallpaper.z > 0)
                idle = idle * .72 + cloud(ray * rho) * .82;
        }
        gas = idle * (1 - open);
    }
    [branch] if (open > 0 && wallpaper.y < 0) {
        gas += galleryFlow(dir, angle, rho, -wallpaper.y) * open;
    } else if (open > 0) {
        float3 rim = cloud(ray * rho);
        float outer = lookup(angle, 50).w + .055;
        float progress = (outer - rho) / flowSpan;
        [branch] if (state.w > 0 && progress > 0 && progress < 1)
            rim = inflow(ray, rho, angle, progress, rim);
        float3 surface = rim;
        if (wallpaper.y > 0) {
            float2 field = openStroke.SampleLevel(linearClamp, uv, 0).rg;
            surface = ribbons(field, pos, rim) * .9 + surface * .38;
        }
        gas += surface * open;
    }

    float peak = max(gas.r, max(gas.g, gas.b));
    float veil = 1 - smoothstep(.74, .994, rho);
    float named = lerp(wallpaper.x < 0 ? 1 : 0, wallpaper.y < 0 ? 1 : 0, open);
    veil = lerp(veil, 1 - smoothstep(.43, .85, rho), named);
    float fill = veil * lerp(.05, saturate(.98 - .64 * state.z), open);
    float3 rgb = gas * (1 + accent.rgb * 1.5) + accent.rgb * .23 * fill * (1 - peak);
    float a = saturate(fill + peak * lerp(1.13, 1.8, open));
    float4 result = float4(min(saturate(rgb), a), a) * smoothstep(0, lerp(lerp(.21, .055, open), .036, named), depth);
    if (state.y < .23 && pointer.z > 0) {
        float4 grip = gripStar((v.position.xy - pointer.xy) / pointer.z) * (1 - smoothstep(.08, .23, state.y));
        result = grip + result * (1 - grip.a);
    }
    return result;
}
