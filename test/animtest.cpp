// animtest.cpp : Tests animation.
//

#include <k3.h>

#define GPU_ANIMATION
#define EXEC_INDIRECT
#define GPU_INDIRECT_GEN

static const uint32_t OBJ_FLAG_VISIBLE = 0x00000001;

struct camera_t {
    float ivp[16];
    float vp[16];
    float view_zenith[3];
    uint32_t sky_map_index;
};

struct obj_prop_t {
    float world[16];
    float iworld[16];
    float diffuse_color[3];
    float roughness_factor;
    float metalness_factor;
    uint32_t diffuse_map_index;
    uint32_t normal_map_index;
    uint32_t roughness_map_index;
    uint32_t metalness_map_index;
    uint32_t height_map_index;
    uint32_t vert_start;
    uint32_t bone_mat_start;
    uint32_t bone_tex_index;
    // anim_coord[0] is the coordinate for the first frame
    // anim_coord[1] is the coordinate for the second frame
    // anim_coord[2] is the interpolation between the two
    float anim_coord[3];
    uint32_t bone_start;
    uint32_t num_bones;
    uint32_t index_start;
    uint32_t num_indices;
    uint32_t flags;
};

struct indirect_arg_t {
    uint32_t obj_id;
    k3indirectIndexedDrawArg draw;
};

struct terrain_vert_t {
    float pos[3];
    float normal[3];
    float texcoord[2];
    float tang[3];
};

class App
{
private:
    static const uint32_t NUM_VERSIONS = 4;
    static const uint32_t TERRAIN_RES_X = 64;
    static const uint32_t TERRAIN_RES_Y = 64;

    static constexpr float PROJ_ANGLE = 40.0f;

    // AI generated parameters - appears too orange, at too low angles
    //static const uint32_t NUM_SUN_COLORS = 7;
    //static constexpr float SUN_COLOR[NUM_SUN_COLORS][3] = {
    //    { 1.0f, 0.5411f, 0.1686f },   // 0 deg
    //    { 1.0f, 0.6824f, 0.3843f },   // 5 deg
    //    { 1.0f, 0.7686f, 0.5373f },   // 10 deg
    //    { 1.0f, 0.8314f, 0.6588f },   // 20 deg
    //    { 1.0f, 0.8784f, 0.7608f },   // 30 deg
    //    { 1.0f, 0.9255f, 0.8549f },   // 45 deg
    //    { 1.0f, 0.9608f, 0.9333f }    // 90 deg
    //};
    //
    //static constexpr float SUN_COLOR_SIN_ATTITUDE[NUM_SUN_COLORS] = {
    //    0.0f,       // sin 0 deg
    //    0.0872f,    // sin 5 deg
    //    0.1736f,    // sin 10 deg
    //    0.3420f,    // sin 20 deg
    //    0.5,        // sin 30 deg
    //    0.7071f,    // sin 45 deg
    //    1.0         // sin 90 deg
    //};

    static const uint32_t NUM_SUN_COLORS = 9;
    static constexpr float SUN_COLOR[NUM_SUN_COLORS][3] = {
        { 0.0f, 0.0000f, 0.0000f },   // -5 deg
        { 1.0f, 0.2500f, 0.1250f },   // -1 deg
        { 1.0f, 0.2500f, 0.1250f },   // 0 deg
        { 1.0f, 0.5000f, 0.3750f },   // 5 deg
        { 1.0f, 0.7500f, 0.6667f },   // 10 deg
        { 1.0f, 0.8725f, 0.7500f },   // 20 deg
        { 1.0f, 0.9875f, 0.9625f },   // 30 deg
        { 1.0f, 1.0000f, 1.0000f },   // 45 deg
        { 1.0f, 1.0000f, 1.0000f }    // 90 deg
    };
    
    static constexpr float SUN_COLOR_SIN_ATTITUDE[NUM_SUN_COLORS] = {
        -0.0872f,   // sin -5 deg
        -0.0175f,   // sin -1 deg
        0.0f,       // sin 0 deg
        0.0872f,    // sin 5 deg
        0.1736f,    // sin 10 deg
        0.3420f,    // sin 20 deg
        0.5,        // sin 30 deg
        0.7071f,    // sin 45 deg
        1.0         // sin 90 deg
    };

    k3win win;
    k3gfx gfx;
    k3cmdBuf cmd_buf;
    k3fence fence;
    uint64_t version;

    k3surf depth_surf;
    k3gfxState raster_state;
    k3computeState compute_bones;
    k3mesh scene;

    k3buffer sky_vb;
    k3surf sky_color_map;
    k3gfxState sky_state;

    k3buffer terrain_ib;
    k3buffer terrain_vb;
    k3gfxState terrain_state;
    k3surf terrain_diffuse_map;
    k3surf terrain_normal_map;
    k3surf terrain_rotate_map;

    k3gfxState fur_state;

    k3uploadBuffer cb_camera_upload[NUM_VERSIONS];
    k3buffer cb_camera[NUM_VERSIONS];
    k3uploadBuffer cb_light_upload[NUM_VERSIONS];
    k3buffer cb_light[NUM_VERSIONS];
    k3uploadBuffer cb_obj_upload[NUM_VERSIONS];
    k3buffer cb_obj[NUM_VERSIONS];
#ifdef GPU_ANIMATION
    k3buffer cb_bone;
#else
    k3uploadBuffer cb_bone_upload[NUM_VERSIONS];
    k3buffer cb_bone[NUM_VERSIONS];
#endif

#ifdef EXEC_INDIRECT
    k3indirectArgSig indirect_arg_sig;
#ifdef GPU_INDIRECT_GEN
    k3buffer cb_indirect_args;
    k3buffer cb_draw_count;
    k3computeState compute_visibility;
#else
    k3uploadBuffer cb_indirect_args_upload[NUM_VERSIONS];
    k3buffer cb_indirect_args[NUM_VERSIONS];
    uint32_t draw_count;
#endif
#endif

    k3timer timer;

    float eye_distance;
    float eye_rotation_angle;
    float eye_attitude_angle;

    float light_rotation_angle;
    float light_attitude_angle;

    uint32_t last_mouse_x, last_mouse_y;
    uint32_t mouse_button;
    uint32_t anim;
    float anim_transition;
    static const uint32_t ANIM_TRANSITION_TIME_MSEC = 1000;

public:
    App();
    ~App();

    void SetupTerrain(k3uploadBuffer up_ib, k3uploadBuffer up_vb, uint32_t res_x, uint32_t res_y, float width, float height, float* height_map);
    void Setup();
    void UpdateResources(uint32_t v);
    void Keyboard(k3key k, char c, k3keyState state);
    void Display();
    void Resize(uint32_t width, uint32_t height);
    void MouseMove(uint32_t x, uint32_t y);
    void MouseButton(uint32_t x, uint32_t y, uint32_t b, k3keyState state);
    void MouseScroll(uint32_t x, uint32_t y, int32_t vscroll, int32_t hscroll);
    static void K3CALLBACK KeyboardCallback(void* data, k3key k, char c, k3keyState state);
    static void K3CALLBACK DisplayCallback(void* data);
    static void K3CALLBACK ResizeCallback(void* data, uint32_t width, uint32_t height);
    static void K3CALLBACK MouseMoveCallback(void* data, uint32_t x, uint32_t y);
    static void K3CALLBACK MouseButtonCallback(void* data, uint32_t x, uint32_t y, uint32_t b, k3keyState state);
    static void K3CALLBACK MouseScrollCallback(void* data, uint32_t x, uint32_t y, int32_t vscroll, int32_t hscroll);
};


App::App()
{
    Setup();
}

App::~App()
{ }

