struct CameraUbo
{
    column_major float4x4 view;
    column_major float4x4 projection;
};
struct MeshPushConstants
{
    column_major float4x4 world;
    float4 light_dir;
    float4 light_color;
    float4 albedo;
};
[[vk::binding(0, 0)]] ConstantBuffer<CameraUbo> camera;
[[vk::binding(0, 1)]] Texture2D<float4> base_color_texture;
[[vk::binding(1, 1)]] SamplerState base_color_sampler;
[[vk::push_constant]] ConstantBuffer<MeshPushConstants> pc;

struct VertexInput
{
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
};
struct VertexOutput
{
    float4 position : SV_Position;
    float3 world_normal : NORMAL0;
    float4 albedo : COLOR0;
    float4 light_dir : TEXCOORD0;
    float4 light_color : TEXCOORD1;
    float2 uv : TEXCOORD2;
};

[shader("vertex")]
VertexOutput vertex_main(VertexInput input)
{
    VertexOutput output;
    float4 world_position = mul(pc.world, float4(input.position, 1.0));
    output.position = mul(camera.projection, mul(camera.view, world_position));
    // Cofactors implement inverse-transpose without expanding push constants.
    float3 c0 = float3(pc.world[0][0], pc.world[1][0], pc.world[2][0]);
    float3 c1 = float3(pc.world[0][1], pc.world[1][1], pc.world[2][1]);
    float3 c2 = float3(pc.world[0][2], pc.world[1][2], pc.world[2][2]);
    float3 normal = cross(c1, c2) * input.normal.x + cross(c2, c0) * input.normal.y + cross(c0, c1) * input.normal.z;
    output.world_normal = normalize(normal * sign(dot(c0, cross(c1, c2))));
    output.albedo = pc.albedo;
    output.light_dir = pc.light_dir;
    output.light_color = pc.light_color;
    output.uv = input.uv;
    return output;
}

[shader("fragment")]
float4 fragment_main(VertexOutput input, bool front_face : SV_IsFrontFace) : SV_Target0
{
    float3 normal = normalize(input.world_normal) * (front_face ? 1.0 : -1.0);
    float diffuse = max(dot(normal, normalize(-input.light_dir.xyz)), 0.0);
    float3 light = input.light_color.rgb * (input.light_color.a + diffuse);
    float4 albedo = base_color_texture.Sample(base_color_sampler, input.uv) * input.albedo;
    return float4(albedo.rgb * light, 1.0);
}
