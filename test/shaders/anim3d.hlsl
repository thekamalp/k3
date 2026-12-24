// Simple 3d vertex and pixel shaders

struct VS_IN {
    float3 pos : POSITION;
    float4 norm : NORMAL;
    float4 tang : TANGENT;
    uint4 bone_id : BLENDINDICES;
    float4 bone_weight : BLENDWEIGHT;
};

struct SKY_VS_IN {
    float2 pos : POSITION;
    float2 texcoord : TEXCOORD0;
};

struct SKY_VS2PS {
    float4 pos : SV_POSITION;
    float3 view_coord : TEXCOORD0;
};

struct TERRAIN_VS_IN {
    float3 pos : POSITION;
    float4 norm : NORMAL;
    float4 tang : TANGENT;
};

struct VS2PS {
    float4 pos : SV_POSITION;
    float3 light : COLOR0;
    float3 cam : COLOR1;
    float3 zenith : COLOR2;
    float2 texcoord : TEXCOORD0;
};

struct attrib_t {
    float4 normal;  // normal in (x, y, z); u in w
    float4 tangent; // v in  x; tangent in (y, z, w)
};

struct skin_t {
    uint4 bone_id;
    float4 weights;
};

static const uint LIGHT_TYPE_POINT = 0;
static const uint LIGHT_TYPE_DIRECTIONAL = 1;
static const uint LIGHT_TYPE_SPOT = 2;

struct light_t {
    float3 position;
    float intensity;
    float3 color;
    float decay_start;
    uint light_type;
    uint decay_type;
    uint cast_shadows;
    float spot_angle;
};

struct bone_t {
    row_major float4x4 bone_mat;
    row_major float4x4 ibone_mat;
};

cbuffer camera : register(b0)
{
    row_major float4x4 ivp;
    row_major float4x4 vp;
    float3 view_zenith;
    uint sky_map_index;
}

SamplerState sampleLinear : register(s0);

static const uint OBJ_FLAG_VISIBLE = 0x00000001;

struct object_t {
    row_major float4x4 world;
    row_major float4x4 iworld;
    float3 diffuse_color;
    float roughness_factor;
    float metalness_factor;
    uint diffuse_map_index;
    uint normal_map_index;
    uint roughness_map_index;
    uint metalness_map_index;
    uint height_map_index;
    uint vert_start;
    uint bone_mat_start;
    uint bone_tex_index;
    // anim_coord.x is the coordinate for the first frame
    // anim_coord.y is the coordinate for the second frame
    // anim_coord.z is the interpolation between the two
    float3 anim_coord;
    uint bone_start;
    uint num_bones;
    uint index_start;
    uint num_indices;
    uint flags;
};

struct indirect_arg_t {
    uint obj_id;
    uint num_indices_per_inst;
    uint num_inst;
    uint start_index;
    uint start_vert;
    uint start_inst;
};

cbuffer object : register(b1)
{
    uint obj_id;
}

struct pbr_t {
    float3 albedo;
    float metalness;
    float roughness;
    float3 cam_dir;
    float3 normal;
    float3 light_dir;
    float3 light_color;
    float3 zenith;
};

StructuredBuffer<object_t> obj_prop : register(t0);

Texture2DArray<float4> texture_set[] : register(t3);

StructuredBuffer<light_t> light : register(t1);

RWStructuredBuffer<bone_t> bone : register(u2);

RWStructuredBuffer<indirect_arg_t> draw_args : register(u0);
RWByteAddressBuffer draw_count : register(u1);

VS2PS vs_main(VS_IN i)
{
    // Get the vertex position in model space
    float3 model_vert_pos = i.pos;
    // if there is skinning, transform by each of the bones
    if (i.bone_weight[0] >= 0.1) {
        float3 accum_vert_pos = float3(0.0, 0.0, 0.0);
        uint b;
        for (b = 0; b < 4; b += 1) {
            float4x4 bone_mat = bone[obj_prop[obj_id].bone_mat_start + i.bone_id[b]].bone_mat;
            accum_vert_pos += i.bone_weight[b] * mul(bone_mat, float4(model_vert_pos, 1.0)).xyz;
        }
        model_vert_pos = accum_vert_pos;
    }
    // transform to world space
    float3 world_vert_pos = mul(obj_prop[obj_id].world, float4(model_vert_pos, 1.0)).xyz;

    // Compute the light and camera directions in world space
    float3 world_light_pos = light[0].position;
    float3 world_light_dir;
    if (light[0].light_type == LIGHT_TYPE_DIRECTIONAL) {
        world_light_dir = world_light_pos;
    } else {
        world_light_dir = world_light_pos - world_vert_pos;
    }
    world_light_dir = normalize(world_light_dir);
    
    // For the camera, get the position as a homogenuous coordinate, and do w divide to get to world space
    float4 homog_cam_pos = mul(ivp, float4(0.0, 0.0, 1.0, 0.0));
    float3 world_cam_pos = homog_cam_pos.xyz / homog_cam_pos.w;
    float3 world_cam_dir = normalize(world_cam_pos - world_vert_pos);
    
    // The zenith points in +z axis in world space
    float3 world_zenith_dir = float3(0.0, 0.0, 1.0);
    
    // Transform model space
    float4x4 iworld = obj_prop[obj_id].iworld;
    float3 model_light_dir = mul(iworld, float4(world_light_dir, 0.0)).xyz;
    float3 model_cam_dir = mul(iworld, float4(world_cam_dir, 0.0)).xyz;
    float3 model_zenith_dir = mul(iworld, float4(world_zenith_dir, 0.0)).xyz;
    
    // if there is skinning, transform light/camera/zenith by inverse of each bone
    if (i.bone_weight[0] >= 0.1) {
        float3 accum_light_dir = float3(0.0, 0.0, 0.0);
        float3 accum_cam_dir = float3(0.0, 0.0, 0.0);
        float3 accum_zenith_dir = float3(0.0, 0.0, 0.0);
        uint b;
        for (b = 0; b < 4; b += 1) {
            float4x4 ibone_mat = bone[obj_prop[obj_id].bone_mat_start + i.bone_id[b]].ibone_mat;
            accum_light_dir += i.bone_weight[b] * mul(ibone_mat, float4(model_light_dir, 0.0)).xyz;
            accum_cam_dir += i.bone_weight[b] * mul(ibone_mat, float4(model_cam_dir, 0.0)).xyz;
            accum_zenith_dir += i.bone_weight[b] * mul(ibone_mat, float4(model_zenith_dir, 0.0)).xyz;
        }
        model_light_dir = accum_light_dir;
        model_cam_dir = accum_cam_dir;
        model_zenith_dir = accum_zenith_dir;
    }
    
    // Generate the outputs
    VS2PS o;
    // Multiply the vertex by view-proojection matrix
    o.pos = mul(vp, float4(world_vert_pos, 1.0));
    
    // Create tangent space matrix
    float3 normal = i.norm.xyz;
    float3 tangent = i.tang.yzw;
    float3 bitangent = cross(tangent, normal);
    float3x3 tan_mat = float3x3(tangent, bitangent, normal);
    
    // Transform light and camera directions to tangent space
    o.light = mul(tan_mat, model_light_dir);
    o.cam = mul(tan_mat, model_cam_dir);
    o.zenith = mul(tan_mat, model_zenith_dir);
    o.texcoord = float2(i.norm.w, i.tang.x);
    return o;
}