void App::Setup()
{
    k3gfxObj::PreferLowPowerGPU(true);
    win = k3winObj::CreateWindowed("animtest", 100, 100, 640, 480, 128, 32);

    gfx = win->GetGfx();
    printf("Adapter: %s\n", gfx->AdapterName());
    bool non_norm_sapler_supported = gfx->GetNonNormalizedSamplerSupport();
    if (non_norm_sapler_supported) {
        printf("Non-normalized sampler supported\n");
    } else {
        printf("Non-normalized sampler not supported, update driver\n");
    }

    cmd_buf = gfx->CreateCmdBuf();
    uint32_t view_index = 0;

    _chdir("..\\test\\assets");
    const char* custom_prop_names[] = { "Solid" };
    const char* custom_anim_prop_names[] = { "interesting_number", "interesting_string" };
    k3mesh meshes[2];
    k3meshDesc mdesc = {};
    mdesc.view_index = view_index;
    mdesc.cmd_buf = cmd_buf;
    mdesc.up_buf = NULL;// gfx->CreateUploadBuffer();
    mdesc.name = "african-elephant-exp3a.glb";
    mdesc.num_custom_model_props = 1;
    mdesc.custom_model_prop_name = custom_prop_names;
    mdesc.num_custom_anim_props = 2;
    mdesc.custom_anim_prop_name = custom_anim_prop_names;
    meshes[0] = gfx->CreateMeshAS(&mdesc);
    mdesc.name = "west-african-lionness.glb";
    meshes[1] = gfx->CreateMeshAS(&mdesc);
    k3meshConcatDesc mconcatDesc = { 0 };
    mconcatDesc.meshes = meshes;
    mconcatDesc.num_meshes = 2;
    scene = gfx->CreateMeshConcat(&mconcatDesc);
    k3meshUploadDesc mupDesc = { 0 };
    mupDesc.cmd_buf = cmd_buf;
    mupDesc.gfx = gfx;
    mupDesc.up_buf = gfx->CreateUploadBuffer();
    mupDesc.view_index = mdesc.view_index;
    scene->uploadBuffers(&mupDesc);
    view_index = mupDesc.view_index;

    k3uploadImage sky_color_upload = gfx->CreateUploadImage();
    k3uploadImage terrain_diffuse_upload = gfx->CreateUploadImage();
    k3uploadImage terrain_normal_upload = gfx->CreateUploadImage();
    k3uploadImage terrain_rotate_upload = gfx->CreateUploadImage();
    k3imageObj::LoadFromFile(sky_color_upload, "skycolor.png");
    k3imageObj::LoadFromFile(terrain_diffuse_upload, "brown_mud_leaves_01_diff_1k.dds");
    k3imageObj::LoadFromFile(terrain_normal_upload, "brown_mud_leaves_01_nor_gl_1k.dds");
    k3imageObj::LoadFromFile(terrain_rotate_upload, "voronoi.dds");
    _chdir("..\\..\\bin");

    uint32_t i;
    // if there are any cameras, set window resolution to the first one
    if (scene->getNumCameras()) {
        uint32_t win_width, win_height;
        scene->getCameraResolution(0, &win_width, &win_height);
        win->SetSize(win_width, win_height);
        // set all cameras to have infinite far plane
        for (i = 0; i < scene->getNumCameras(); i++) {
            if (scene->getCameraProjectionType(i) == k3projType::PERSPECTIVE) {
                scene->setCameraFarPlane(i, INFINITY);
            }
        }
    }

    // Make window visible after setting size
    win->SetVisible(true);
    win->SetCursorVisible(true);

    k3resourceDesc rdesc;
    win->GetBackBuffer()->GetResource()->getDesc(&rdesc);
    k3viewDesc vdesc = {};
    rdesc.format = k3fmt::D32_FLOAT;
    depth_surf = gfx->CreateSurface(&rdesc, &vdesc, NULL, NULL);

    eye_distance = 3.0f;
    eye_rotation_angle = 45.0f;
    eye_attitude_angle = 45.0f;
    light_rotation_angle = 45.0f;
    light_attitude_angle = 45.0f;
    fence = gfx->CreateFence();

    k3bufferDesc bdesc = { 0 };
    for (i = 0; i < NUM_VERSIONS; i++) {
        cb_camera_upload[i] = gfx->CreateUploadBuffer();
        cb_camera_upload[i]->MapForWrite(sizeof(camera_t));  // preallocate space
        cb_camera_upload[i]->Unmap();
        bdesc.view_index = view_index++;
        bdesc.size = sizeof(camera_t);
        cb_camera[i] = gfx->CreateBuffer(&bdesc);
    }
    for (i = 0; i < NUM_VERSIONS; i++) {
        cb_light_upload[i] = gfx->CreateUploadBuffer();
        cb_light_upload[i]->MapForWrite(sizeof(k3lightBufferData));  // preallocate space
        cb_light_upload[i]->Unmap();
        bdesc.view_index = view_index++;
        bdesc.size = sizeof(k3lightBufferData);
        bdesc.shader_resource = true;
        bdesc.stride = sizeof(k3lightBufferData);
        cb_light[i] = gfx->CreateBuffer(&bdesc);
    }
    uint32_t num_objects = scene->getNumObjects();
    for (i = 0; i < NUM_VERSIONS; i++) {
        cb_obj_upload[i] = gfx->CreateUploadBuffer();
        cb_obj_upload[i]->MapForWrite(num_objects * sizeof(obj_prop_t));  // preallocate space
        cb_obj_upload[i]->Unmap();
        bdesc.view_index = view_index++;
        bdesc.size = num_objects * sizeof(obj_prop_t);
        bdesc.shader_resource = true;
        bdesc.stride = sizeof(obj_prop_t);
        cb_obj[i] = gfx->CreateBuffer(&bdesc);
    }
    uint32_t num_bones = scene->getNumBones();
    if (num_bones) {
#ifdef GPU_ANIMATION
        bdesc.view_index = view_index++;
        bdesc.size = num_bones * 32 * sizeof(float);
        bdesc.shader_resource = true;
        bdesc.shader_writable = true;
        bdesc.stride = 32 * sizeof(float);
        cb_bone = gfx->CreateBuffer(&bdesc);
#else
        for (i = 0; i < NUM_VERSIONS; i++) {
            cb_bone_upload[i] = gfx->CreateUploadBuffer();
            cb_bone_upload[i]->MapForWrite(num_bones * 32 * sizeof(float));
            cb_bone_upload[i]->Unmap();
            bdesc.view_index = view_index++;
            bdesc.size = num_bones * 32 * sizeof(float);
            bdesc.shader_resource = true;
            bdesc.shader_writable = true;
            bdesc.stride = 32 * sizeof(float);
            cb_bone[i] = gfx->CreateBuffer(&bdesc);
        }
#endif

        k3viewDesc vdesc = { 0 };
        vdesc.view_index = view_index++;
        scene->genBoneTexture(gfx, cmd_buf, &vdesc);
    }

    k3bindingParam bind_params[8];
    bind_params[0].type = k3bindingType::VIEW_SET;
    bind_params[0].view_set_desc.type = k3shaderBindType::CBV;
    bind_params[0].view_set_desc.num_views = 1;
    bind_params[0].view_set_desc.reg = 0;
    bind_params[0].view_set_desc.space = 0;
    bind_params[0].view_set_desc.offset = 0;
    bind_params[1].type = k3bindingType::VIEW_SET;
    bind_params[1].view_set_desc.type = k3shaderBindType::SRV;
    bind_params[1].view_set_desc.num_views = scene->getNumTextures();
    if (bind_params[1].view_set_desc.num_views == 0) bind_params[1].view_set_desc.num_views = 1;
    bind_params[1].view_set_desc.reg = 3;
    bind_params[1].view_set_desc.space = 0;
    bind_params[1].view_set_desc.offset = 1;
    bind_params[2].type = k3bindingType::VIEW_SET;
    bind_params[2].view_set_desc.type = k3shaderBindType::SRV;
    bind_params[2].view_set_desc.num_views = 1;
    bind_params[2].view_set_desc.reg = 0;
    bind_params[2].view_set_desc.space = 0;
    bind_params[2].view_set_desc.offset = 2;
    bind_params[3].type = k3bindingType::CONSTANT;
    bind_params[3].constant.num_const = 1;
    bind_params[3].constant.reg = 1;
    bind_params[3].constant.space = 0;
    bind_params[4].type = k3bindingType::VIEW_SET;
    bind_params[4].view_set_desc.type = k3shaderBindType::SRV;
    bind_params[4].view_set_desc.num_views = 1;
    bind_params[4].view_set_desc.reg = 1;
    bind_params[4].view_set_desc.space = 0;
    bind_params[4].view_set_desc.offset = 4;
    bind_params[5].type = k3bindingType::VIEW_SET;
    bind_params[5].view_set_desc.type = k3shaderBindType::UAV;
    bind_params[5].view_set_desc.num_views = 1;
    bind_params[5].view_set_desc.reg = 2;
    bind_params[5].view_set_desc.space = 0;
    bind_params[5].view_set_desc.offset = 5;
    bind_params[6].type = k3bindingType::VIEW_SET;
    bind_params[6].view_set_desc.type = k3shaderBindType::UAV;
    bind_params[6].view_set_desc.num_views = 1;
    bind_params[6].view_set_desc.reg = 0;
    bind_params[6].view_set_desc.space = 0;
    bind_params[6].view_set_desc.offset = 6;
    bind_params[7].type = k3bindingType::VIEW_SET;
    bind_params[7].view_set_desc.type = k3shaderBindType::UAV;
    bind_params[7].view_set_desc.num_views = 1;
    bind_params[7].view_set_desc.reg = 1;
    bind_params[7].view_set_desc.space = 0;
    bind_params[7].view_set_desc.offset = 6;

    k3samplerDesc sdesc = { 0 };
    sdesc.filter = k3texFilter::ANISOTROPIC;
    sdesc.max_anisotropy = 16;
    sdesc.addr_u = k3texAddr::MIRROR;
    sdesc.addr_v = k3texAddr::MIRROR;
    sdesc.addr_w = k3texAddr::CLAMP;
    sdesc.max_lod = 16.0f;
    k3shaderBinding raster_binding = gfx->CreateShaderBinding(6, bind_params, 1, &sdesc);

    k3shader vs, ps;
    vs = gfx->CreateShaderFromCompiledFile("anim3d_vs.cso");
    ps = gfx->CreateShaderFromCompiledFile("anim3d_ps.cso");

    k3inputElement elem[5];
    elem[0].name = "POSITION";
    elem[0].index = 0;
    elem[0].format = k3fmt::RGB32_FLOAT;
    elem[0].slot = 0;
    elem[0].offset = 0;
    elem[0].in_type = k3inputType::VERTEX;
    elem[0].instance_step = 0;
    elem[1].name = "NORMAL";
    elem[1].index = 0;
    elem[1].format = k3fmt::RGBA32_FLOAT;
    elem[1].slot = 1;
    elem[1].offset = 0;
    elem[1].in_type = k3inputType::VERTEX;
    elem[1].instance_step = 0;
    elem[2].name = "TANGENT";
    elem[2].index = 0;
    elem[2].format = k3fmt::RGBA32_FLOAT;
    elem[2].slot = 1;
    elem[2].offset = 16;
    elem[2].in_type = k3inputType::VERTEX;
    elem[2].instance_step = 0;
    elem[3].name = "BLENDINDICES";
    elem[3].index = 0;
    elem[3].format = k3fmt::RGBA32_UINT;
    elem[3].slot = 2;
    elem[3].offset = 0;
    elem[3].in_type = k3inputType::VERTEX;
    elem[3].instance_step = 0;
    elem[4].name = "BLENDWEIGHT";
    elem[4].index = 0;
    elem[4].format = k3fmt::RGBA32_FLOAT;
    elem[4].slot = 2;
    elem[4].offset = 16;
    elem[4].in_type = k3inputType::VERTEX;
    elem[4].instance_step = 0;

    k3gfxStateDesc state_desc = { 0 };
    state_desc.num_input_elements = 5;
    state_desc.input_elements = elem;
    state_desc.shader_binding = raster_binding;
    state_desc.vertex_shader = vs;
    state_desc.pixel_shader = ps;
    state_desc.sample_mask = ~0;
    state_desc.rast_state.fill_mode = k3fill::SOLID;
    state_desc.rast_state.cull_mode = k3cull::BACK;
    state_desc.rast_state.front_counter_clockwise = true;
    state_desc.depth_state.depth_enable = true;
    state_desc.depth_state.depth_write_enable = true;
    state_desc.depth_state.depth_test = k3testFunc::GREATER_EQUAL;
    state_desc.blend_state.blend_op[0].rt_write_mask = 0xf;
    state_desc.prim_type = k3primType::TRIANGLE;
    state_desc.num_render_targets = 1;
    state_desc.rtv_format[0] = k3fmt::RGBA8_UNORM;
    state_desc.dsv_format = k3fmt::D32_FLOAT;
    state_desc.msaa_samples = 1;
    raster_state = gfx->CreateGfxState(&state_desc);

    vs = gfx->CreateShaderFromCompiledFile("fur_vs.cso");
    ps = gfx->CreateShaderFromCompiledFile("fur_ps.cso");
    state_desc.vertex_shader = vs;
    state_desc.pixel_shader = ps;
    state_desc.blend_state.blend_op[0].blend_enable = false;
    state_desc.blend_state.blend_op[0].src_blend = k3blend::SRC_ALPHA;
    state_desc.blend_state.blend_op[0].dst_blend = k3blend::INV_SRC_ALPHA;
    state_desc.blend_state.blend_op[0].alpha_src_blend = k3blend::SRC_ALPHA;
    state_desc.blend_state.blend_op[0].alpha_dst_blend = k3blend::INV_SRC_ALPHA;
    state_desc.blend_state.blend_op[0].blend_op = k3blendOp::ADD;
    state_desc.blend_state.blend_op[0].alpha_blend_op = k3blendOp::ADD;
    fur_state = gfx->CreateGfxState(&state_desc);

#ifdef EXEC_INDIRECT
    k3indirectArgDesc indirect_arg_desc[2];
    indirect_arg_desc[0].arg_type = k3indirectArgType::CONSTANT;
    indirect_arg_desc[0].constant.index = 3;
    indirect_arg_desc[0].constant.offset = 0;
    indirect_arg_desc[0].constant.num_values = 1;
    indirect_arg_desc[1].arg_type = k3indirectArgType::DRAW_INDEXED;

    k3indirectArgSigDesc indirect_arg_sig_desc = { 0 };
    indirect_arg_sig_desc.binding = raster_binding;
    indirect_arg_sig_desc.command_stride = sizeof(indirect_arg_t);
    indirect_arg_sig_desc.num_draw_args = 2;
    indirect_arg_sig_desc.draw_args = indirect_arg_desc;
    indirect_arg_sig = gfx->CreateIndirectArgSig(&indirect_arg_sig_desc);

#ifdef GPU_INDIRECT_GEN
    bdesc.view_index = view_index++;
    bdesc.size = scene->getNumObjects() * sizeof(indirect_arg_t);
    bdesc.shader_resource = true;
    bdesc.shader_writable = true;
    bdesc.stride = sizeof(indirect_arg_t);
    cb_indirect_args = gfx->CreateBuffer(&bdesc);
    bdesc.view_index = view_index++;
    bdesc.size = sizeof(uint32_t);
    bdesc.shader_resource = true;
    bdesc.shader_writable = true;
    bdesc.stride = sizeof(uint32_t);
    cb_draw_count = gfx->CreateBuffer(&bdesc);
#else
    for (i = 0; i < NUM_VERSIONS; i++) {
        cb_indirect_args_upload[i] = gfx->CreateUploadBuffer();
        cb_indirect_args_upload[i]->MapForWrite(scene->getNumObjects() * sizeof(indirect_arg_t));
        cb_indirect_args_upload[i]->Unmap();
        bdesc.view_index = view_index++;
        bdesc.size = scene->getNumObjects() * sizeof(indirect_arg_t);
        bdesc.shader_resource = true;
        bdesc.shader_writable = true;
        bdesc.stride = sizeof(indirect_arg_t);
        cb_indirect_args[i] = gfx->CreateBuffer(&bdesc);
    }
#endif
#endif

    vs = gfx->CreateShaderFromCompiledFile("sky_vs.cso");
    ps = gfx->CreateShaderFromCompiledFile("sky_ps.cso");
    elem[0].name = "POSITION";
    elem[0].index = 0;
    elem[0].format = k3fmt::RG32_FLOAT;
    elem[0].slot = 0;
    elem[0].offset = 0;
    elem[0].in_type = k3inputType::VERTEX;
    elem[0].instance_step = 0;
    elem[1].name = "TEXCOORD";
    elem[1].index = 0;
    elem[1].format = k3fmt::RG32_FLOAT;
    elem[1].slot = 0;
    elem[1].offset = 8;
    elem[1].in_type = k3inputType::VERTEX;
    elem[1].instance_step = 0;
    state_desc.num_input_elements = 2;
    state_desc.input_elements = elem;
    state_desc.vertex_shader = vs;
    state_desc.pixel_shader = ps;
    state_desc.blend_state.blend_op[0].blend_enable = false;
    sky_state = gfx->CreateGfxState(&state_desc);

    vs = gfx->CreateShaderFromCompiledFile("terrain_vs.cso");
    ps = gfx->CreateShaderFromCompiledFile("terrain_ps.cso");
    bind_params[1].view_set_desc.num_views = 3;
    raster_binding = gfx->CreateShaderBinding(6, bind_params, 1, &sdesc);
    elem[0].name = "POSITION";
    elem[0].index = 0;
    elem[0].format = k3fmt::RGB32_FLOAT;
    elem[0].slot = 0;
    elem[0].offset = 0;
    elem[0].in_type = k3inputType::VERTEX;
    elem[0].instance_step = 0;
    elem[1].name = "NORMAL";
    elem[1].index = 0;
    elem[1].format = k3fmt::RGBA32_FLOAT;
    elem[1].slot = 0;
    elem[1].offset = 12;
    elem[1].in_type = k3inputType::VERTEX;
    elem[1].instance_step = 0;
    elem[2].name = "TANGENT";
    elem[2].index = 0;
    elem[2].format = k3fmt::RGBA32_FLOAT;
    elem[2].slot = 0;
    elem[2].offset = 28;
    elem[2].in_type = k3inputType::VERTEX;
    elem[2].instance_step = 0;
    state_desc.num_input_elements = 3;
    state_desc.input_elements = elem;
    state_desc.vertex_shader = vs;
    state_desc.pixel_shader = ps;
    state_desc.shader_binding = raster_binding;
    state_desc.blend_state.blend_op[0].blend_enable = false;
    terrain_state = gfx->CreateGfxState(&state_desc);

    k3computeStateDesc cs_state_desc = { 0 };
    const char* cs_file_name = (non_norm_sapler_supported) ? "anim3d_cs.cso" : "anim3d_load_cs.cso";
    k3shader cs = gfx->CreateShaderFromCompiledFile(cs_file_name);
    sdesc.filter = k3texFilter::MIN_MAG_LINEAR_MIP_POINT;
    sdesc.addr_u = k3texAddr::CLAMP;
    sdesc.addr_v = k3texAddr::CLAMP;
    sdesc.addr_w = k3texAddr::CLAMP;
    sdesc.max_lod = 0.0f;
    sdesc.flags = k3samplerDesc::FLAG_NON_NORM_SAMPLER;
    bind_params[1].view_set_desc.num_views = 1;
    k3shaderBinding compute_binding = gfx->CreateShaderBinding(6, bind_params, 1, &sdesc);

    cs_state_desc.compute_shader = cs;
    cs_state_desc.shader_binding = compute_binding;
    compute_bones = gfx->CreateComputeState(&cs_state_desc);

#ifdef EXEC_INDIRECT
#ifdef GPU_INDIRECT_GEN
    cs = gfx->CreateShaderFromCompiledFile("visibility_cs.cso");
    compute_binding = gfx->CreateShaderBinding(8, bind_params, 1, &sdesc);

    cs_state_desc.compute_shader = cs;
    cs_state_desc.shader_binding = compute_binding;
    compute_visibility = gfx->CreateComputeState(&cs_state_desc);
#endif
#endif

    k3uploadBuffer terrain_up_ib = gfx->CreateUploadBuffer();
    k3uploadBuffer terrain_up_vb = gfx->CreateUploadBuffer();
    SetupTerrain(terrain_up_ib, terrain_up_vb, TERRAIN_RES_X, TERRAIN_RES_Y, 4096, 4096, NULL);

    k3uploadBuffer sky_up_vb = gfx->CreateUploadBuffer();
    float* sky_vb_data = (float*)sky_up_vb->MapForWrite(3 * 4 * sizeof(float));
    float aspect = win->GetWidth() / (float)win->GetHeight();
    float y_proj_angle = deg2rad(PROJ_ANGLE);
    float x_proj_angle = aspect * y_proj_angle;
    sky_vb_data[0] = -1.0f;
    sky_vb_data[1] = 1.0f;
    sky_vb_data[4] = -1.0f;
    sky_vb_data[5] = -3.0f;
    sky_vb_data[8] = 3.0f;
    sky_vb_data[9] = 1.0f;
    for (i = 0; i < 3; i++) {
        sky_vb_data[4 * i + 2] = sky_vb_data[4 * i];
        sky_vb_data[4 * i + 3] = sky_vb_data[4 * i + 1];
    }
    sky_up_vb->Unmap();
    
    memset(&bdesc, 0, sizeof(bdesc));
    bdesc.size = 3 * 4 * sizeof(float);
    bdesc.format = k3fmt::UNKNOWN;
    bdesc.stride = 4 * sizeof(float);
    sky_vb = gfx->CreateBuffer(&bdesc);
    
    k3resource img_res;
    sky_color_upload->GetDesc(&rdesc);
    vdesc.view_index = view_index++;
    sky_color_map = gfx->CreateSurface(&rdesc, NULL, &vdesc, NULL);

    terrain_diffuse_upload->GetDesc(&rdesc);
    vdesc.view_index = view_index++;
    terrain_diffuse_map = gfx->CreateSurface(&rdesc, NULL, &vdesc, NULL);
    terrain_normal_upload->GetDesc(&rdesc);
    vdesc.view_index = view_index++;
    terrain_normal_map = gfx->CreateSurface(&rdesc, NULL, &vdesc, NULL);
    terrain_rotate_upload->GetDesc(&rdesc);
    vdesc.view_index = view_index++;
    terrain_rotate_map = gfx->CreateSurface(&rdesc, NULL, &vdesc, NULL);

    timer = win->CreateTimer();

    k3resource buffer_resource;
    cmd_buf->Reset();
    cmd_buf->TransitionResource(depth_surf->GetResource(), k3resourceState::RENDER_TARGET);
    cmd_buf->TransitionResource(scene->getLightBuffer()->GetResource(), k3resourceState::SHADER_BUFFER);

    buffer_resource = sky_vb->GetResource();
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COPY_DEST);
    cmd_buf->UploadBuffer(sky_up_vb, buffer_resource);
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COMMON);
    buffer_resource = sky_color_map->GetResource();
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COPY_DEST);
    cmd_buf->UploadImage(sky_color_upload, buffer_resource);
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COMMON);

    buffer_resource = terrain_ib->GetResource();
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COPY_DEST);
    cmd_buf->UploadBuffer(terrain_up_ib, buffer_resource);
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COMMON);
    buffer_resource = terrain_vb->GetResource();
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COPY_DEST);
    cmd_buf->UploadBuffer(terrain_up_vb, buffer_resource);
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COMMON);

    buffer_resource = terrain_diffuse_map->GetResource();
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COPY_DEST);
    cmd_buf->UploadImage(terrain_diffuse_upload, buffer_resource);
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COMMON);
    buffer_resource = terrain_normal_map->GetResource();
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COPY_DEST);
    cmd_buf->UploadImage(terrain_normal_upload, buffer_resource);
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COMMON);
    buffer_resource = terrain_rotate_map->GetResource();
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COPY_DEST);
    cmd_buf->UploadImage(terrain_rotate_upload, buffer_resource);
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COMMON);
    cmd_buf->Close();
    gfx->SubmitCmdBuf(cmd_buf);
    for (i = 0; i < NUM_VERSIONS; i++) {
        version = fence->SetGpuFence(k3gpuQueue::GRAPHICS);
    }

    last_mouse_x = 0;
    last_mouse_y = 0;
    mouse_button = 0x0;
    anim = 0;
    anim_transition = -1.0f;

    float* world_mat;
    for (i = 0; i < scene->getNumObjects(); i++) {
        world_mat = scene->getTransform(i);
        world_mat[3] = -2.0f * i;
    }

    k3AABB scene_aabb;
    scene->getAABB(&scene_aabb, 0, NULL);
    printf("Scene AABB: (%.4f, %.4f, %.4f) - (%.4f, %.4f, %.4f)\n",
        scene_aabb.min[0], scene_aabb.min[1], scene_aabb.min[2],
        scene_aabb.max[0], scene_aabb.max[1], scene_aabb.max[2]);

    gfx->WaitGpuIdle();

    win->SetDataPtr(this);
    win->SetKeyboardFunc(KeyboardCallback);
    win->SetDisplayFunc(DisplayCallback);
    win->SetIdleFunc(DisplayCallback);
    win->SetResizeFunc(ResizeCallback);
    win->SetMouseFunc(MouseMoveCallback, MouseButtonCallback, MouseScrollCallback);
}

