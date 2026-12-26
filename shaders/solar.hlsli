// Sample the solar photosphere and the exposed corona separately. The two
// states share a disk radius during the transition so the limb never doubles.
float3 solarTex(float2 p) {
    return scene.SampleLevel(linearClamp, p / float2(1536, 1024), 0).rgb;
}

// Restore the interior from clear sectors at the same optical radius. The
// central falloff is circular. Only the outlying labels need local feathering.
float3 solarDisk(float2 uv, float3 source, float2 unit, float d, bool eclipse) {
    float cover = 1 - smoothstep(.55, .74, d);
    float2 label = (uv - float2(967, 211)) / float2(145, 57);
    cover = max(cover, 1 - smoothstep(1.05, 1.36, length(label)));
    // File and caption centers on the two plates. Round masks avoid straight seams.
    float2 cell = float2(uv.x > 1088.5 ? 1207 : uv.x < 849 ? 728 : 970, uv.y > 541 ? 659 : 423);
    float2 offset = uv - cell;
    float dist = length(offset / float2(98,116));
    cover = max(cover, 1 - smoothstep(1.05, 1.35, dist));
    float2 p = unit * float2(459,432);
    float2 center = eclipse ? float2(957,499) : float2(931,492);
    float angle = atan2(unit.y, unit.x + .00001);
    // Reflect adjacent sectors instead of stretching a single ray across the disk.
    float fold = abs(frac(angle * 1.1140846 + .51) - .5);
    float bend = (fold - .25) * 1.78;
    float2 sector = float2(-cos(bend), sin(bend));
    float2 axes = eclipse ? float2(456,447) : float2(459,432);
    float3 limb = solarTex(center + sector * axes * max(eclipse ? .80 : .75, d));
    float3 grain = solarTex(float2(846,506) + float2(15,152) * sin(p * .009 + p.yx * .003));
    float3 core = (eclipse ? float3(12,12,14) : float3(2,14,44)) / 255;
    float3 fill = lerp(core, grain, .28);
    float2 sector2 = float2(-cos(bend * .83), sin(bend * .83));
    float3 wisps = solarTex(center + sector2 * axes * (.81 + .03 * sin(5 * angle + d * 19) + .03 * d));
    float3 plasma = eclipse ? wisps : float3(.026,.29,1) * wisps.b;
    fill = lerp(fill, plasma, .19 * smoothstep(.25, .75, d));
    fill = lerp(fill, limb, smoothstep(.72, .89, d));
    if (eclipse) {
        float2 ray = (uv - float2(645,181)) / 151;
        fill += float3(.30,.115,.03) * exp(-dot(ray,ray));
    }
    return lerp(source, fill, cover);
}

// Smooth sky estimate behind the filaments, in the coordinates of the plate.
float3 solarSky(float2 uv, bool eclipse) {
    float y = uv.y;
    if (eclipse) {
        float3 night = lerp(float3(12, 12, 16), float3(29, 24, 26), smoothstep(40, 440, y));
        float3 dusk = lerp(float3(142, 84, 53), float3(60, 44, 39), smoothstep(300, 1490, uv.x));
        return lerp(night, dusk, pow(smoothstep(420, 755, y), 1.65) * (1 - smoothstep(700, 810, y))) / 255;
    }
    float3 blue = lerp(float3(5, 12, 30), float3(16, 43, 98), smoothstep(235, 640, y));
    blue = lerp(blue, float3(100, 134, 200), smoothstep(571, 770, y));
    return lerp(blue, float3(27, 55, 119), smoothstep(744, 815, y)) / 255;
}