// Physically based redeering
// This code is adopted from Nadrin/PBR
// https://github.com/Nadrin/PBR/blob/master/data/shaders/hlsl/pbr.hlsl

// MIT License
// 
// Copyright (c) 2017-2018 Michał Siejak
// 
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
// 
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
// 
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

static const float PI = 3.141592654;
static const float Epsilon = 0.00001;

// Constant normal incidence Fresnel actor for all dielectrics
static const float3 Fdielectric = 0.04;

// Schlick's approximation of the Fresnel factor
float3 fresnelSchlick(float3 F0, float cosTheta)
{
    return F0 + (1.0 - F0) * pow(1.0 - cosTheta, 5.0);
}

// GGX/Townbridge-Reitz normal distribution function
// Uses Disney's reparametrization of alpha = roughness ^ 2
float ndfGGX(float cosLh, float roughness)
{
    float alpha = roughness * roughness;
    float alphaSq = alpha * alpha;
    
    float denorm = (cosLh * cosLh) * (alphaSq - 1.0) + 1.0;
    return alphaSq / (PI * denorm * denorm);
}

// Single term for separable Schlick-GGX below
float gaSchlickG1(float cosTheta, float k)
{
    return cosTheta / (cosTheta * (1.0 - k) + k);
}

// Schlick-GGX approximation of geometric attenuation function using Smith's method
float gaSchlickGGX(float cosLi, float cosLo, float roughness)
{
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return gaSchlickG1(cosLi, k) * gaSchlickG1(cosLo, k);
}

struct ibl_t {
    float3 albedo;
    float3 normal;
    float3 zenith;
    float3 cam_dir;
    float3 light_dir;
    float metalness;
};

float3 gen_ibl(ibl_t i)
{
    // Fresnel reflectance at normal incidence (for metals use albedo color)
    float3 F0 = lerp(Fdielectric, i.albedo, i.metalness);

    // Outgoing light direction (towards camera)
    float3 Lo = i.cam_dir;
    float cosLo = max(0.0, dot(i.normal, Lo));

    // Ambient lighting (IBL)
    //float3 sky_color = float3(0.0, 0.125, 0.25);
    //float3 horizon_color = float3(0.25, 0.25, 0.25);
    //float3 ground_color = float3(0.25, 0.125, 0.0);
    //
    //// Compute the irradiance using 3 colors, for sky, ground and horizon
    //// we scale each based on the normal relatice to teh zenith
    //float sky_factor = max(0.0, dot(i.zenith, i.normal));
    //float ground_factor = max(0.0, dot(-i.zenith, i.normal));
    //float horizon_factor = 1.0 - sky_factor - ground_factor;
    //float3 irradiance = sky_factor * sky_color + horizon_factor * horizon_color + ground_factor * ground_color;
    
    float3 world_zenith_dir = float3(0.0, 0.0, 1.0);
    float3 world_light_dir = light[0].position; // This should be the sun, which is a directional light
    float hcoord = 0.5 * dot(world_light_dir, world_zenith_dir) + 0.5;

    float hoffset = dot(i.light_dir, i.cam_dir);
    hoffset = 0.05 * (hoffset - 1.0);
    
    float3 sky_coord;
    sky_coord.x = hcoord + hoffset;
    sky_coord.y = max(0.0, 1.0 - dot(i.normal, i.zenith));
    sky_coord.z = 0.0;
    float sky_intensity = max(0.25, min(0.75, 4.0 * dot(-i.zenith, i.light_dir)));
    float3 sky_color = sky_intensity * texture_set[sky_map_index].Sample(sampleLinear, sky_coord).xyz;
    float3 ground_color = float3(0.5, 0.25, 0.0);
    
    float ground_intensity = max(0.5, dot(i.zenith, i.light_dir));
    float ground_factor = ground_intensity * max(0.0, dot(-i.zenith, i.normal));
    float sky_factor = 1.0 - ground_factor;
    
    float3 irradiance = sky_factor * sky_color + ground_factor * ground_color;

    // Calculate Fresnel term for ambient lighting
    float3 Fa = fresnelSchlick(F0, cosLo);
    
    // Get diffuse contribution factor (as wit direct lighting)
    float3 kda = lerp(1.0 - Fa, 0.0, i.metalness);
    
    float3 diffuseIBL = kda * i.albedo * irradiance;
    
    // Gross simplification, since there is no environment map
    float3 specularIBL = F0 * irradiance;
    
    float3 ambientLighting = diffuseIBL + specularIBL;
    
    return ambientLighting;
}

