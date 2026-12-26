// Sample the solar photosphere and the exposed corona separately. The two
// states share a disk radius during the transition so the limb never doubles.
float3 solarTex(float2 p) {
    return scene.SampleLevel(linearClamp, p / float2(1536, 1024), 0).rgb;
}

float rectDistance(float2 p, float2 size) {
    float2 d = abs(p) - size;
    return max(d.x, d.y);
}

// Keep only the material of the reference. Fill the gallery's labels and
// icons with quiet plasma sampled from an unobstructed strip between columns.
float3 solarDisk(float2 uv, float3 source, bool eclipse) {
    float2 p = uv - (eclipse ? float2(957,499) : float2(931,492));
    float d = length(p / float2(460, 440));
    float noise = solarTex(float2(848, 496) + float2(14, 145) * sin(uv * .025 + uv.yx * .013)).b;
    float2 box = abs(uv - float2(967,545)) - float2(238,130);
    float cells = length(max(0,box)) - 92;
    // The fold-down corner of the right-hand file sits above the other two.
    cells = min(cells, rectDistance(uv - float2(1207,399), float2(61,74)));
    cells = min(cells, rectDistance(uv - float2(724,401), float2(84,69)));
    float title = rectDistance(uv - float2(965, 216), float2(eclipse ? 128 : 112, 47));
    float cover = 1 - smoothstep(0, 26, min(cells, title));
    [branch] if (cover > 0) {
        float2 patch = float2(845, 518) + float2(17, 166) * sin(.012 * uv + .006 * uv.yx + noise);
        float3 grain = solarTex(patch);
        float3 quiet = eclipse ? float3(12, 12, 14) : float3(2, 15, 47);
        float3 fill = (quiet / 255 * .58 + grain * .42) * (1 + d * d * (eclipse ? .47 : 1.20));
        // Rebuild the radial light gradient towards the limb without a rectangular cutout.
        float3 plasma = solarTex(float2(929 + 120 * sin(.01 * uv.x + d + noise), 818 + 19 * sin(.017 * uv.y + 5 * noise)));
        fill = lerp(fill, plasma, smoothstep(.58, 1, d) * .55);
        if (eclipse)
            fill += float3(.28,.11,.025) * exp(-length(uv-float2(645,181)) / 112);
        else
            fill = float3(.052, .33, 1) * fill.b;
        source = lerp(source, fill, cover);
    }
    return source;
}

// Smooth sky estimate behind the filaments, in the coordinates of the plate.
float3 solarSky(float2 uv, bool eclipse) {
    float y = uv.y;
    if (eclipse) {
        float3 night = lerp(float3(12, 12, 16), float3(29, 24, 26), smoothstep(40, 440, y));
        float3 dusk = lerp(float3(142, 84, 53), float3(60, 44, 39), smoothstep(300, 1490, uv.x));
        return lerp(night, dusk, pow(smoothstep(420, 755, y), 1.65) * (1 - smoothstep(700, 810, y))) / 255;
    }
    float3 blue = lerp(float3(5, 13, 33), float3(13, 39, 91), smoothstep(180, 574, y));
    blue = lerp(blue, float3(95, 128, 196), smoothstep(580, 748, y));
    return lerp(blue, float3(18, 45, 93), smoothstep(732, 825, y)) / 255;
}