void App::SetupTerrain(k3uploadBuffer up_ib, k3uploadBuffer up_vb, uint32_t res_x, uint32_t res_y, float width, float height, float* height_map)
{
    uint32_t num_verts = (res_x + 1) * (res_y + 1);
    uint32_t num_indices = 6 * res_x * res_y;

    k3bufferDesc bdesc = { 0 };
    bdesc.size = num_indices * sizeof(uint32_t);
    bdesc.format = k3fmt::R32_UINT;
    bdesc.stride = 3 * sizeof(uint32_t);
    terrain_ib = gfx->CreateBuffer(&bdesc);

    bdesc.size = num_verts * sizeof(terrain_vert_t);
    bdesc.format = k3fmt::UNKNOWN;
    bdesc.stride = sizeof(terrain_vert_t);
    terrain_vb = gfx->CreateBuffer(&bdesc);

    uint32_t i, j;
    uint32_t* ib_data = (uint32_t*)up_ib->MapForWrite(num_indices * sizeof(uint32_t));
    for (j = 0; j < res_y; j++) {
        for (i = 0; i < res_x; i++) {
            ib_data[0] = (res_x + 1) * j + i;
            ib_data[1] = (res_x + 1) * j + i + 1;
            ib_data[2] = (res_x + 1) * (j + 1) + i;
            ib_data[3] = (res_x + 1) * (j + 1) + i;
            ib_data[4] = (res_x + 1) * j + i + 1;
            ib_data[5] = (res_x + 1) * (j + 1) + i + 1;
            ib_data += 6;
        }
    }
    up_ib->Unmap();

    terrain_vert_t* vb_data = (terrain_vert_t*)up_vb->MapForWrite(num_verts * sizeof(terrain_vert_t));
    float res_width = width / res_x;
    float res_height = height / res_y;
    for (j = 0; j <= res_y; j++) {
        for (i = 0; i <= res_x; i++) {
            vb_data[(res_x + 1) * j + i].pos[0] = i * res_width - width / 2.0f;
            vb_data[(res_x + 1) * j + i].pos[1] = j * res_height - height / 2.0f;
            vb_data[(res_x + 1) * j + i].pos[2] = 0.0f;
            vb_data[(res_x + 1) * j + i].normal[0] = 0.0f;
            vb_data[(res_x + 1) * j + i].normal[1] = 0.0f;
            vb_data[(res_x + 1) * j + i].normal[2] = 1.0f;
            vb_data[(res_x + 1) * j + i].texcoord[0] = (0.125f * width * i) / res_x;
            vb_data[(res_x + 1) * j + i].texcoord[1] = (0.125f * height * j) / res_y;
            vb_data[(res_x + 1) * j + i].tang[0] = 1.0f;
            vb_data[(res_x + 1) * j + i].tang[1] = 0.0f;
            vb_data[(res_x + 1) * j + i].tang[2] = 0.0f;
        }
    }
    up_vb->Unmap();
}