// Generates final lighting contribution for a given light
float3 gen_pbr(pbr_t i)
{
    // Fresnel reflectance at normal incidence (for metals use albedo color)
    float3 F0 = lerp(Fdielectric, i.albedo, i.metalness);
    
    // Outgoing light direction (towards camera)
    float3 Lo = i.cam_dir;
    
    // Incoming light direction
    float3 Li = i.light_dir;
    // Light radiance
    float3 Lrad = i.light_color;
    
    // Get the zenith direction
    float3 zenith = i.zenith;
    
    // Half vector between Li and Lo
    float3 Lh = normalize(Li + Lo);
    
    // Calculate angles between the surface normal and various light vectors
    float cosLi = max(0.0, dot(i.normal, Li));
    float cosLo = max(0.0, dot(i.normal, Lo));
    float cosLh = max(0.0, dot(i.normal, Lh));

    // Calculate Fresnel term for direct lighting
    float3 F = fresnelSchlick(F0, max(0.0, dot(Lh, Lo)));
    // Calculate normal distribution for specular BRDF
    float D = ndfGGX(cosLh, i.roughness);
    // Calculate geometric attenuation for specular BRDF
    float G = gaSchlickGGX(cosLi, cosLo, i.roughness);

    // Diffuse scattering happens due to light being refracted multiple times by a dielectric medium.
    // Metals on the other hand either relfect or absorb energy, so diffues contribution is always zero.
    // To be energy conserving we must scale diffuse BRDF contrbution based on Fresnel factor and metalness.
    float3 kd = lerp(float3(1.0, 1.0, 1.0) - F, float3(0.0, 0.0, 0.0), i.metalness);
    
    // Lambert diffuse BRDF
    // We don't scale by 1/PI for lighting and material units to be more convenient
    // See https://seblagarde.wordpress.com/2012/01/08/pi-or-not-to-pi-in-game-lighting-equation/
    float3 diffuseBRDF = kd * i.albedo;
    
    // Cook-Torrance specular microfacet BRDF
    float3 specularBRDF = PI * (F * D * G) / max(Epsilon, 4.0 * cosLi * cosLo);

    // Total contribution for this light
    float3 directLigting = (diffuseBRDF + specularBRDF) * Lrad * cosLi;
    
    ibl_t ibl;
    ibl.albedo = i.albedo;
    ibl.cam_dir = i.cam_dir;
    ibl.metalness = i.metalness;
    ibl.normal = i.normal;
    ibl.zenith = i.zenith;
    ibl.light_dir = i.light_dir;
    float3 ambientLighting = gen_ibl(ibl);

    return directLigting + ambientLighting;
}

float4 ps_main(VS2PS i) : SV_Target
{
    float3 uv = float3(i.texcoord, 0.0);
    float3 light_dir = normalize(i.light.xyz);
    float3 cam_dir = normalize(i.cam.xyz);
    float3 zenith = normalize(i.zenith.xyz);
    float3 normal;
    float4 color;
    float roughness = obj_prop[obj_id].roughness_factor;
    float metalness = obj_prop[obj_id].metalness_factor;
    uint diffuse_texture_index = obj_prop[obj_id].diffuse_map_index;
    uint normal_texture_index = obj_prop[obj_id].normal_map_index;
    uint roughness_texture_index = obj_prop[obj_id].roughness_map_index;
    uint metalness_texture_index = obj_prop[obj_id].metalness_map_index;
    if (diffuse_texture_index != 0xffffffff) {
        color = texture_set[diffuse_texture_index].Sample(sampleLinear, uv);
    } else {
        color = float4(obj_prop[obj_id].diffuse_color, 1.0);
    }
    if (normal_texture_index != 0xffffffff) {
        normal.xy = 2.0 * texture_set[normal_texture_index].Sample(sampleLinear, uv).xy - 1.0;
        normal.z = sqrt(1.0 - normal.x * normal.x - normal.y * normal.y);
    } else {
        normal = float3(0.0, 0.0, 1.0);
    }
    if (roughness_texture_index != 0xffffffff && roughness_texture_index == metalness_texture_index) {
        // This is in ORM (Occlusion, Roughness, Metalness) format
        float3 occ_metal_rough = texture_set[roughness_texture_index].Sample(sampleLinear, uv).xyz;
        roughness *= occ_metal_rough.y;
        metalness *= occ_metal_rough.z;
    } else {
        if (roughness_texture_index != 0xffffffff) {
            roughness *= texture_set[roughness_texture_index].Sample(sampleLinear, uv).x;
        }
        if (metalness_texture_index != 0xffffffff) {
            metalness *= texture_set[metalness_texture_index].Sample(sampleLinear, uv).x;
        }
    }

    pbr_t p;
    p.albedo = color.xyz;
    p.cam_dir = cam_dir;
    p.light_color = light[0].color;
    p.light_dir = light_dir;
    p.metalness = metalness;
    p.normal = normal;
    p.roughness = roughness;
    p.zenith = zenith;
    color.rgb = gen_pbr(p);
    color.a = 1.0;

    return color;
}

[numthreads(32, 1, 1)]
void cs_visibility(uint3 dispatch_id : SV_DispatchThreadID)
{
    uint obj_id = dispatch_id.x;
    bool visible = (obj_prop[obj_id].flags & OBJ_FLAG_VISIBLE) ? true : false;
    uint wave_append_count = WaveActiveCountBits(visible);
    if (wave_append_count > 0) {
        uint offset = 0;
        if (WaveIsFirstLane()) {
            draw_count.InterlockedAdd(0, wave_append_count, offset);
        }
        offset = WaveReadLaneFirst(offset);
        offset += WavePrefixCountBits(visible);
        if (visible) {
            draw_args[offset].obj_id = obj_id;
            draw_args[offset].start_index = obj_prop[obj_id].index_start;
            draw_args[offset].num_indices_per_inst = obj_prop[obj_id].num_indices;
            draw_args[offset].start_vert = obj_prop[obj_id].vert_start;
            draw_args[offset].start_inst = 0;
            draw_args[offset].num_inst = 1;
        }
    }
}

float4x4 quat_to_mat(float4 s)
{
    float4x4 mat;
    mat[0][0] = s[3] * s[3] + s[0] * s[0] - s[1] * s[1] - s[2] * s[2];
    mat[0][1] = 2 * s[0] * s[1] - 2 * s[3] * s[2];
    mat[0][2] = 2 * s[0] * s[2] + 2 * s[3] * s[1];
    mat[1][0] = 2 * s[0] * s[1] + 2 * s[3] * s[2];
    mat[1][1] = s[3] * s[3] - s[0] * s[0] + s[1] * s[1] - s[2] * s[2];;
    mat[1][2] = 2 * s[1] * s[2] - 2 * s[3] * s[0];
    mat[2][0] = 2 * s[0] * s[2] - 2 * s[3] * s[1];
    mat[2][1] = 2 * s[1] * s[2] + 2 * s[3] * s[0];
    mat[2][2] = s[3] * s[3] - s[0] * s[0] - s[1] * s[1] + s[2] * s[2];
    mat[3][0] = 0.0;
    mat[3][1] = 0.0;
    mat[3][2] = 0.0;

    mat[0][3] = 0.0;
    mat[1][3] = 0.0;
    mat[2][3] = 0.0;
    mat[3][3] = 1.0;
    return mat;
}

