shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back, diffuse_burley, specular_schlick_ggx;

#define RM_CLIFF
#define RM_LEAN
#include "res://shaders/rf_map_remaster.gdshaderinc"