float4 solarLayer(float2 unit, bool expanded, bool eclipse, float angle) {
    float2 center = expanded ? (eclipse ? float2(957, 499) : float2(931, 492))
                             : (eclipse ? float2(235, 512) : float2(200, 506));
    float2 axes = expanded ? (eclipse ? float2(456, 447) : float2(459, 432))
                           : (eclipse ? float2(90, 92) : float2(86, 87));
    float2 uv = center + unit * axes;
    float d = length(unit);
    float3 source = solarTex(uv);
    if (expanded && d < 1)
        source = solarDisk(uv, source, eclipse);
    float3 sky = solarSky(uv, eclipse);
    float3 excess = max(0, source - sky);
    float energy = eclipse ? excess.r : max(excess.g, excess.b * .86);
    float body = 1 - smoothstep(.994, 1.055, d);
    float alpha = max(body, saturate(energy * 1.68));
    float3 rgb = clamp(source - sky * (1 - alpha), 0, alpha);
    // Suppress the landscape under the lower arcs and fade at the photo boundary.
    float border = min(min(uv.x, 1536 - uv.x), min(uv.y, 1024 - uv.y));
    float edge = smoothstep(0, 13, border);
    float bright = smoothstep(.15, .55, energy);
    // Let the diffuse haze die out before the plate ends, retaining the fine arcs.
    edge *= lerp(smoothstep(0, eclipse ? 51 : 26, border), 1, bright);
    if (expanded) {
        float lower = smoothstep(614, 700, uv.y) * smoothstep(1.005, 1.055, d);
        float flame = eclipse ? (source.r - 1.62 * source.g) : (source.b + .35 * source.g);
        float trace = eclipse ? smoothstep(.155,.235,flame) : smoothstep(1.019,1.081,flame);
        edge *= lerp(1, trace, lower);
        edge *= smoothstep(318, 364, uv.x);
        float terrain = smoothstep(647, 700, uv.y) * smoothstep(1.035, 1.085, d);
        if (eclipse) edge *= 1 - terrain * smoothstep(1.03,1.12,d);
        else edge *= 1 - terrain * (1 - smoothstep(.72,.93,source.g)) * smoothstep(1.12,1.24,d);
        edge *= 1 - smoothstep(1.12, 1.185, d) * smoothstep(767, 797, uv.y);
    } else {
        edge *= 1 - smoothstep(1.19, 1.45, d) * smoothstep(558, 620, uv.y);
    }
    edge *= lerp(1, smoothstep(.018, .075, energy), 1 - body);
    if (expanded && state.w > 0) {
        // Integral cycles per minute keep all phases continuous at the clock wrap.
        float t = geometry.w * 1.04719755;
        float phase = angle * 5 + t * 2 + sin(angle * 3 - t);
        float wave = .62 * sin(phase + 10 * d) + .38 * sin(11 * angle - t * 3 - d * 19);
        float band = smoothstep(.81, .99, d);
        float shimmer = wave * band * (.047 + .081 * smoothstep(1.02, 1.14, d));
        if (eclipse) {
            float2 q = (uv - float2(645, 181)) / 88;
            float pulse = exp(-dot(q,q)) * (.24 * sin(t) + .04 * sin(2 * t));
            shimmer = 1.9 * shimmer + pulse * smoothstep(.73, .86, d);
        }
        // Hot plasma can already be white. Animate the adjacent blue filaments
        // as a highlight travels along each arc without moving the silhouette.
        float crest = smoothstep(.56, .98, wave) * smoothstep(1.015, 1.12, d);
        if (!eclipse) rgb += float3(.14,.08,.025) * crest * energy * state.w;
        rgb = saturate(rgb * (1 + state.w * shimmer));
        alpha = max(alpha, max(rgb.r, max(rgb.g, rgb.b)));
    }
    float opacity = 1 - max(0, state.z) * .55 * body * (1 - smoothstep(.65, 1, d));
    rgb = saturate(rgb * (1 + accent.rgb * 1.5) + accent.rgb * .18 * body);
    return float4(min(rgb, alpha), alpha) * (saturate(edge) * opacity);
}

float4 solarMain(Vertex v) : SV_Target {
    float2 p = (v.uv - .5) * 800 / geometry.x;
    float r = length(p);
    [branch] if (r > geometry.z) return 0;
    float angle = atan2(p.y, p.x + .00001);
    float rho = r / contourRadius(angle * 20.37183272);
    [branch] if (rho >= 1) return 0;
    bool eclipse = wallpaper.w > 0;
    float open = smoothstep(.06, .94, state.y);
    float2 idle = (eclipse ? float2(90,92) : float2(86,87)) / 150;
    float2 full = eclipse ? float2(456,447) / 580 : float2(459,432) / 640;
    // The clipping contour follows the outer loops. Restore the original plate
    // coordinates before sampling, including on interpolated user contours.
    float row = eclipse ? 53 : 51;
    float arc = angle * 20.37183272;
    float limit = lerp(lookup(arc, row).w, lookup(arc, row + 1).w, state.x);
    float2 unit = (p / max(r, .0001)) * (rho * limit) / lerp(idle, full, open);
    float4 color = 0;
    [branch] if (open < 1) color += (1 - open) * solarLayer(unit, false, eclipse, angle);
    [branch] if (open > 0) color += open * solarLayer(unit, true, eclipse, angle);
    color *= 1 - smoothstep(lerp(eclipse ? .80 : .929, .965, smoothstep(.1, .6, max(color.r,color.b))), 1, rho * limit);
    color *= 1 - smoothstep(.98, 1, rho);
    if (state.y < .23) {
        float4 grip = gripStar((v.position.xy - pointer.xy) / pointer.z) * (1 - smoothstep(.08, .23, state.y));
        grip.rgb *= eclipse ? float3(1,.82,.52) : float3(.68,.92,1);
        color = grip + color * (1 - grip.a);
    }
    return color;
}