void App::UpdateResources(uint32_t v)
{
    camera_t* camera_data = (camera_t*)cb_camera_upload[v]->MapForWrite(sizeof(camera_t));
    float mat_data[16];
    float view_zenith[4] = { 0.0f, 0.0f, 1.0f, 0.0f };
    float y_axis[3] = { 0.0f, 1.0f, 0.0f };
    float z_axis[3] = { 0.0f, 0.0f, 1.0f };

    if (scene->getNumCameras()) {
        scene->getCameraView(camera_data->vp, 0);
        scene->getCameraProjection(mat_data, 0, false, true, true);
    } else {
        k3m3_SetRotation(camera_data->vp, deg2rad(eye_attitude_angle), y_axis);
        k3m3_SetRotation(mat_data, deg2rad(eye_rotation_angle), z_axis);
        k3m3_Mul(camera_data->vp, mat_data, camera_data->vp);
        mat_data[0] = eye_distance; mat_data[1] = 0.0f; mat_data[2] = 0.0f;
        k3mv3_Mul(mat_data, camera_data->vp, mat_data);

        //mat_data[0] = 2.0f; mat_data[1] = 2.0f; mat_data[2] = 2.0f; // eye position
        mat_data[4] = 0.0f; mat_data[5] = 0.0f; mat_data[6] = 0.0f;  // look at position
        mat_data[8] = z_axis[0]; mat_data[9] = z_axis[1]; mat_data[10] = z_axis[2]; // up direction
        float aspect = win->GetWidth() / (float)win->GetHeight();
        k3m4_SetLookAtRH(camera_data->vp, &(mat_data[0]), &(mat_data[4]), &(mat_data[8]));
        k3m4_SetDXPerspectiveFovRevZRH(mat_data, deg2rad(PROJ_ANGLE), aspect, 0.5f, INFINITY);
    }
    // vp contains view matrix right now
    k3mv4_Mul(view_zenith, camera_data->vp, view_zenith);
    k3m4_Mul(camera_data->vp, mat_data, camera_data->vp);
    memcpy(camera_data->ivp, camera_data->vp, 16 * sizeof(float));
    k3m4_Inverse(camera_data->ivp);
    camera_data->view_zenith[0] = view_zenith[0];
    camera_data->view_zenith[1] = view_zenith[1];
    camera_data->view_zenith[2] = view_zenith[2];
    camera_data->sky_map_index = sky_color_map->GetSRVViewIndex();
    cb_camera_upload[v]->Unmap();

    k3lightBufferData* lb_data = (k3lightBufferData*)cb_light_upload[v]->MapForWrite(sizeof(k3lightBufferData));
    lb_data->position[0] = 1.0f;
    lb_data->position[1] = 0.0f;
    lb_data->position[2] = 0.0f;
    k3m3_SetRotation(mat_data, deg2rad(light_attitude_angle), y_axis);
    k3mv3_Mul(lb_data->position, mat_data, lb_data->position);
    k3m3_SetRotation(mat_data, deg2rad(light_rotation_angle), z_axis);
    k3mv3_Mul(lb_data->position, mat_data, lb_data->position);

    // compute sun color
    float sun_lerp = lb_data->position[2];  // zenith dot light_direction
    if (sun_lerp <= SUN_COLOR_SIN_ATTITUDE[0]) {
        lb_data->color[0] = SUN_COLOR[0][0];
        lb_data->color[1] = SUN_COLOR[0][1];
        lb_data->color[2] = SUN_COLOR[0][2];
    } else {
        uint32_t i;
        for (i = 1; i < NUM_SUN_COLORS; i++) {
            if (sun_lerp <= SUN_COLOR_SIN_ATTITUDE[i]) {
                sun_lerp = (sun_lerp - SUN_COLOR_SIN_ATTITUDE[i - 1]) / (SUN_COLOR_SIN_ATTITUDE[i] - SUN_COLOR_SIN_ATTITUDE[i - 1]);
                lb_data->color[0] = (1.0f - sun_lerp) * SUN_COLOR[i-1][0] + sun_lerp * SUN_COLOR[i][0];
                lb_data->color[1] = (1.0f - sun_lerp) * SUN_COLOR[i-1][1] + sun_lerp * SUN_COLOR[i][1];
                lb_data->color[2] = (1.0f - sun_lerp) * SUN_COLOR[i-1][2] + sun_lerp * SUN_COLOR[i][2];
                break;
            }
        }
    }
    lb_data->intensity = 1000.0f;
    lb_data->light_type = k3lightBufferData::DIRECTIONAL;
    lb_data->cast_shadows = true;
    lb_data->decay_start = 0.0f;
    lb_data->decay_type = k3lightBufferData::DECAY_NONE;
    lb_data->spot_angle = 45.0f;
    cb_light_upload[v]->Unmap();

    uint32_t num_anims = scene->getNumAnims();
    uint32_t delta_t = timer->GetDeltaTime();
    uint32_t t = timer->GetTime();
#ifndef GPU_ANIMATION
    if (num_anims) {
        uint32_t i;
        uint32_t anim_start = 0;
        uint32_t num_objects = scene->getNumObjects();
        for (i = 0; i < num_objects; i++) {
            anim_start = scene->getStartAnim(i);
            scene->setAnimation(anim_start + anim, t, k3meshObj::ANIM_FLAG_MORPHED);
        }
    }
#endif

    uint32_t i;
    uint32_t num_objects = scene->getNumObjects();
    obj_prop_t* obj_data = (obj_prop_t*)cb_obj_upload[v]->MapForWrite(num_objects * sizeof(obj_prop_t));
    uint32_t anim_start = 0;
    uint32_t bone_mat_start = 0;
    uint32_t bone_tex_index = 0;
    for (i = 0; i < num_objects; i++) {
        anim_start = scene->getStartAnim(i);
        memcpy(obj_data[i].world, scene->getTransform(i), 16 * sizeof(float));
        memcpy(obj_data[i].iworld, scene->getTransform(i), 16 * sizeof(float));
        k3m4_Inverse(obj_data[i].iworld);
        memcpy(obj_data[i].diffuse_color, scene->getDiffuseColor(i), 3 * sizeof(float));
        obj_data[i].roughness_factor = scene->getRoughnessFactor(i);
        obj_data[i].metalness_factor = scene->getMetalnessFactor(i);
        obj_data[i].diffuse_map_index = scene->getDiffuseMapIndex(i);
        obj_data[i].normal_map_index = scene->getNormalMapIndex(i);
        obj_data[i].roughness_map_index = scene->getRoughnessMapIndex(i);
        obj_data[i].metalness_map_index = scene->getMetalnessMapIndex(i);
        obj_data[i].height_map_index = scene->getEmissiveMapIndex(i);
        obj_data[i].vert_start = scene->getStartVert(i);
        obj_data[i].bone_mat_start = bone_mat_start;
        obj_data[i].bone_start = scene->getAnimObjOffset(anim_start + anim);
        obj_data[i].num_bones = scene->getAnimNumObjs(anim_start + anim);
        obj_data[i].bone_tex_index = bone_tex_index;
        obj_data[i].index_start = 3 * scene->getStartPrim(i);
        obj_data[i].num_indices = 3 * scene->getNumPrims(i);
        obj_data[i].flags = 0x0;
        obj_data[i].flags |= (scene->getVisibility(i) > 0.5f) ? OBJ_FLAG_VISIBLE : 0x0;
        if (anim_transition >= 0.0f) {
            anim_transition += ((float)delta_t) / ANIM_TRANSITION_TIME_MSEC;
            if (anim_transition >= 1.0f) {
                anim = !anim;
                // Stop animation transition
                anim_transition = -1.0f;
            }
            obj_data[i].anim_coord[1] = scene->getAnimCoordinate(anim_start + !anim, t);
        }
        obj_data[i].anim_coord[0] = scene->getAnimCoordinate(anim_start + anim, t);
        obj_data[i].anim_coord[2] = anim_transition;
        bone_mat_start += obj_data[i].num_bones;
        // bone_tex_index should increment on each new mesh, with a unique bone texture
    }
    cb_obj_upload[v]->Unmap();

#ifdef EXEC_INDIRECT
#ifndef GPU_INDIRECT_GEN
    draw_count = 0;
    indirect_arg_t* args = (indirect_arg_t*)cb_indirect_args_upload[v]->MapForWrite(scene->getNumObjects() * sizeof(indirect_arg_t));
    for (i = 0; i < scene->getNumObjects(); i++) {
        if (scene->getVisibility(i) > 0.5f) {
            args[draw_count].obj_id = i;
            args[draw_count].draw.num_indices_per_inst = 3 * scene->getNumPrims(i);
            args[draw_count].draw.num_inst = 1;
            args[draw_count].draw.start_index = 3 * scene->getStartPrim(i);
            args[draw_count].draw.start_inst = 0;
            args[draw_count].draw.start_vert = scene->getStartVert(i);
            draw_count++;
        }
    }
    cb_indirect_args_upload[v]->Unmap();
#endif
#endif

#ifndef GPU_ANIMATION
    uint32_t num_bones = scene->getNumBones();
    if (num_bones) {
        float* bone_data = (float*)cb_bone_upload[v]->MapForWrite(num_bones * 32 * sizeof(float));
        scene->genBoneMatrices(bone_data, true);
        cb_bone_upload[v]->Unmap();
    }
#endif

    k3resource buffer_resource;
    buffer_resource = cb_camera[v]->GetResource();
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COPY_DEST);
    cmd_buf->UploadBuffer(cb_camera_upload[v], buffer_resource);
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::SHADER_BUFFER);
    buffer_resource = cb_light[v]->GetResource();
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COPY_DEST);
    cmd_buf->UploadBuffer(cb_light_upload[v], buffer_resource);
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::SHADER_RESOURCE);
    buffer_resource = cb_obj[v]->GetResource();
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COPY_DEST);
    cmd_buf->UploadBuffer(cb_obj_upload[v], buffer_resource);
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::SHADER_RESOURCE);
#ifndef GPU_ANIMATION
    if (cb_bone[v] != NULL) {
        buffer_resource = cb_bone[v]->GetResource();
        cmd_buf->TransitionResource(buffer_resource, k3resourceState::COPY_DEST);
        cmd_buf->UploadBuffer(cb_bone_upload[v], buffer_resource);
        cmd_buf->TransitionResource(buffer_resource, k3resourceState::SHADER_RESOURCE);
    }