// Prepare once per device and material. Store the idle state in the unused
// left margin and reserve an extra 64 rows above the expanded corona.
float4 solarBakeMain(Vertex v) : SV_Target {
    bool eclipse = wallpaper.w > 0;
    bool expanded = v.position.x > 310;
    float2 uv = expanded ? v.position.xy - float2(0,64)
                         : v.position.xy - 150 + (eclipse ? float2(235,512) : float2(200,506));
    if (!expanded && v.position.y >= 300) return 0;
    float2 center = expanded ? (eclipse ? float2(957,499) : float2(931,492))
                             : (eclipse ? float2(235,512) : float2(200,506));
    float2 axes = expanded ? (eclipse ? float2(456,447) : float2(459,432))
                           : (eclipse ? float2(90,92) : float2(86,87));
    float2 unit = (uv - center) / axes;
    float d = length(unit);
    // Continue the upper field along the local arc. Farther wisps taper at
    // different heights, including where the original plate runs out of sky.
    float fade = 1;
    if (expanded && !eclipse && uv.y < 30) {
        float h = 30 - uv.y;
        float depth = 22 + 10 * sin(uv.x * .023) + 6 * sin(uv.x * .055);
        fade = 1 - smoothstep(9, 41 + depth, h);
        uv.x += .004 * max(0,h - 16) * max(0,h - 16) * sin(uv.x * .021);
        uv.y = uv.y > 12 ? uv.y : 12 * exp((uv.y - 12) / 12);
    }
    float3 source = solarTex(uv);
    if (expanded && d < 1)
        source = solarDisk(uv, source, unit, d, eclipse);
    float3 sky = solarSky(uv, eclipse);
    float3 excess = max(0, source - sky);
    float energy = eclipse ? excess.r : max(excess.g, excess.b * .86);
    float body = 1 - smoothstep(.994, 1.055, d);
    float alpha = max(body, saturate(energy * 1.68));
    float3 rgb = clamp(source - sky * (1 - alpha), 0, alpha);
    // Suppress the landscape under the lower arcs and fade at the photo boundary.
    float border = min(min(uv.x, 1536 - uv.x), min(uv.y, 1024 - uv.y));
    if (expanded && !eclipse && uv.y < 30) border = min(uv.x, 1536 - uv.x);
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
    return float4(rgb,alpha) * (saturate(edge) * fade);
}

// The field has 40 time rows and wraps at 60 seconds, independently of the
// six-second shimmer. Bilinear filtering gives neighboring strands shared roots.
float bendField(float x, float time) {
    float2 p = float2(x, frac(time) * 40);
    float2 q = floor(p) + smoothstep(0, 1, frac(p));
    return lookup(q.x, 55 + q.y).w;
}

// Reproject an entire bundle of strands into a growing arch. Its two feet
// stay on the limb. The old outer plate is absent even during dark intervals.
float4 novaWave(float d, float angle, float strength) {
    float sector = frac(angle * .159154943 + .5) * 8;
    uint id = (uint)sector & 7;
    float4 arc = lights[id].rect;
    float4 variant = lights[id].shade;
    float h = (d - 1) * arc.z;
    float x = (frac(sector) - .5 - arc.x) * arc.y;
    float4 result = 0;
    [branch] if (arc.w > 0 && abs(x) < 1 && h < 1.52) {
        float envelope = (1 - smoothstep(.66, 1, abs(x))) * (1 - smoothstep(1.04, 1.39, h));
        envelope *= 1 - smoothstep(.395, .50, abs(frac(sector) - .5));
        float lean = variant.z * h + .038 * sin(4 * h + 5 * variant.w + id);
        float sourceAngle = variant.x < .43 ? -2.135 : variant.x < .79 ? -.417 : -.878;
        float span = variant.x < .43 ? .445 : variant.x < .79 ? .395 : .29;
        float phase = sourceAngle + variant.y * x * span + lean;
        float height = variant.x < .43 ? .275 : variant.x < .79 ? .316 : .36;
        float2 samplePoint = float2(931,556) + float2(459,432) * float2(cos(phase),sin(phase)) *
                             (1 + h * height);
        float4 wave = scene.SampleLevel(linearClamp, samplePoint / float2(1536,1088), 0);
        // Keep remapped strands inside the atlas even at their farthest tips.
        envelope *= smoothstep(0, 12, 1536 - samplePoint.x);
        float gain = arc.w * envelope * smoothstep(.994, 1.026, d) * (.6 + .4 * strength);
        result = saturate(wave * gain);
    }
    return result;
}

