// Build-time probe for a premultiplied-alpha pixel shader. Not a widget asset.
float4 main(float2 uv : TEXCOORD0) : SV_Target {
    const float distanceToEdge = 0.5 - length(uv - 0.5);
    const float alpha = saturate(distanceToEdge / max(fwidth(distanceToEdge), 1e-5) + 0.5);
    return float4(float3(0.42, 0.72, 0.92) * alpha, alpha);
}