#endif

#ifdef EXEC_INDIRECT
#ifndef GPU_INDIRECT_GEN
    buffer_resource = cb_indirect_args[v]->GetResource();
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::COPY_DEST);
    cmd_buf->UploadBuffer(cb_indirect_args_upload[v], buffer_resource);
    cmd_buf->TransitionResource(buffer_resource, k3resourceState::INDIRECT_ARG);
#endif
#endif
}

void App::Keyboard(k3key k, char c, k3keyState state)
{
    const char* str = NULL;
    if (state == k3keyState::PRESSED) {
        float rot_axis[3] = { 0.0f, 0.0f, 1.0f };
        float new_xform[16];
        float* model_xform = scene->getTransform(scene->getNumMeshes() - 1);
        switch (k) {
        case k3key::ESCAPE:
            k3winObj::ExitLoop();
            break;
        case k3key::LEFT:
            k3m4_SetRotation(new_xform, deg2rad(15.0f), rot_axis);
            k3m4_Mul(model_xform, new_xform, model_xform);
            break;
        case k3key::RIGHT:
            k3m4_SetRotation(new_xform, deg2rad(-15.0f), rot_axis);
            k3m4_Mul(model_xform, new_xform, model_xform);
            break;
        case k3key::UP:
            k3m4_SetIdentity(new_xform);
            new_xform[11] = 1.0f;
            k3m4_Mul(model_xform, model_xform, new_xform);
            break;
        case k3key::DOWN:
            k3m4_SetIdentity(new_xform);
            new_xform[11] = -1.0f;
            k3m4_Mul(model_xform, model_xform, new_xform);
            break;
        case k3key::SPACE:
            //anim = !anim;
            if (anim_transition >= 0.0f) {
                // Swap the transition back, continue where the current one left off
                anim_transition = 1.0f - anim_transition;
                anim = !anim;
            } else {
                // Start transition in animation
                anim_transition = 0.0f;
            }
            printf("Anim: %s interesting_numer: %d", scene->getAnimName(anim), scene->getAnimCustomProp(anim, 0).i);
            str = scene->getAnimCustomPropString(anim, 1);
            if (str) {
                printf(" interesting_string: %s\n", str);
            } else {
                printf("\n");
            }
            break;
        }
    }
}

