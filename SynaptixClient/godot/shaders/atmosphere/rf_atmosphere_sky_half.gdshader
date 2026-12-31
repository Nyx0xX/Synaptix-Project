shader_type sky;
render_mode use_half_res_pass, use_debanding, disable_fog;
#define CLOUD_BUFFER HALF_RES_COLOR
#include "res://shaders/atmosphere/rf_sky_body.gdshaderinc"