float4x4 pos_to_mat(float3 s)
{
    float4x4 mat;
    mat[0][0] = 1.0;
    mat[0][1] = 0.0;
    mat[0][2] = 0.0;
    mat[0][3] = s[0];
    mat[1][0] = 0.0;
    mat[1][1] = 1.0;
    mat[1][2] = 0.0;
    mat[1][3] = s[1];
    mat[2][0] = 0.0;
    mat[2][1] = 0.0;
    mat[2][2] = 1.0;
    mat[2][3] = s[2];
    mat[3][0] = 0.0;
    mat[3][1] = 0.0;
    mat[3][2] = 0.0;
    mat[3][3] = 1.0;
    return mat;
}

float4x4 scale_to_mat(float3 s)
{
    float4x4 mat;
    mat[0][0] = s[0];
    mat[0][1] = 0.0;
    mat[0][2] = 0.0;
    mat[0][3] = 0.0;
    mat[1][0] = 0.0;
    mat[1][1] = s[1];
    mat[1][2] = 0.0;
    mat[1][3] = 0.0;
    mat[2][0] = 0.0;
    mat[2][1] = 0.0;
    mat[2][2] = s[2];
    mat[2][3] = 0.0;
    mat[3][0] = 0.0;
    mat[3][1] = 0.0;
    mat[3][2] = 0.0;
    mat[3][3] = 1.0;
    return mat;
}

float4x4 inverse(float4x4 m)
{
    float n11 = m[0][0], n12 = m[1][0], n13 = m[2][0], n14 = m[3][0];
    float n21 = m[0][1], n22 = m[1][1], n23 = m[2][1], n24 = m[3][1];
    float n31 = m[0][2], n32 = m[1][2], n33 = m[2][2], n34 = m[3][2];
    float n41 = m[0][3], n42 = m[1][3], n43 = m[2][3], n44 = m[3][3];

    float t11 = n23 * n34 * n42 - n24 * n33 * n42 + n24 * n32 * n43 - n22 * n34 * n43 - n23 * n32 * n44 + n22 * n33 * n44;
    float t12 = n14 * n33 * n42 - n13 * n34 * n42 - n14 * n32 * n43 + n12 * n34 * n43 + n13 * n32 * n44 - n12 * n33 * n44;
    float t13 = n13 * n24 * n42 - n14 * n23 * n42 + n14 * n22 * n43 - n12 * n24 * n43 - n13 * n22 * n44 + n12 * n23 * n44;
    float t14 = n14 * n23 * n32 - n13 * n24 * n32 - n14 * n22 * n33 + n12 * n24 * n33 + n13 * n22 * n34 - n12 * n23 * n34;

    float det = n11 * t11 + n21 * t12 + n31 * t13 + n41 * t14;
    float idet = 1.0f / det;

    float4x4 ret;

    ret[0][0] = t11 * idet;
    ret[0][1] = (n24 * n33 * n41 - n23 * n34 * n41 - n24 * n31 * n43 + n21 * n34 * n43 + n23 * n31 * n44 - n21 * n33 * n44) * idet;
    ret[0][2] = (n22 * n34 * n41 - n24 * n32 * n41 + n24 * n31 * n42 - n21 * n34 * n42 - n22 * n31 * n44 + n21 * n32 * n44) * idet;
    ret[0][3] = (n23 * n32 * n41 - n22 * n33 * n41 - n23 * n31 * n42 + n21 * n33 * n42 + n22 * n31 * n43 - n21 * n32 * n43) * idet;

    ret[1][0] = t12 * idet;
    ret[1][1] = (n13 * n34 * n41 - n14 * n33 * n41 + n14 * n31 * n43 - n11 * n34 * n43 - n13 * n31 * n44 + n11 * n33 * n44) * idet;
    ret[1][2] = (n14 * n32 * n41 - n12 * n34 * n41 - n14 * n31 * n42 + n11 * n34 * n42 + n12 * n31 * n44 - n11 * n32 * n44) * idet;
    ret[1][3] = (n12 * n33 * n41 - n13 * n32 * n41 + n13 * n31 * n42 - n11 * n33 * n42 - n12 * n31 * n43 + n11 * n32 * n43) * idet;

    ret[2][0] = t13 * idet;
    ret[2][1] = (n14 * n23 * n41 - n13 * n24 * n41 - n14 * n21 * n43 + n11 * n24 * n43 + n13 * n21 * n44 - n11 * n23 * n44) * idet;
    ret[2][2] = (n12 * n24 * n41 - n14 * n22 * n41 + n14 * n21 * n42 - n11 * n24 * n42 - n12 * n21 * n44 + n11 * n22 * n44) * idet;
    ret[2][3] = (n13 * n22 * n41 - n12 * n23 * n41 - n13 * n21 * n42 + n11 * n23 * n42 + n12 * n21 * n43 - n11 * n22 * n43) * idet;

    ret[3][0] = t14 * idet;
    ret[3][1] = (n13 * n24 * n31 - n14 * n23 * n31 + n14 * n21 * n33 - n11 * n24 * n33 - n13 * n21 * n34 + n11 * n23 * n34) * idet;
    ret[3][2] = (n14 * n22 * n31 - n12 * n24 * n31 - n14 * n21 * n32 + n11 * n24 * n32 + n12 * n21 * n34 - n11 * n22 * n34) * idet;
    ret[3][3] = (n12 * n23 * n31 - n13 * n22 * n31 + n13 * n21 * n32 - n11 * n23 * n32 - n12 * n21 * n33 + n11 * n22 * n33) * idet;

    return ret;
}

groupshared float4x4 mat[128];
groupshared uint parent[128];