void App::Display()
{
    k3surf back_buffer = win->GetBackBuffer();
    k3resource back_buffer_resource = back_buffer->GetResource();
    float clear_color[] = { 0.0f, 0.25f, 0.75f, 1.0f };

    k3renderTargets rt = { NULL };
    rt.render_targets[0] = back_buffer;
    rt.depth_target = depth_surf;
    cmd_buf->Reset();
    cmd_buf->TransitionResource(back_buffer_resource, k3resourceState::RENDER_TARGET);
    cmd_buf->ClearRenderTarget(back_buffer, clear_color, NULL);

    uint32_t v = version % NUM_VERSIONS;
    fence->WaitGpuFence(version - NUM_VERSIONS);
    UpdateResources(v);

#ifdef EXEC_INDIRECT
#ifdef GPU_INDIRECT_GEN
    cmd_buf->TransitionResource(cb_indirect_args->GetResource(), k3resourceState::UAV);
    cmd_buf->TransitionResource(cb_draw_count->GetResource(), k3resourceState::UAV);
    cmd_buf->SetComputeState(compute_visibility);
    cmd_buf->SetComputeConstantBuffer(0, cb_camera[v]);
    cmd_buf->SetComputeShaderView(1, scene->getBoneTexture());
    cmd_buf->SetComputeConstantBuffer(2, cb_obj[v]);
    cmd_buf->SetComputeConstantBuffer(4, cb_light[v]);
    cmd_buf->SetComputeConstantBuffer(5, cb_bone);
    cmd_buf->SetComputeConstantBuffer(6, cb_indirect_args);
    cmd_buf->SetComputeConstantBuffer(7, cb_draw_count);
    cmd_buf->ComputeDispatch(scene->getNumObjects(), 1, 1);
    cmd_buf->TransitionResource(cb_indirect_args->GetResource(), k3resourceState::INDIRECT_ARG);
    cmd_buf->TransitionResource(cb_draw_count->GetResource(), k3resourceState::INDIRECT_ARG);
#endif
#endif

#ifdef GPU_ANIMATION
    if (scene->getNumBones()) {
        cmd_buf->TransitionResource(cb_bone->GetResource(), k3resourceState::UAV);
        cmd_buf->SetComputeState(compute_bones);
        cmd_buf->SetComputeConstantBuffer(0, cb_camera[v]);
        cmd_buf->SetComputeShaderView(1, scene->getBoneTexture());
        cmd_buf->SetComputeConstantBuffer(2, cb_obj[v]);
        cmd_buf->SetComputeConstantBuffer(4, cb_light[v]);
        cmd_buf->SetComputeConstantBuffer(5, cb_bone);
        cmd_buf->ComputeDispatch(1, scene->getNumObjects(), 1);
    }
#endif

    k3buffer index_buf = scene->getIndexBuffer();
    cmd_buf->TransitionResource(depth_surf->GetResource(), k3resourceState::RENDER_TARGET);
    cmd_buf->ClearDepthTarget(depth_surf, k3depthSelect::DEPTH, 0.0f, 0x0, NULL);
    cmd_buf->SetGfxState(raster_state);
    cmd_buf->TransitionResource(scene->getVertexBuffer()->GetResource(), k3resourceState::SHADER_BUFFER);
    cmd_buf->TransitionResource(scene->getAttribBuffer()->GetResource(), k3resourceState::SHADER_BUFFER);
    cmd_buf->SetIndexBuffer(index_buf);
    cmd_buf->SetVertexBuffer(0, scene->getVertexBuffer());
    cmd_buf->SetVertexBuffer(1, scene->getAttribBuffer());
    cmd_buf->SetVertexBuffer(2, scene->getSkinBuffer());
    cmd_buf->SetConstantBuffer(0, cb_camera[v]);
    cmd_buf->SetShaderView(1, scene->getTexture(0));
    cmd_buf->SetConstantBuffer(2, cb_obj[v]);
    cmd_buf->SetConstantBuffer(4, cb_light[v]);
    if (scene->getNumBones()) {
#ifdef GPU_ANIMATION
        cmd_buf->SetConstantBuffer(5, cb_bone);
#else
        cmd_buf->SetConstantBuffer(5, cb_bone[v]);
#endif
    }
    cmd_buf->SetDrawPrim(k3drawPrimType::TRIANGLELIST);
    cmd_buf->SetViewToSurface(back_buffer_resource);
    cmd_buf->SetRenderTargets(&rt);
#ifdef EXEC_INDIRECT
#ifdef GPU_INDIRECT_GEN
    cmd_buf->ExecIndirect(indirect_arg_sig, scene->getNumObjects(), cb_indirect_args, 0, cb_draw_count, 0);
#else
    cmd_buf->ExecIndirect(indirect_arg_sig, draw_count, cb_indirect_args[v], 0, NULL, 0);
#endif
#else
    uint32_t i;
    for (i = 0; i < scene->getNumObjects(); i++) {
        if (scene->getVisibility(i) > 0.5f) {
            cmd_buf->SetConstant(3, i);
            if (index_buf != NULL) {
                cmd_buf->Draw(3 * scene->getNumPrims(i), scene->getStartVert(i), 1, 0, 3 * scene->getStartPrim(i));
            } else {
                cmd_buf->Draw(3 * scene->getNumPrims(i), 3 * scene->getStartPrim(i));
            }
        }
    }
#endif

    cmd_buf->SetGfxState(terrain_state);
    cmd_buf->SetIndexBuffer(terrain_ib);
    cmd_buf->SetVertexBuffer(0, terrain_vb);
    cmd_buf->SetConstantBuffer(0, cb_camera[v]);
    cmd_buf->SetShaderView(1, terrain_diffuse_map);
    cmd_buf->SetConstantBuffer(4, cb_light[v]);
    cmd_buf->Draw(6 * TERRAIN_RES_X * TERRAIN_RES_Y);

    cmd_buf->SetGfxState(fur_state);
    cmd_buf->SetIndexBuffer(index_buf);
    cmd_buf->SetVertexBuffer(0, scene->getVertexBuffer());
    cmd_buf->SetVertexBuffer(1, scene->getAttribBuffer());
    cmd_buf->SetVertexBuffer(2, scene->getSkinBuffer());
    cmd_buf->SetConstantBuffer(0, cb_camera[v]);
    cmd_buf->SetShaderView(1, scene->getTexture(0));
    cmd_buf->SetConstantBuffer(2, cb_obj[v]);
    cmd_buf->SetConstantBuffer(4, cb_light[v]);
    uint32_t i;
    for (i = 0; i < scene->getNumObjects(); i++) {
        if (scene->getVisibility(i) > 0.5f && scene->getEmissiveMapIndex(i) != 0xffffffff) {
            cmd_buf->SetConstant(3, i);
            if (index_buf != NULL) {
                cmd_buf->Draw(3 * scene->getNumPrims(i), scene->getStartVert(i), 1, 0, 3 * scene->getStartPrim(i));
            } else {
                cmd_buf->Draw(3 * scene->getNumPrims(i), 3 * scene->getStartPrim(i));
            }
        }
    }

    cmd_buf->SetGfxState(sky_state);
    cmd_buf->SetIndexBuffer(NULL);
    cmd_buf->SetVertexBuffer(0, sky_vb);
    cmd_buf->SetConstantBuffer(0, cb_camera[v]);
    cmd_buf->SetShaderView(1, scene->getTexture(0));
    cmd_buf->SetConstantBuffer(2, cb_obj[v]);
    cmd_buf->SetConstantBuffer(4, cb_light[v]);
    cmd_buf->Draw(3);

    cmd_buf->TransitionResource(back_buffer_resource, k3resourceState::COMMON);
    cmd_buf->Close();
    gfx->SubmitCmdBuf(cmd_buf);
    version = fence->SetGpuFence(k3gpuQueue::GRAPHICS);

    win->SwapBuffer();
}

