#include "native_x_renderer_profile.h"

namespace applehead::nxr {

const native_x_renderer::Profile& GetProfile() {
  static const native_x_renderer::Profile profile = [] {
    native_x_renderer::Profile p{};
    p.game = "Michael Jackson: The Experience";
    p.xdk_version = "2.0.20353.0";
    p.title_id = 0x55530851u;
    p.output_width = 1280;
    p.output_height = 720;
    p.scene_resolve_caller = 0x82f694d4u;
    p.scene_resolve_outer_caller = 0x82f8d46cu;
    p.upscale_resolve_caller = 0x82f694d4u;
    p.upscale_resolve_outer_caller = 0x82f8d46cu;
    p.widens_cameras = true;
    p.unscaled_screen_fractions = true;
    p.fill_screen_edge = true;
    p.float_7e3_full_alpha = true;
    p.ao_radius = 60.0f;

    auto& d = p.device;
    d.vs_constants_dirty = 0;
    d.ps_constants_dirty = 8;
    d.fetch_constants_dirty = 24;
    d.fetch_dirty_slot0_bit = 31;
    d.command_buffer_write = 48;
    d.fetch_constants = 1152;
    d.vs_float_constants = 1920;
    d.ps_float_constants = 6016;
    d.bool_loop_constants = 10112;
    d.register_groups = {{
        {10368, 0x2000, 16},
        {10444, 0x2100, 21},
        {10528, 0x2180, 5},
        {10548, 0x2200, 12},
        {10596, 0x2280, 21},
        {10680, 0x2300, 38},
        {10832, 0x2380, 8},
    }};
    d.write_back_block = 11024;
    d.fence_counter = 11036;
    d.flags = 11068;
    d.vertex_declaration = 12120;
    d.index_buffer = 12684;
    d.render_targets = 12688;
    d.depth_stencil = 12704;
    d.vertex_buffers = 12708;
    d.textures = 12792;
    d.viewport = 12896;
    d.pixel_shader = 12940;
    d.vertex_shader = 12944;
    d.predication_mask = 12960;
    d.tile_count = 12996;
    d.tile_rects = 13000;
    d.inline_draw_end = 13716;

    auto& o = p.objects;
    o.texture_fetch = 28;
    o.surface_info = 24;
    o.surface_color_depth_info = 28;
    o.surface_size = 36;
    o.surface_width_minus_one = {18, 14};
    o.surface_height_minus_one = {3, 15};
    o.buffer_address = 24;
    o.buffer_size = 28;

    return p;
  }();
  return profile;
}

}