[numthreads(128,1,1)]
void cs_main(uint3 dispatch_id : SV_DispatchThreadID)
{
    const uint MAX_BONES_PER_SLICE = 32;
    uint bone_id = dispatch_id.x;
    uint obj_id = dispatch_id.y;
    uint bone_tex_index = obj_prop[obj_id].bone_tex_index;

    uint num_bones = obj_prop[obj_id].num_bones;

    float4x4 inv_bind_pose;
    if (bone_id < num_bones) {

        // Sample the key frame
        uint bone_in_tex_id = obj_prop[obj_id].bone_start + bone_id;
        uint bone_slice = bone_in_tex_id / MAX_BONES_PER_SLICE;
        uint bone_in_slice = bone_in_tex_id % MAX_BONES_PER_SLICE;
    
#ifdef USE_LOAD
        float4 bone_coord;
        bone_coord.x = 3 * bone_in_slice;
        bone_coord.y = obj_prop[obj_id].anim_coord.x - 0.5;
        bone_coord.z = bone_slice;
        bone_coord.w = 0.0;
        float lerp_amount = frac(obj_prop[obj_id].anim_coord.x - 0.5);
        
        float4 rot_quat0 = texture_set[bone_tex_index].Load(bone_coord);
        bone_coord.x += 1;
        float4 position0 = texture_set[bone_tex_index].Load(bone_coord);
        bone_coord.x += 1;
        float3 scaling0 = texture_set[bone_tex_index].Load(bone_coord).xyz;
        parent[bone_id] = (uint) (position0.w + 0.5);
        bone_coord.y += 1;
        float3 scaling1 = texture_set[bone_tex_index].Load(bone_coord).xyz;
        bone_coord.x -= 1;
        float3 position1 = texture_set[bone_tex_index].Load(bone_coord).xyz;
        bone_coord.x -= 1;
        float4 rot_quat1 = texture_set[bone_tex_index].Load(bone_coord);
        
        float3 scaling = lerp(scaling0, scaling1, lerp_amount);
        float3 position = lerp(position0.xyz, position1, lerp_amount);
        float4 rot_quat = lerp(rot_quat0, rot_quat1, lerp_amount);
        
        float frame_lerp = obj_prop[obj_id].anim_coord.z;
        if (frame_lerp > 0.0) {
            bone_coord.y = obj_prop[obj_id].anim_coord.y - 0.5;
            lerp_amount = frac(obj_prop[obj_id].anim_coord.y - 0.5);
        
            rot_quat0 = texture_set[bone_tex_index].Load(bone_coord);
            bone_coord.x += 1;
            position0 = texture_set[bone_tex_index].Load(bone_coord);
            bone_coord.x += 1;
            scaling0 = texture_set[bone_tex_index].Load(bone_coord).xyz;
            parent[bone_id] = (uint) (position0.w + 0.5);
            bone_coord.y += 1;
            scaling1 = texture_set[bone_tex_index].Load(bone_coord).xyz;
            bone_coord.x -= 1;
            position1 = texture_set[bone_tex_index].Load(bone_coord).xyz;
            bone_coord.x -= 1;
            rot_quat1 = texture_set[bone_tex_index].Load(bone_coord);
            
            scaling1 = lerp(scaling0, scaling1, lerp_amount);
            position1 = lerp(position0.xyz, position1, lerp_amount);
            rot_quat1 = lerp(rot_quat0, rot_quat1, lerp_amount);
            
            scaling = lerp(scaling, scaling1, frame_lerp);
            position = lerp(position.xyz, position1, frame_lerp);
            rot_quat = lerp(rot_quat, rot_quat1, frame_lerp);
        }
#else
        float3 bone_coord;
        bone_coord.x = (((float) 3 * bone_in_slice) + .5);
        bone_coord.y = obj_prop[obj_id].anim_coord.x;
        bone_coord.z = bone_slice;
    
        float4 rot_quat = texture_set[bone_tex_index].SampleLevel(sampleLinear, bone_coord, 0.0);
        bone_coord.x += 1.0;
        float4 position = texture_set[bone_tex_index].SampleLevel(sampleLinear, bone_coord, 0.0);
        bone_coord.x += 1.0;
        float3 scaling = texture_set[bone_tex_index].SampleLevel(sampleLinear, bone_coord, 0.0).xyz;
        parent[bone_id] = (uint) (position.w + 0.5);
    
        float frame_lerp = obj_prop[obj_id].anim_coord.z;
        if (frame_lerp > 0.0) {
            bone_coord.y = obj_prop[obj_id].anim_coord.y;
            float3 scaling1 = texture_set[bone_tex_index].SampleLevel(sampleLinear, bone_coord, 0.0).xyz;
            bone_coord.x -= 1.0;
            float3 position1 = texture_set[bone_tex_index].SampleLevel(sampleLinear, bone_coord, 0.0).xyz;
            bone_coord.x -= 1.0;
            float4 rot_quat1 = texture_set[bone_tex_index].SampleLevel(sampleLinear, bone_coord, 0.0);
            scaling = lerp(scaling, scaling1, frame_lerp);
            position.xyz = lerp(position.xyz, position1, frame_lerp);
            rot_quat = lerp(rot_quat, rot_quat1, frame_lerp);
        }
#endif
        rot_quat = normalize(rot_quat);
    
        // Load the inverse bind pose matrix
        uint4 pose_coord;
        pose_coord.x = 3 * bone_in_slice;
        pose_coord.y = 0;
        pose_coord.z = bone_slice;
        pose_coord.w = 0;

        inv_bind_pose[0] = texture_set[bone_tex_index].Load(pose_coord);
        pose_coord.x += 1;
        inv_bind_pose[1] = texture_set[bone_tex_index].Load(pose_coord);
        pose_coord.x += 1;
        inv_bind_pose[2] = texture_set[bone_tex_index].Load(pose_coord);
        inv_bind_pose[3] = float4(0.0, 0.0, 0.0, 1.0);
    
        float4x4 cur_mat;
        cur_mat = scale_to_mat(scaling);
        cur_mat = mul(quat_to_mat(rot_quat), cur_mat);
        cur_mat = mul(pos_to_mat(position.xyz), cur_mat);
        mat[bone_id] = cur_mat;
    }

    uint i;
    // loop through log2(max_bones)
    for (i = 0; i < 7; i++) {
        uint parent_id = ~0;
        uint new_parent = ~0;
        float4x4 new_mat = (float4x4) 0;

        GroupMemoryBarrierWithGroupSync();
        if (bone_id < num_bones) {
            parent_id = parent[bone_id];
            if (parent_id < num_bones) {
                new_parent = parent[parent_id];
                new_mat = mul(mat[parent_id], mat[bone_id]);
            }
        }

        GroupMemoryBarrierWithGroupSync();
        if (bone_id < num_bones && parent_id < num_bones) {
            parent[bone_id] = new_parent;
            mat[bone_id] = new_mat;
        }
    }
    
    if (bone_id < num_bones) {
        mat[bone_id] = mul(mat[bone_id], inv_bind_pose);

        bone[obj_prop[obj_id].bone_mat_start + bone_id].bone_mat = mat[bone_id];
        bone[obj_prop[obj_id].bone_mat_start + bone_id].ibone_mat = inverse(mat[bone_id]);
    }
}