void App::Resize(uint32_t width, uint32_t height)
{
    gfx->WaitGpuIdle();
    
    k3resourceDesc rdesc;
    win->GetBackBuffer()->GetResource()->getDesc(&rdesc);
    
    k3viewDesc vdesc = {};
    rdesc.format = k3fmt::D32_FLOAT;
    depth_surf = gfx->CreateSurface(&rdesc, &vdesc, NULL, NULL);

}

void App::MouseMove(uint32_t x, uint32_t y)
{
    if (mouse_button & 0x1) {
        if (scene->getNumCameras()) {
            float* pos = scene->getCameraPosition(0);
            float* look = scene->getCameraLookAt(0);
            float* up = scene->getCameraUp(0);
            float right[3];
            float look_dir[3];
            k3v3_Sub(look_dir, look, pos);
            k3v3_Cross(right, look_dir, up);
            float rot[9];
            k3m3_SetRotation(rot, deg2rad(((float)last_mouse_y - y) / 16.0f), right);
            k3mv3_Mul(look_dir, rot, look_dir);
            k3mv3_Mul(up, rot, up);
            k3m3_SetRotation(rot, deg2rad(((float)last_mouse_x - x) / 16.0f), up);
            k3mv3_Mul(look_dir, rot, look_dir);
            k3v3_Add(look, pos, look_dir);
        } else {
            eye_rotation_angle += ((float)x - last_mouse_x) / 4.0f;
            eye_attitude_angle += ((float)y - last_mouse_y) / 4.0f;
            if (eye_attitude_angle > 89.0f) eye_attitude_angle = 89.0f;
            if (eye_attitude_angle < -89.0f) eye_attitude_angle = -89.0f;
        }
    }
    if (mouse_button & 0x2) {
        light_rotation_angle += ((float)x - last_mouse_x) / 4.0f;
        light_attitude_angle += ((float)y - last_mouse_y) / 4.0f;
        if (light_attitude_angle > 89.0f) light_attitude_angle = 89.0f;
        if (light_attitude_angle < -89.0f) light_attitude_angle = -89.0f;
    }
    last_mouse_x = x;
    last_mouse_y = y;
}

