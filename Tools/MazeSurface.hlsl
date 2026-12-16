// P is relative to the maze origin in centimetres. The material returns
// linear albedo and a fill multiplier to keep unlit turns navigable.
float cellSize = Dimensions.x;
float wallHeight = Dimensions.y;
float fixtureWidth = Dimensions.z;
float fixtureDepth = Fixture.x;
bool wall = abs(N.z) < 0.5;
bool roof = N.z < -0.5;
float2 uv = wall ? float2(abs(N.x) > 0.5 ? P.y : P.x, P.z) : P.xy;
float2 footprint = max(fwidth(uv), 0.01);
float2 tile = wall ? float2(100, 50) : (roof ? 100.0 : 50.0);
float2 grid = uv / tile;
if (wall) grid.x += frac(floor(grid.y) * 0.5);

// A different value per slab and a fine mineral aggregate, attenuated at distance.
float variation = frac(52.982 * frac(dot(floor(grid), float2(0.06711, 0.00584))));
float3 seed = frac(floor(uv.xyx * 2) * float3(0.1031, 0.1030, 0.0973));
seed += dot(seed, seed.yzx + 33.33);
float grit = frac((seed.x + seed.y) * seed.z);
float grain = (grit - 0.5) * saturate(1 - max(footprint.x, footprint.y) * 1.5);
float2 edge = (0.5 - abs(frac(grid) - 0.5)) * tile;
float2 joint = saturate((0.55 - edge) / footprint + 0.5) * saturate(1.5 / footprint);
float bevel = saturate(1 - abs(min(edge.x, edge.y) - 0.95) / 0.45);
float finish = (0.90 + variation * 0.20 + grain * 0.18 + bevel * 0.18)
    * (1 - 0.70 * max(joint.x, joint.y));

if (roof)
{
    // Recognize the underside of a lamp, independent of the ceiling height.
    if (abs(wallHeight - P.z - fixtureDepth) < 0.5)
    {
        float2 d = abs(frac(P.xy / cellSize) - 0.5) * cellSize * (64.0 / fixtureWidth);
        float radius = max(d.x, d.y);
        float glass = 1 - smoothstep(25, 27, radius);
        if (abs(radius - 29) < 0.8) return float4(0.88, 0.50, 0.20, 0.62);
        return float4(lerp(float3(0.08, 0.07, 0.06), LampColor.rgb, glass), 0.3 + 4 * glass);
    }
    return float4(float3(0.28, 0.32, 0.33) * finish, 0.34);
}
if (!wall)
{
    // Exposed wall tops in the overhead inspection view retain the warm stone.
    if (P.z > 1) return float4(0.67, 0.56, 0.41, 0.55);
    return float4(float3(0.13, 0.18, 0.20) * finish, 0.36);
}

// Glazed teal dado, double brass rail, dark skirting and cornice.
float z = P.z;
float3 paint = z < 100 ? float3(0.038, 0.22, 0.23) : float3(0.67, 0.56, 0.41);
if (z < 12 || z > wallHeight - 18 || (z > 98 && z < 110))
{
    paint = float3(0.065, 0.105, 0.11);
    finish = 1;
}
if (abs(z - 101) < 1 || abs(z - 107) < 2)
    paint = float3(0.92, 0.48, 0.12);
float contact = 0.48 + 0.52 * saturate(min(z, wallHeight - z) / 48);
float fill = 0.30 + dot(N.xy, float2(0.11, -0.05));
return float4(paint * finish * contact, fill);