SKY_VS2PS sky_vs(SKY_VS_IN i)
{
    SKY_VS2PS o;
    o.pos = float4(i.pos, 0.0, 1.0);
    o.view_coord.xy = i.texcoord.xy;
    
    float3 world_zenith_dir = float3(0.0, 0.0, 1.0);
    float3 world_light_dir = light[0].position;  // This should be the sun, which is a directional light
    o.view_coord.z = 0.5 * dot(world_light_dir, world_zenith_dir) + 0.5;
    return o;
}

float4 sky_ps(SKY_VS2PS i) : SV_TARGET
{
    //float3 view_dir = normalize(float3(i.view_coord.xy, -1.0));
    float4 clip_view_pos = float4(i.view_coord.xy, 1.0, 1.0);
    float4 homog_view_pos = mul(ivp, clip_view_pos);
    float3 world_view_pos = homog_view_pos.xyz / homog_view_pos.w;
    
    float4 homog_cam_pos = mul(ivp, float4(0.0, 0.0, 1.0, 0.0));
    float3 world_cam_pos = homog_cam_pos.xyz / homog_cam_pos.w;
    
    float3 world_cam_dir = normalize(world_view_pos - world_cam_pos);
    float3 world_zenith_dir = float3(0.0, 0.0, 1.0);
    
    float hcoord = i.view_coord.z;

    float3 world_light_dir = light[0].position; // This should be the sun, which is a directional light
    float hoffset = dot(world_light_dir, world_cam_dir);
    hoffset = 0.05 * (1.0 - hcoord) * (1.0 - hcoord) * (hoffset - 1.0);
    
    float4 color;
    // The true sun radius (~0.27 degrees) generally looks too small for most usable projections
    // Use a styleized radius that is larger
    //float sun_size = 0.999989;  // true sun size, roughly 0.27 degrees radius
    float sun_size = 0.99985; // styleized sun, 1 degrees radius
    if (dot(world_cam_dir, world_light_dir) > sun_size) {
        color = float4(light[0].color, 1.0);
    } else {
        float3 texcoord;
        texcoord.x = hcoord + hoffset;
        texcoord.y = 1.0 - dot(world_cam_dir, world_zenith_dir);
        texcoord.z = 0.0;
    
        color = texture_set[sky_map_index].Sample(sampleLinear, texcoord);
    }

    return color;
}

VS2PS terrain_vs(TERRAIN_VS_IN i)
{
    // Get the vertex position in model space
    float3 model_vert_pos = i.pos;
    // for terrain, it is already in world space
    float3 world_vert_pos = model_vert_pos;

    // Compute the light and camera directions in world space
    float3 world_light_pos = light[0].position;
    float3 world_light_dir;
    if (light[0].light_type == LIGHT_TYPE_DIRECTIONAL) {
        world_light_dir = world_light_pos;
    } else {
        world_light_dir = world_light_pos - world_vert_pos;
    }
    world_light_dir = normalize(world_light_dir);
    
    // For the camera, get the position as a homogenuous coordinate, and do w divide to get to world space
    float4 homog_cam_pos = mul(ivp, float4(0.0, 0.0, 1.0, 0.0));
    float3 world_cam_pos = homog_cam_pos.xyz / homog_cam_pos.w;
    float3 world_cam_dir = normalize(world_cam_pos - world_vert_pos);
    
    // The zenith points in +z axis in world space
    float3 world_zenith_dir = float3(0.0, 0.0, 1.0);

    // model and world space are the same
    float3 model_light_dir = world_light_dir;
    float3 model_cam_dir = world_cam_dir;
    float3 model_zenith_dir = world_zenith_dir;
    
    // Generate the outputs
    VS2PS o;
    // Multiply the vertex by view-proojection matrix
    o.pos = mul(vp, float4(world_vert_pos, 1.0));
    
    // Create tangent space matrix
    float3 normal = i.norm.xyz;
    float3 tangent = i.tang.yzw;
    float3 bitangent = cross(tangent, normal);
    float3x3 tan_mat = float3x3(tangent, bitangent, normal);
    
    // Transform light and camera directions to tangent space
    o.light = mul(tan_mat, model_light_dir);
    o.cam = mul(tan_mat, model_cam_dir);
    o.zenith = mul(tan_mat, model_zenith_dir);
    o.texcoord = float2(i.norm.w, i.tang.x);
    return o;
}

float4 terrain_ps(VS2PS i) : SV_Target
{
    float3 uv = float3(i.texcoord, 0.0);
    float3 light_dir = normalize(i.light.xyz);
    float3 cam_dir = normalize(i.cam.xyz);
    float3 zenith = normalize(i.zenith.xyz);
    float3 normal;
    float4 color;
    uint diffuse_texture_index = 0;
    uint normal_texture_index = 1;
    uint rotate_texture_index = 2;
    if (rotate_texture_index != 0xffffffff) {
        float3 uv2;
        uv2.xy = 17.0 * uv.xy / 7.0;
        uv2.z = uv.z;
        float rot_amount = texture_set[rotate_texture_index].Sample(sampleLinear, uv2).x;
        rot_amount = trunc(24.0 * rot_amount);
        rot_amount = rot_amount / 24.0;
        rot_amount = rot_amount * 2 * 3.14159;
        float c = cos(rot_amount);
        float s = sin(rot_amount);
        float2x2 rot_mat = float2x2(c, -s, s, c);
        uv.xy = mul(rot_mat, uv.xy);
    }
    if (diffuse_texture_index != 0xffffffff)
    {
        color = texture_set[diffuse_texture_index].Sample(sampleLinear, uv);
    } else {
        color = float4(1.0, 0.0, 0.0, 1.0);
    }
    if (normal_texture_index != 0xffffffff)
    {
        normal.xy = 2.0 * texture_set[normal_texture_index].Sample(sampleLinear, uv).xy - 1.0;
        normal.z = sqrt(1.0 - normal.x * normal.x - normal.y * normal.y);
    } else {
        normal = float3(0.0, 0.0, 1.0);
    }

    pbr_t p;
    p.albedo = color.xyz;
    p.cam_dir = cam_dir;
    p.light_color = light[0].color;
    p.light_dir = light_dir;
    p.metalness = 0.0;
    p.normal = normal;
    p.roughness = 0.95;
    p.zenith = zenith;
    color.rgb = gen_pbr(p);
    color.a = 1.0;

    return color;
}