void App::MouseButton(uint32_t x, uint32_t y, uint32_t b, k3keyState state)
{
    uint32_t button_mask = 1 << (b - 1);
    if (state == k3keyState::PRESSED) {
        mouse_button |= button_mask;
    } else if (state == k3keyState::RELEASED) {
        mouse_button &= ~button_mask;
    }
}

void App::MouseScroll(uint32_t x, uint32_t y, int32_t vscroll, int32_t hscroll)
{
    if (scene->getNumCameras()) {
        float* pos = scene->getCameraPosition(0);
        float* look = scene->getCameraLookAt(0);
        float look_dir[3];
        float move = (float)-vscroll;
        k3v3_Sub(look_dir, look, pos);
        k3sv3_Mul(look_dir, move, look_dir);
        k3v3_Add(pos, pos, look_dir);
        k3v3_Add(look, look, look_dir);
    } else {
        eye_distance += vscroll;
        if (eye_distance < 2.0f) eye_distance = 2.0f;
    }
}

void K3CALLBACK App::KeyboardCallback(void* data, k3key k, char c, k3keyState state)
{
    App* a = (App*)data;
    a->Keyboard(k, c, state);
}

void K3CALLBACK App::DisplayCallback(void* data)
{
    App* a = (App*)data;
    a->Display();
}

void K3CALLBACK App::ResizeCallback(void* data, uint32_t width, uint32_t height)
{
    App* a = (App*)data;
    a->Resize(width, height);
}

void K3CALLBACK App::MouseMoveCallback(void* data, uint32_t x, uint32_t y)
{
    App* a = (App*)data;
    a->MouseMove(x, y);
}

void K3CALLBACK App::MouseButtonCallback(void* data, uint32_t x, uint32_t y, uint32_t b, k3keyState state)
{
    App* a = (App*)data;
    a->MouseButton(x, y, b, state);
}

void K3CALLBACK App::MouseScrollCallback(void* data, uint32_t x, uint32_t y, int32_t vscroll, int32_t hscroll)
{
    App* a = (App*)data;
    a->MouseScroll(x, y, vscroll, hscroll);
}

int main()
{
    App a;
    k3winObj::WindowLoop();

    return 0;
}