float4 solarLayer(float2 unit, bool expanded, bool eclipse, float angle) {
    float2 axes = expanded ? (eclipse ? float2(456,447) : float2(459,432))
                           : (eclipse ? float2(90,92) : float2(86,87));
    float2 center = expanded ? (eclipse ? float2(957,499) : float2(931,492)) + float2(0,64) : 150;
    float d = length(unit);
    float2 pos = unit * axes;
    float strength = expanded ? state.w : 0;
    float wave = 0, split = 0;
    bool nova = !eclipse && strength > 0;

    bool moving = strength > 0 && d > (eclipse ? .74 : .31) && (!nova || d < 1.10);
    [branch] if (moving) {
        float t = geometry.w / 60;
        float arc = angle * 20.37183272;
        float a = bendField(arc * .25 + 4 * d, t);
        float b = bendField(arc * .25 - 9 * d + 47, t * 2);
        float2 tangent = float2(-unit.y, unit.x);
        float outer = smoothstep(1.015, 1.16, d);
        float inner = 1 - smoothstep(.84, .99, d);
        float bend = smoothstep(eclipse ? .74 : .31, .82, d) * min(1.45, strength);
        float thread = 1 - smoothstep(.94, .997, d);
        float radial = eclipse ? (.14 + 2.8 * thread + 4 * outer) : (7 * inner + .38);
        float twist = eclipse ? .65 + 7 * outer : .6 + 16 * inner;
        split = eclipse ? .63 : .12 * inner + .02 + .85 * (1 - smoothstep(.66,.80,d));
        pos += (unit * (a * radial) + tangent * (b * twist)) * bend;
        wave = .62 * sin(angle * 5 + t * 125.663706 + 10 * d + a)
             + .38 * sin(angle * 11 - t * 188.49556 - d * 19);
    }
    float4 color = scene.SampleLevel(linearClamp, (unit * axes + center) / float2(1536,1088), 0);
    if (moving) {
        float4 strand = scene.SampleLevel(linearClamp, (pos + center) / float2(1536,1088), 0);
        color = lerp(color, strand, split);
        float shimmer = wave * smoothstep(.81, .99, d) * (.025 + .041 * smoothstep(1.02, 1.14, d));
        if (eclipse) {
            float2 q = (pos + float2(312,318)) / 88;
            shimmer = 2.6 * shimmer + exp(-dot(q,q)) * wallpaper.z * smoothstep(.74,.86,d);
        } else {
            float crest = smoothstep(.56, .98, wave) * smoothstep(1.015, 1.12, d);
            color.rgb += float3(.14,.08,.025) * crest * color.b * strength;
        }
        color.rgb = saturate(color.rgb * (1 + strength * shimmer));
        color.a = max(color.a, max(color.r, max(color.g, color.b)));
    }
    [branch] if (nova && d > .994) {
        color *= 1 - smoothstep(1.006, 1.095, d);
        float4 arch = novaWave(d, angle, strength);
        color = max(color, arch);
    }
    float body = 1 - smoothstep(.994, 1.055, d);
    float opacity = 1 - max(0, state.z) * .55 * body * (1 - smoothstep(.65, 1, d));
    color.rgb = min(color.a, saturate(color.rgb * (1 + accent.rgb * 1.5) + accent.rgb * .18 * body));
    return color * opacity;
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
    // Recover plate coordinates from the fixed contour through the transition.
    float row = eclipse ? 53 : 51;
    float arc = angle * 20.37183272;
    float limit = lerp(lookup(arc, row).w, !eclipse && state.w > 0 ? 1 : lookup(arc, row + 1).w, state.x);
    float2 unit = (p / max(r, .0001)) * (rho * limit) / lerp(idle, full, open);
    float4 color = 0;
    [branch] if (open < 1) color += (1 - open) * solarLayer(unit, false, eclipse, angle);
    [branch] if (open > 0) color += open * solarLayer(unit, true, eclipse, angle);
    color *= 1 - smoothstep(lerp(eclipse ? .80 : .929, .965, smoothstep(.1, .6, max(color.r,color.b))), 1, rho * limit);
    color *= 1 - smoothstep(.98, 1, rho);
    if (state.y < .23 && pointer.z > 0) {
        float4 grip = gripStar((v.position.xy - pointer.xy) / pointer.z) * (1 - smoothstep(.08, .23, state.y));
        grip.rgb *= eclipse ? float3(1,.82,.52) : float3(.68,.92,1);
        color = grip + color * (1 - grip.a);
    }
    return color;
}