VS2PS vs_fur(VS_IN i)
{
    // Get the vertex position in model space
    float3 model_vert_pos = i.pos;
    // if there is skinning, transform by each of the bones
    if (i.bone_weight[0] >= 0.1) {
        float3 accum_vert_pos = float3(0.0, 0.0, 0.0);
        uint b;
        for (b = 0; b < 4; b += 1) {
            float4x4 bone_mat = bone[obj_prop[obj_id].bone_mat_start + i.bone_id[b]].bone_mat;
            accum_vert_pos += i.bone_weight[b] * mul(bone_mat, float4(model_vert_pos, 1.0)).xyz;
        }
        model_vert_pos = accum_vert_pos;
    }

    // offset the vertex by a small amount in the direction of the normal
    float height_scale = 0.01;
    model_vert_pos += height_scale * i.norm.xyz;

    // transform to world space
    float3 world_vert_pos = mul(obj_prop[obj_id].world, float4(model_vert_pos, 1.0)).xyz;

    // Compute the light and camera directions in world space
    float3 world_light_pos = light[0].position;
    float3 world_light_dir;
    if (light[0].light_type == LIGHT_TYPE_DIRECTIONAL) {
        world_light_dir = world_light_pos;
    } else {
        world_light_dir = world_light_pos - world_vert_pos;
    }
    world_light_dir = normalize(world_light_dir);
    
    // For the camera, get the position as a homogenuous coordinate, and do w divide to get to world space
    float4 homog_cam_pos = mul(ivp, float4(0.0, 0.0, 1.0, 0.0));
    float3 world_cam_pos = homog_cam_pos.xyz / homog_cam_pos.w;
    float3 world_cam_dir = normalize(world_cam_pos - world_vert_pos);
    
    // The zenith points in +z axis in world space
    float3 world_zenith_dir = float3(0.0, 0.0, 1.0);
    
    // Transform model space
    float4x4 iworld = obj_prop[obj_id].iworld;
    float3 model_light_dir = mul(iworld, float4(world_light_dir, 0.0)).xyz;
    float3 model_cam_dir = mul(iworld, float4(world_cam_dir, 0.0)).xyz;
    float3 model_zenith_dir = mul(iworld, float4(world_zenith_dir, 0.0)).xyz;
    
    // if there is skinning, transform light/camera/zenith by inverse of each bone
    if (i.bone_weight[0] >= 0.1) {
        float3 accum_light_dir = float3(0.0, 0.0, 0.0);
        float3 accum_cam_dir = float3(0.0, 0.0, 0.0);
        float3 accum_zenith_dir = float3(0.0, 0.0, 0.0);
        uint b;
        for (b = 0; b < 4; b += 1) {
            float4x4 ibone_mat = bone[obj_prop[obj_id].bone_mat_start + i.bone_id[b]].ibone_mat;
            accum_light_dir += i.bone_weight[b] * mul(ibone_mat, float4(model_light_dir, 0.0)).xyz;
            accum_cam_dir += i.bone_weight[b] * mul(ibone_mat, float4(model_cam_dir, 0.0)).xyz;
            accum_zenith_dir += i.bone_weight[b] * mul(ibone_mat, float4(model_zenith_dir, 0.0)).xyz;
        }
        model_light_dir = accum_light_dir;
        model_cam_dir = accum_cam_dir;
        model_zenith_dir = accum_zenith_dir;
    }
    
    // Generate the outputs
    VS2PS o;
    // Multiply the vertex by view-proojection matrix
    o.pos = mul(vp, float4(world_vert_pos, 1.0));
    
    // Create tangent space matrix
    float3 normal = i.norm.xyz;
    float3 tangent = i.tang.yzw;
    float3 bitangent = cross(tangent, normal);
    float3x3 tan_mat = float3x3(tangent, bitangent, normal);
    
    // Transform light and camera directions to tangent space
    o.light = mul(tan_mat, model_light_dir);
    o.cam = mul(tan_mat, model_cam_dir);
    o.zenith = mul(tan_mat, model_zenith_dir);
    o.texcoord = float2(i.norm.w, i.tang.x);
    return o;
}

float3 ParallaxOcclusionMapping(float3 texcoord, float3 cam_dir, uint heightmap_texture_index)
{
    // Adaptive layer count, which increases at steep/grazing angles
    float min_layers = 16.0;
    float max_layers = 32.0;
    float cam_z = abs(dot(float3(0.0, 0.0, 1.0), cam_dir));
    float num_layers = lerp(max_layers, min_layers, cam_z);
    float discard_threshold = lerp(0.6, 0.8, cam_z);
    float layer_depth = discard_threshold / num_layers;
    float cur_layer = 0.0;
    
    // calculate uv offset per layer
    float height_scale = 0.01;
    float2 P = cam_dir.xy / cam_dir.z * height_scale;
    float2 delta_tex_coord = P / num_layers;
    
    //float2 delta_tex_coord = float2(1.0 / 2048.0, 1.0 / 2048.0);
    //float height_scale = 0.01;
    //float2 P = (cam_dir.xy / cam_dir.z * height_scale) / delta_tex_coord;
    //float num_layers = clamp(sqrt(dot(P, P)), 2.0, 16.0);
    //
    //float layer_depth = 0.8 / num_layers;
    //float cur_layer = 0.0;
    
    float3 cur_tex_coord = texcoord;
    // invert height map so 0.0 is highest point, 1.0 is lowest
    float prev_depth = 1.0;
    float cur_depth = 1.0 - texture_set[heightmap_texture_index].Sample(sampleLinear, cur_tex_coord).x;
    
    // Ray march through the height layeers until we hit the surface
    [loop]
    while (cur_layer < cur_depth) {
        cur_tex_coord.xy -= delta_tex_coord;
        // TODO: need to fix the mipmap level if mipmapping is enabled
        prev_depth = cur_depth;
        cur_depth = 1.0 - texture_set[heightmap_texture_index].Sample(sampleLinear, cur_tex_coord).x;
        cur_layer += layer_depth;
        if (cur_layer >= discard_threshold) {
            discard;
        }
    }
    
    // compute the previous texture coordinates
    float2 prev_tex_coord = cur_tex_coord.xy + delta_tex_coord;
    
    cur_depth = cur_depth - cur_layer;
    prev_depth = prev_depth - cur_layer + layer_depth;
    
    // interpolate between the previous and current depth to get an exact intersection point
    float weight = cur_depth / (cur_depth - prev_depth);
    cur_tex_coord.xy = prev_tex_coord * weight + cur_tex_coord.xy * (1.0 - weight);
    cur_tex_coord.z = cur_layer;
    
    return cur_tex_coord;
}

struct fur_t {
    float3 albedo;
    float3 normal;     // Surface normal
    float3 tangent;    // Strand direction normalized
    float height;      // Strand height normalized to 0.0 (root) to 10 (tip)
    float shift_noise; // per-strand random noise
    float3 cam_dir;
    float3 light_dir;
    float3 light_color;
    float3 zenith;
};

float3 shift_tangent(float3 T, float3 N, float shift)
{
    return normalize(T + shift * N);
}

// Kajiya-Kay Anisotropic Specular
float strand_specular(float3 T, float3 V, float3 L, float exponent)
{
    float3 H = normalize(L + V);
    float TdotH = dot(T, H);
    float sinTH = sqrt(max(0.0, 1.0 - TdotH * TdotH));
    float dir_attten = smoothstep(-1.0, 0.0, TdotH);
    return dir_attten * pow(sinTH, exponent);
}

float3 gen_fur(fur_t i)
{
    float3 scale_albedo = max(0.0, dot(i.light_dir, i.normal)) * i.albedo;

    // Wrapped Macro diffuse (prevents harsh black terminator lines
    float wrap_diffuse = saturate((dot(i.normal, i.light_dir) + 0.5) / 1.5);
    
    // Blend macro normal diffuse with Kajiya-Kay strand diffuse
    float TdotL = dot(i.tangent, i.light_dir);
    float sinTL = sqrt(max(0.0, 1.0 - TdotL * TdotL));
    float3 diffuse = scale_albedo * lerp(wrap_diffuse, sinTL, 0.35);
    
    // Dual sihfted specular highlights (Marschner style)
    float3 t1 = shift_tangent(i.tangent, i.normal, -0.15 + i.shift_noise * 0.1);
    float3 t2 = shift_tangent(i.tangent, i.normal,  0.15 + i.shift_noise * 0.1);
    
    // TODO: the tangent vector is really pointing up...for this reason, I need to negate light or cam dir
    float spec1 = strand_specular(t1, i.cam_dir, -i.light_dir, 64.0) * 0.4;              // Sharp primary (white)
    float3 spec2 = strand_specular(t2, i.cam_dir, -i.light_dir, 16.0) * 0.3 * i.albedo; // Broad seconary (tinted)
    float3 specular = (spec1 + spec2) * i.height;  // mask specular near roots
    
    // subsurface scattering/ back light
    float back_light = pow(saturate(dot(i.cam_dir, -i.light_dir)), 3.0);
    float back_light_vis = (dot(i.cam_dir, i.normal) < 0.125) ? 1.0 : 0.0;
    float3 transmission = i.albedo * back_light * back_light_vis * i.height;
    
    // rot-to-tip self shadowing ((AO)
    float ao = lerp(0.75, 1.0, i.height);
    
    // Combine
    float3 direct_light = (diffuse + specular + transmission) * i.light_color;

    ibl_t ibl;
    ibl.albedo = i.albedo;
    ibl.cam_dir = i.cam_dir;
    ibl.metalness = 0.0;
    ibl.normal = i.normal;
    ibl.zenith = i.zenith;
    ibl.light_dir = i.light_dir;
    float3 indirect_light = gen_ibl(ibl);
    
    return (direct_light + indirect_light) * ao;

}

float4 ps_fur(VS2PS i) : SV_Target
{
    float3 uv = float3(i.texcoord, 0.0);
    float3 light_dir = normalize(i.light.xyz);
    float3 cam_dir = normalize(i.cam.xyz);
    float3 zenith = normalize(i.zenith.xyz);

    float3 normal;
    float4 color;
    float roughness = obj_prop[obj_id].roughness_factor;
    float metalness = obj_prop[obj_id].metalness_factor;
    uint diffuse_texture_index = obj_prop[obj_id].diffuse_map_index;
    uint normal_texture_index = obj_prop[obj_id].normal_map_index;
    uint roughness_texture_index = obj_prop[obj_id].roughness_map_index;
    uint metalness_texture_index = obj_prop[obj_id].metalness_map_index;
    if (diffuse_texture_index != 0xffffffff) {
        color = texture_set[diffuse_texture_index].Sample(sampleLinear, uv);
    } else {
        color = float4(obj_prop[obj_id].diffuse_color, 1.0);
    }
    if (normal_texture_index != 0xffffffff) {
        normal.xy = 2.0 * texture_set[normal_texture_index].Sample(sampleLinear, uv).xy - 1.0;
        normal.z = sqrt(1.0 - normal.x * normal.x - normal.y * normal.y);
    } else {
        normal = float3(0.0, 0.0, 1.0);
    }
    if (roughness_texture_index != 0xffffffff && roughness_texture_index == metalness_texture_index) {
        // This is in ORM (Occlusion, Roughness, Metalness) format
        float3 occ_metal_rough = texture_set[roughness_texture_index].Sample(sampleLinear, uv).xyz;
        roughness *= occ_metal_rough.y;
        metalness *= occ_metal_rough.z;
    } else {
        if (roughness_texture_index != 0xffffffff) {
            roughness *= texture_set[roughness_texture_index].Sample(sampleLinear, uv).x;
        }
        if (metalness_texture_index != 0xffffffff) {
            metalness *= texture_set[metalness_texture_index].Sample(sampleLinear, uv).x;
        }
    }
    
    if (obj_prop[obj_id].height_map_index != 0xffffffff) {
        uv = ParallaxOcclusionMapping(uv, cam_dir, obj_prop[obj_id].height_map_index);
    }
    
    float2x2 rot2x2 = float2x2(normalize(ddx(uv.xy)), normalize(ddy(uv.xy)));
    
    fur_t fur;
    fur.albedo = color.xyz;
    fur.cam_dir = cam_dir;
    fur.height = 1.0 - uv.z;
    fur.light_color = light[0].color;;
    fur.light_dir = light_dir;
    fur.normal = normal;
    fur.shift_noise = 0.15;
    fur.tangent = float3(0.0, 0.0, 1.0);
    fur.zenith = zenith;
    color.xyz = gen_fur(fur);
    color.w = 1.0;
    
    //float color_scale = lerp(1.5, 0.9, uv.z);
    //
    //pbr_t p;
    //p.albedo = color.xyz;
    //p.cam_dir = cam_dir;
    //p.light_color = light[0].color;
    //p.light_dir = light_dir;
    //p.metalness = metalness;
    //p.normal = normal;
    //p.roughness = roughness;
    //p.zenith = zenith;
    //color.rgb = color_scale * gen_pbr(p);
    //color.a = uv.z;

    return color;
}
